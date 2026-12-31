#include "gipin_config.hpp"

#include "gipin_core.hpp"
#include "hotkey.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QStringList>

#include <cmath>
#include <cstdio>
#include <functional>

namespace gipin {

namespace {

constexpr const char *kConfigDirName = "gipin";
constexpr const char *kConfigFileName = "config.toml";

// ---- 스키마: 키·기본값·설명의 단일 원본. 기본 설정 파일과 검증이 모두 여기서 나온다. ----

enum class ValueType {
    Float,
    Bool,
    String,
};

struct ParsedValue {
    ValueType type = ValueType::String;
    QVariant value;
    int line = 0;
};

struct SchemaEntry {
    const char *key;
    const char *defaultLiteral;
    QStringList comment;
    // 값을 검사해 config에 적용. 문제가 있으면 오류 설명을 돌려주고 config는 기본값 유지.
    std::function<std::optional<QString>(const ParsedValue &, Config &)> apply;
};

QString typeName(ValueType type) {
    switch (type) {
    case ValueType::Float:
        return QStringLiteral("숫자");
    case ValueType::Bool:
        return QStringLiteral("불리언(true/false)");
    case ValueType::String:
        return QStringLiteral("문자열");
    }
    return {};
}

std::optional<QString> expectType(const ParsedValue &v, ValueType expected) {
    if (v.type != expected) {
        return QStringLiteral("%1이어야 하는데 %2 값입니다").arg(typeName(expected), typeName(v.type));
    }
    return std::nullopt;
}

const QList<SchemaEntry> &schema() {
    static const QList<SchemaEntry> entries = {
        {
            "opacity",
            "1.0",
            {
                QStringLiteral("새 플로팅 창의 초기 투명도(불투명도).  예: \"반투명하게 띄워줘\" → 0.7"),
                QStringLiteral("타입: 실수. 허용 범위: 0.15..1.0 (1.0 = 완전 불투명). 기본값: 1.0."),
                QStringLiteral("창을 띄운 뒤에는 제목표시줄 슬라이더·좌우 스크롤·[ ] 키로 바꿀 수 있고, 그 값은 저장되지 않습니다."),
                QStringLiteral("--opacity 인자가 이 값보다 우선합니다."),
            },
            [](const ParsedValue &v, Config &c) -> std::optional<QString> {
                if (auto err = expectType(v, ValueType::Float)) {
                    return err;
                }
                const double d = v.value.toDouble();
                if (!std::isfinite(d) || d < kMinOpacity || d > kMaxOpacity) {
                    return QStringLiteral("허용 범위는 0.15..1.0입니다 (현재 %1)").arg(d);
                }
                c.opacity = d;
                return std::nullopt;
            },
        },
        {
            "screenshots_dir",
            "\"\"",
            {
                QStringLiteral("캡처 PNG를 자동 저장할 폴더.  예: \"캡처를 ~/Pictures/gipin에 저장해줘\""),
                QStringLiteral("타입: 문자열. 기본값: \"\" (빈 값 = OS 기본 폴더)."),
                QStringLiteral("OS 기본 폴더: Linux ~/ssh-storage/screenshots, Windows 사진\\Screenshots,"),
                QStringLiteral("  macOS /Volumes/Crucial X6/ssh-storage/screenshots → ~/ssh-storage/screenshots → 사진/Screenshots 중 먼저 있는 것."),
                QStringLiteral("\"~/\"로 시작하면 홈 폴더 기준입니다. 폴더가 없으면 저장할 때 만듭니다."),
                QStringLiteral("Windows 경로는 작은따옴표 'C:\\Users\\me\\Pictures' 로 쓰거나 큰따옴표 안에서 \\\\ 로 씁니다."),
                QStringLiteral("우선순위: --screenshots-dir 인자 > 환경변수 GIPIN_SCREENSHOTS_DIR > 이 값 > OS 기본 폴더."),
                QStringLiteral("파일 이름은 gipin-YYYYMMDD-HHMMSS.png 이며 겹치면 번호를 붙입니다."),
            },
            [](const ParsedValue &v, Config &c) -> std::optional<QString> {
                if (auto err = expectType(v, ValueType::String)) {
                    return err;
                }
                c.screenshotsDir = v.value.toString().trimmed();
                return std::nullopt;
            },
        },
        {
            "auto_copy",
            "true",
            {
                QStringLiteral("영역·활성 창 캡처 직후 이미지를 클립보드에 자동 복사할지.  예: \"캡처할 때 클립보드 복사 끄기\" → false"),
                QStringLiteral("타입: 불리언. 허용값: true / false. 기본값: true."),
                QStringLiteral("false여도 플로팅 창에서 Ctrl+C(macOS ⌘C)로 직접 복사할 수 있습니다."),
                QStringLiteral("기존 이미지 파일을 열 때(gipin 이미지경로)는 이 값과 관계없이 복사하지 않습니다."),
            },
            [](const ParsedValue &v, Config &c) -> std::optional<QString> {
                if (auto err = expectType(v, ValueType::Bool)) {
                    return err;
                }
                c.autoCopy = v.value.toBool();
                return std::nullopt;
            },
        },
        {
            "auto_save",
            "true",
            {
                QStringLiteral("영역·활성 창 캡처 직후 원본 PNG를 screenshots_dir에 자동 저장할지.  예: \"캡처 파일 자동 저장 끄기\" → false"),
                QStringLiteral("타입: 불리언. 허용값: true / false. 기본값: true."),
                QStringLiteral("false여도 플로팅 창에서 Ctrl+S로 다른 이름으로 저장할 수 있습니다."),
                QStringLiteral("기존 이미지 파일을 열 때는 이 값과 관계없이 저장하지 않습니다."),
            },
            [](const ParsedValue &v, Config &c) -> std::optional<QString> {
                if (auto err = expectType(v, ValueType::Bool)) {
                    return err;
                }
                c.autoSave = v.value.toBool();
                return std::nullopt;
            },
        },
        {
            "hotkey",
            "\"\"",
            {
                QStringLiteral("트레이(gipin --tray, macOS는 앱 실행)가 등록하는 전역 캡처 단축키.  예: \"단축키를 Ctrl+Shift+2로 바꿔줘\""),
                QStringLiteral("타입: 문자열. 기본값: \"\" (macOS Cmd+Shift+4, Windows·Linux Ctrl+Shift+4). \"none\"이면 등록하지 않습니다."),
                QStringLiteral("형식: 수식키 하나 이상 + 키 하나를 '+'로 연결. 대소문자 무관."),
                QStringLiteral("  수식키: Cmd(Command, Meta, Win) / Ctrl(Control) / Alt(Option, Opt) / Shift.  키: A-Z, 0-9, F1-F12"),
                QStringLiteral("적용: 실행 중인 트레이가 저장 즉시 다시 등록합니다. Linux 전역 단축키는 KDE에서만 지원합니다."),
            },
            [](const ParsedValue &v, Config &c) -> std::optional<QString> {
                if (auto err = expectType(v, ValueType::String)) {
                    return err;
                }
                const QString value = v.value.toString().trimmed();
                if (!value.isEmpty() && value.compare(QLatin1String("none"), Qt::CaseInsensitive) != 0) {
                    if (auto err = validateHotkey(value)) {
                        return err;
                    }
                }
                c.hotkey = value;
                return std::nullopt;
            },
        },
        {
            "fade_after_seconds",
            "2.0",
            {
                QStringLiteral("핀을 띄운 뒤 서서히 사라지기 시작할 때까지의 시간(초).  예: \"핀이 사라지지 않게 해줘\" → 0"),
                QStringLiteral("타입: 실수. 허용 범위: 0..3600 (0 = 사라지지 않음). 기본값: 2.0."),
                QStringLiteral("핀의 너비나 높이를 기준으로 5% 이상 옮기거나 크기를 바꾸면 직접 닫을 때까지 남습니다."),
            },
            [](const ParsedValue &v, Config &c) -> std::optional<QString> {
                if (auto err = expectType(v, ValueType::Float)) {
                    return err;
                }
                const double d = v.value.toDouble();
                if (!std::isfinite(d) || d < 0.0 || d > kMaxFadeAfterSeconds) {
                    return QStringLiteral("허용 범위는 0..3600입니다 (현재 %1)").arg(d);
                }
                c.fadeAfterSeconds = d;
                return std::nullopt;
            },
        },
        {
            "mac_hotkey",
            "\"\"",
            {},  // 예전 키: 읽기만 하고 기본 파일에는 쓰지 않는다
            [](const ParsedValue &v, Config &c) -> std::optional<QString> {
                if (auto err = expectType(v, ValueType::String)) {
                    return err;
                }
                const QString value = v.value.toString().trimmed();
                if (!value.isEmpty()) {
                    if (auto err = validateHotkey(value)) {
                        return err;
                    }
                }
                c.macHotkey = value;
                return std::nullopt;
            },
        },
    };
    return entries;
}

// ---- TOML 1.0의 최상위 `key = value` 부분집합 파서 ----

struct LineParse {
    std::optional<ParsedValue> value;
    QString error;
};

// pos 이후가 공백 또는 주석뿐인지
bool onlyTrailingComment(const QString &s, int pos) {
    for (int i = pos; i < s.size(); ++i) {
        if (s[i] == QLatin1Char('#')) {
            return true;
        }
        if (s[i] != QLatin1Char(' ') && s[i] != QLatin1Char('\t')) {
            return false;
        }
    }
    return true;
}

LineParse parseValue(const QString &raw, int line) {
    const QString s = raw;
    if (s.isEmpty() || s.startsWith(QLatin1Char('#'))) {
        return {std::nullopt, QStringLiteral("값이 비어 있습니다")};
    }
    ParsedValue pv;
    pv.line = line;

    if (s.startsWith(QStringLiteral("\"\"\"")) || s.startsWith(QStringLiteral("'''"))) {
        return {std::nullopt, QStringLiteral("여러 줄 문자열은 지원하지 않습니다")};
    }

    if (s.startsWith(QLatin1Char('"'))) {
        QString out;
        int i = 1;
        bool closed = false;
        while (i < s.size()) {
            const QChar ch = s[i];
            if (ch == QLatin1Char('"')) {
                closed = true;
                ++i;
                break;
            }
            if (ch == QLatin1Char('\\')) {
                if (i + 1 >= s.size()) {
                    break;
                }
                const QChar e = s[i + 1];
                i += 2;
                switch (e.unicode()) {
                case 'b': out += QChar(0x08); break;
                case 't': out += QLatin1Char('\t'); break;
                case 'n': out += QLatin1Char('\n'); break;
                case 'f': out += QChar(0x0C); break;
                case 'r': out += QLatin1Char('\r'); break;
                case '"': out += QLatin1Char('"'); break;
                case '\\': out += QLatin1Char('\\'); break;
                case 'u':
                case 'U': {
                    const int len = e == QLatin1Char('u') ? 4 : 8;
                    if (i + len > s.size()) {
                        return {std::nullopt, QStringLiteral("\\%1 이스케이프가 잘렸습니다").arg(e)};
                    }
                    bool ok = false;
                    const uint cp = s.mid(i, len).toUInt(&ok, 16);
                    if (!ok || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
                        return {std::nullopt, QStringLiteral("잘못된 유니코드 이스케이프입니다")};
                    }
                    const char32_t c32 = cp;
                    out += QString::fromUcs4(&c32, 1);
                    i += len;
                    break;
                }
                default:
                    return {std::nullopt,
                            QStringLiteral("지원하지 않는 이스케이프 \\%1 입니다. 역슬래시는 \\\\ 로 쓰거나 작은따옴표 문자열을 쓰세요")
                                .arg(e)};
                }
                continue;
            }
            out += ch;
            ++i;
        }
        if (!closed) {
            return {std::nullopt, QStringLiteral("큰따옴표 문자열이 닫히지 않았습니다")};
        }
        if (!onlyTrailingComment(s, i)) {
            return {std::nullopt, QStringLiteral("문자열 뒤에 알 수 없는 내용이 있습니다")};
        }
        pv.type = ValueType::String;
        pv.value = out;
        return {pv, {}};
    }

    if (s.startsWith(QLatin1Char('\''))) {
        const int end = s.indexOf(QLatin1Char('\''), 1);
        if (end < 0) {
            return {std::nullopt, QStringLiteral("작은따옴표 문자열이 닫히지 않았습니다")};
        }
        if (!onlyTrailingComment(s, end + 1)) {
            return {std::nullopt, QStringLiteral("문자열 뒤에 알 수 없는 내용이 있습니다")};
        }
        pv.type = ValueType::String;
        pv.value = s.mid(1, end - 1);
        return {pv, {}};
    }

    // 주석 앞까지의 bare 값
    QString bare = s;
    const int hash = bare.indexOf(QLatin1Char('#'));
    if (hash >= 0) {
        bare = bare.left(hash);
    }
    bare = bare.trimmed();

    if (bare == QLatin1String("true") || bare == QLatin1String("false")) {
        pv.type = ValueType::Bool;
        pv.value = bare == QLatin1String("true");
        return {pv, {}};
    }

    static const QRegularExpression numberRe(
        QStringLiteral("^[+-]?(0|[1-9](_?[0-9])*)(\\.[0-9](_?[0-9])*)?([eE][+-]?[0-9](_?[0-9])*)?$"));
    if (numberRe.match(bare).hasMatch()) {
        QString digits = bare;
        digits.remove(QLatin1Char('_'));
        bool ok = false;
        const double d = digits.toDouble(&ok);
        if (ok) {
            pv.type = ValueType::Float;
            pv.value = d;
            return {pv, {}};
        }
    }

    if (bare.startsWith(QLatin1Char('[')) || bare.startsWith(QLatin1Char('{'))) {
        return {std::nullopt, QStringLiteral("배열·인라인 테이블은 지원하지 않습니다")};
    }
    return {std::nullopt,
            QStringLiteral("값 '%1'을(를) 해석할 수 없습니다. 문자열은 따옴표로 감싸고, 불리언은 소문자 true/false로 씁니다")
                .arg(bare)};
}

void writeOut(const QString &text) {
    const QByteArray bytes = text.toUtf8();
    std::fwrite(bytes.constData(), 1, static_cast<size_t>(bytes.size()), stdout);
    std::fflush(stdout);
}

void writeErr(const QString &text) {
    const QByteArray bytes = text.toUtf8();
    std::fwrite(bytes.constData(), 1, static_cast<size_t>(bytes.size()), stderr);
    std::fflush(stderr);
}

QString expandHome(const QString &path) {
    if (path == QLatin1String("~")) {
        return QDir::homePath();
    }
    if (path.startsWith(QStringLiteral("~/"))) {
        return QDir::homePath() + path.mid(1);
    }
    return path;
}

const QStringList &configCommands() {
    static const QStringList commands = {
        QStringLiteral("--config-path"),
        QStringLiteral("--print-default-config"),
        QStringLiteral("--init-config"),
        QStringLiteral("--check-config"),
        QStringLiteral("--show-config"),
    };
    return commands;
}

}  // namespace

QString tomlQuote(const QString &value) {
    QString out = value;
    out.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
    out.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    return QLatin1Char('"') + out + QLatin1Char('"');
}

QString configFilePath() {
#if defined(Q_OS_WIN)
    QString base = qEnvironmentVariable("APPDATA");
    if (base.isEmpty()) {
        base = QDir::homePath() + QStringLiteral("/AppData/Roaming");
    }
#elif defined(Q_OS_MACOS)
    const QString base = QDir::homePath() + QStringLiteral("/Library/Application Support");
#else
    QString base = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (base.isEmpty() || !QDir::isAbsolutePath(base)) {
        base = QDir::homePath() + QStringLiteral("/.config");
    }
#endif
    return QDir::toNativeSeparators(
        QDir(base).filePath(QString::fromLatin1(kConfigDirName) + QLatin1Char('/') + QString::fromLatin1(kConfigFileName)));
}

QString installedReadmePath() {
    const QString exeDir = QCoreApplication::instance() ? QCoreApplication::applicationDirPath() : QString();
    QStringList candidates;
    if (!exeDir.isEmpty()) {
        candidates << exeDir + QStringLiteral("/readme.txt")                       // Windows·빌드 폴더
                   << exeDir + QStringLiteral("/../Resources/readme.txt")          // macOS 앱 번들
                   << exeDir + QStringLiteral("/../share/doc/gipin/readme.txt");   // Linux prefix 설치
    }
    QString dataHome = qEnvironmentVariable("XDG_DATA_HOME");
    if (dataHome.isEmpty()) {
        dataHome = QDir::homePath() + QStringLiteral("/.local/share");
    }
    candidates << dataHome + QStringLiteral("/doc/gipin/readme.txt");
    for (const QString &c : candidates) {
        if (QFileInfo::exists(c)) {
            return QDir::toNativeSeparators(QFileInfo(c).canonicalFilePath());
        }
    }
    return {};
}

QString defaultConfigText() {
    QStringList lines = {
        QStringLiteral("# Gipin 환경설정 (config.toml)"),
        QStringLiteral("#"),
        QStringLiteral("# 화면 영역을 크롭해 플로팅 창으로 띄우는 Gipin의 사용자 설정 파일입니다. 사람과 AI 에이전트가 직접 편집합니다."),
        QStringLiteral("# 형식: TOML 1.0의 부분집합 — 최상위 `키 = 값`만, 값은 문자열(\"...\" / '...')·숫자·true/false. UTF-8."),
        QStringLiteral("#       테이블([섹션])·배열·여러 줄 문자열은 지원하지 않습니다. `#` 뒤는 주석입니다."),
        QStringLiteral("# 적용: 저장 후 다음 캡처부터 반영되고, 실행 중인 트레이는 단축키를 바로 다시 등록합니다. 재시작이 필요 없습니다."),
        QStringLiteral("# gipin은 처음 생성할 때와 설정 창에서 저장할 때만 씁니다. 설정 창은 바꾼 값의 줄만 고치고 주석은 유지합니다."),
        QStringLiteral("# 없는 키는 기본값을 씁니다. 키를 지우면 기본값으로 돌아갑니다."),
        QStringLiteral("# 잘못된 값: 그 키만 기본값을 쓰고 stderr에 경고합니다. 편집 후 `gipin --check-config`로 검사하세요."),
        QStringLiteral("# 실제로 적용되는 값과 출처 확인: `gipin --show-config`.  기본 파일 다시 보기: `gipin --print-default-config`."),
        QStringLiteral("# 비밀 값(API 키·토큰)은 없습니다."),
    };
    for (const SchemaEntry &e : schema()) {
        if (e.comment.isEmpty()) {
            continue;
        }
        lines << QString();
        for (const QString &c : e.comment) {
            lines << QStringLiteral("# ") + c;
        }
        lines << QStringLiteral("%1 = %2").arg(QString::fromLatin1(e.key), QString::fromLatin1(e.defaultLiteral));
    }
    return lines.join(QLatin1Char('\n')) + QLatin1Char('\n');
}

ConfigLoadResult parseConfigText(const QString &text) {
    ConfigLoadResult result;
    result.fileExists = true;

    QHash<QString, const SchemaEntry *> byKey;
    for (const SchemaEntry &e : schema()) {
        byKey.insert(QString::fromLatin1(e.key), &e);
    }

    static const QRegularExpression keyRe(QStringLiteral("^[A-Za-z0-9_-]+$"));
    QSet<QString> seen;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (int idx = 0; idx < lines.size(); ++idx) {
        const int lineNo = idx + 1;
        QString line = lines[idx];
        if (idx == 0 && line.startsWith(QChar(0xFEFF))) {
            line.remove(0, 1);
        }
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        if (line.startsWith(QLatin1Char('['))) {
            result.issues.append({lineNo, {}, QStringLiteral("테이블([섹션])은 지원하지 않습니다. 모든 키를 파일 최상위에 두세요")});
            continue;
        }
        const int eq = line.indexOf(QLatin1Char('='));
        if (eq < 0) {
            result.issues.append({lineNo, {}, QStringLiteral("`키 = 값` 형식이 아닙니다")});
            continue;
        }
        const QString key = line.left(eq).trimmed();
        if (!keyRe.match(key).hasMatch()) {
            result.issues.append({lineNo, key, QStringLiteral("키 이름은 영문·숫자·_·-만 씁니다(점·따옴표 키 미지원)")});
            continue;
        }
        if (seen.contains(key)) {
            result.issues.append({lineNo, key, QStringLiteral("같은 키가 두 번 있습니다. 하나만 남기세요")});
            continue;
        }
        seen.insert(key);

        const LineParse parsed = parseValue(line.mid(eq + 1).trimmed(), lineNo);
        if (!parsed.value.has_value()) {
            result.issues.append({lineNo, key, parsed.error});
            continue;
        }
        const SchemaEntry *entry = byKey.value(key, nullptr);
        if (!entry) {
            QStringList known;
            for (const SchemaEntry &e : schema()) {
                known << QString::fromLatin1(e.key);
            }
            result.issues.append(
                {lineNo, key, QStringLiteral("알 수 없는 키입니다. 지원하는 키: %1").arg(known.join(QStringLiteral(", ")))});
            continue;
        }
        if (auto err = entry->apply(*parsed.value, result.config)) {
            result.issues.append({lineNo, key, *err + QStringLiteral(" — 기본값 %1을(를) 씁니다").arg(QString::fromLatin1(entry->defaultLiteral))});
        } else {
            result.setKeys.insert(key);
        }
    }
    return result;
}

ConfigLoadResult loadConfigFile(const QString &path) {
    QFile file(path);
    if (!file.exists()) {
        return {};
    }
    if (!file.open(QIODevice::ReadOnly)) {
        ConfigLoadResult result;
        result.fileExists = true;
        result.readError = true;
        result.issues.append({0, {}, QStringLiteral("파일을 읽을 수 없습니다: %1").arg(file.errorString())});
        return result;
    }
    return parseConfigText(QString::fromUtf8(file.readAll()));
}

bool writeDefaultConfigIfMissing(const QString &path, bool *created, QString *error) {
    if (created) {
        *created = false;
    }
    if (QFileInfo::exists(path)) {
        return true;
    }
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        if (error) {
            *error = QStringLiteral("폴더를 만들 수 없습니다: %1").arg(QFileInfo(path).absolutePath());
        }
        return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    file.write(defaultConfigText().toUtf8());
    if (!file.commit()) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    if (created) {
        *created = true;
    }
    return true;
}

std::optional<QString> validateHotkey(const QString &value) {
    if (!parseHotkey(value)) {
        return QStringLiteral("'%1'은(는) 단축키가 아닙니다. 수식키 Cmd/Ctrl/Alt/Shift 하나 이상 + 키 A-Z·0-9·F1-F12 형식으로 씁니다")
            .arg(value);
    }
    return std::nullopt;
}

QString effectiveHotkey(const Config &config) {
    if (config.hotkey.compare(QLatin1String("none"), Qt::CaseInsensitive) == 0) {
        return QStringLiteral("none");
    }
    if (!config.hotkey.isEmpty()) {
        return config.hotkey;
    }
#if defined(Q_OS_MACOS)
    if (!config.macHotkey.isEmpty()) {
        return config.macHotkey;
    }
#endif
    return defaultHotkeyText();
}

QString updateConfigText(const QString &text, const QList<ConfigUpdate> &updates) {
    QStringList lines = text.split(QLatin1Char('\n'));
    for (const ConfigUpdate &update : updates) {
        const QRegularExpression keyLine(
            QStringLiteral("^\\s*%1\\s*=").arg(QRegularExpression::escape(update.key)));
        const QString replacement = update.key + QStringLiteral(" = ") + update.literal;
        bool found = false;
        for (QString &line : lines) {
            const auto match = keyLine.match(line);
            if (!match.hasMatch()) {
                continue;
            }
            // 따옴표 밖의 첫 '#'부터는 사용자가 단 주석이다.
            QChar quote;
            QString comment;
            for (qsizetype i = match.capturedLength(); i < line.size(); ++i) {
                const QChar ch = line[i];
                if (!quote.isNull()) {
                    if (ch == u'\\' && quote == u'"') {
                        ++i;
                    } else if (ch == quote) {
                        quote = QChar();
                    }
                } else if (ch == u'"' || ch == u'\'') {
                    quote = ch;
                } else if (ch == u'#') {
                    comment = QStringLiteral("  ") + line.mid(i).trimmed();
                    break;
                }
            }
            line = replacement + comment;
            found = true;
            break;
        }
        if (found) {
            continue;
        }
        while (!lines.isEmpty() && lines.constLast().trimmed().isEmpty()) {
            lines.removeLast();
        }
        lines << QString();
        for (const SchemaEntry &e : schema()) {
            if (update.key == QLatin1String(e.key)) {
                for (const QString &c : e.comment) {
                    lines << QStringLiteral("# ") + c;
                }
            }
        }
        lines << replacement << QString();
    }
    return lines.join(QLatin1Char('\n'));
}

bool saveConfigValues(const QString &path, const QList<ConfigUpdate> &updates, QString *error) {
    if (!writeDefaultConfigIfMissing(path, nullptr, error)) {
        return false;
    }
    QFile in(path);
    if (!in.open(QIODevice::ReadOnly)) {
        if (error) {
            *error = in.errorString();
        }
        return false;
    }
    const QString text = QString::fromUtf8(in.readAll());
    in.close();
    QSaveFile out(path);
    if (!out.open(QIODevice::WriteOnly) || out.write(updateConfigText(text, updates).toUtf8()) < 0 || !out.commit()) {
        if (error) {
            *error = out.errorString();
        }
        return false;
    }
    return true;
}

ResolvedValue resolveScreenshotsDir(const std::optional<QString> &cliValue, const Config &config) {
    if (cliValue.has_value() && !cliValue->trimmed().isEmpty()) {
        return {expandHome(cliValue->trimmed()), ValueSource::CommandLine};
    }
    const QString env = qEnvironmentVariable("GIPIN_SCREENSHOTS_DIR").trimmed();
    if (!env.isEmpty()) {
        return {expandHome(env), ValueSource::Environment};
    }
    if (!config.screenshotsDir.isEmpty()) {
        return {expandHome(config.screenshotsDir), ValueSource::ConfigFile};
    }
    return {osDefaultScreenshotsDir(), ValueSource::Default};
}

QString valueSourceLabel(ValueSource source) {
    switch (source) {
    case ValueSource::Default:
        return QStringLiteral("기본값");
    case ValueSource::ConfigFile:
        return QStringLiteral("config.toml");
    case ValueSource::Environment:
        return QStringLiteral("환경변수 GIPIN_SCREENSHOTS_DIR");
    case ValueSource::CommandLine:
        return QStringLiteral("명령줄 인자");
    }
    return {};
}

QString formatConfigIssue(const ConfigIssue &issue) {
    QString prefix;
    if (issue.line > 0) {
        prefix = QStringLiteral("%1번째 줄").arg(issue.line);
    }
    if (!issue.key.isEmpty()) {
        prefix += (prefix.isEmpty() ? QString() : QStringLiteral(" ")) + issue.key;
    }
    return prefix.isEmpty() ? issue.message : prefix + QStringLiteral(": ") + issue.message;
}

bool isConfigCommandArgument(const QString &argument) {
    return configCommands().contains(argument);
}

std::optional<int> runConfigCommand(const QStringList &arguments) {
    QString command;
    for (const QString &arg : arguments.mid(1)) {
        if (isConfigCommandArgument(arg)) {
            command = arg;
            break;
        }
    }
    if (command.isEmpty()) {
        return std::nullopt;
    }

    const QString path = configFilePath();

    if (command == QLatin1String("--config-path")) {
        writeOut(path + QLatin1Char('\n'));
        return 0;
    }

    if (command == QLatin1String("--print-default-config")) {
        writeOut(defaultConfigText());
        return 0;
    }

    if (command == QLatin1String("--init-config")) {
        bool created = false;
        QString error;
        if (!writeDefaultConfigIfMissing(path, &created, &error)) {
            writeErr(QStringLiteral("gipin: 설정 파일을 만들지 못했습니다: %1 (%2)\n").arg(path, error));
            return 1;
        }
        writeOut(created ? QStringLiteral("만들었습니다: %1\n").arg(path)
                         : QStringLiteral("이미 있어 그대로 두었습니다: %1\n").arg(path));
        return 0;
    }

    const ConfigLoadResult loaded = loadConfigFile(path);

    if (command == QLatin1String("--check-config")) {
        if (!loaded.fileExists) {
            writeOut(QStringLiteral("설정 파일이 없습니다: %1\n모든 키에 기본값을 씁니다. `gipin --init-config`로 주석 포함 기본 파일을 만들 수 있습니다.\n")
                         .arg(path));
            return 0;
        }
        if (loaded.issues.isEmpty()) {
            writeOut(QStringLiteral("문제 없음: %1\n").arg(path));
            return 0;
        }
        QString out = QStringLiteral("%1 에 문제 %2개:\n").arg(path).arg(loaded.issues.size());
        for (const ConfigIssue &issue : loaded.issues) {
            out += QStringLiteral("  - ") + formatConfigIssue(issue) + QLatin1Char('\n');
        }
        writeErr(out);
        return 1;
    }

    // --show-config: 지금 실행하면 실제로 적용될 값과 출처
    const Config &c = loaded.config;
    auto src = [&](const char *key) {
        return valueSourceLabel(loaded.setKeys.contains(QString::fromLatin1(key)) ? ValueSource::ConfigFile : ValueSource::Default);
    };
    const ResolvedValue shots = resolveScreenshotsDir(std::nullopt, c);
    QString out;
    out += QStringLiteral("# config_file: %1 (%2)\n")
               .arg(path, loaded.fileExists ? QStringLiteral("있음") : QStringLiteral("없음 — 기본값 사용"));
    for (const ConfigIssue &issue : loaded.issues) {
        out += QStringLiteral("# 경고: ") + formatConfigIssue(issue) + QLatin1Char('\n');
    }
    QString opacityText = QString::number(c.opacity, 'g', 6);
    if (!opacityText.contains(QLatin1Char('.')) && !opacityText.contains(QLatin1Char('e'))) {
        opacityText += QStringLiteral(".0");
    }
    out += QStringLiteral("opacity = %1  # %2\n").arg(opacityText, src("opacity"));
    out += QStringLiteral("screenshots_dir = %1  # %2\n").arg(tomlQuote(QDir::toNativeSeparators(shots.value)), valueSourceLabel(shots.source));
    out += QStringLiteral("auto_copy = %1  # %2\n")
               .arg(c.autoCopy ? QStringLiteral("true") : QStringLiteral("false"), src("auto_copy"));
    out += QStringLiteral("auto_save = %1  # %2\n")
               .arg(c.autoSave ? QStringLiteral("true") : QStringLiteral("false"), src("auto_save"));
    QString hotkeySource = src("hotkey");
#if defined(Q_OS_MACOS)
    if (c.hotkey.isEmpty() && !c.macHotkey.isEmpty()) {
        hotkeySource = src("mac_hotkey");
    }
#endif
    out += QStringLiteral("hotkey = %1  # %2\n").arg(tomlQuote(effectiveHotkey(c)), hotkeySource);
    out += QStringLiteral("fade_after_seconds = %1  # %2\n").arg(QString::number(c.fadeAfterSeconds, 'f', 1), src("fade_after_seconds"));
    writeOut(out);
    return 0;
}

}  // namespace gipin
