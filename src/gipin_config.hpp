#pragma once

#include <QList>
#include <QSet>
#include <QString>
#include <QVariant>

#include <optional>

namespace gipin {

// 사용자 환경설정 (config.toml). 키·기본값·설명의 단일 원본은 gipin_config.cpp의 스키마 표다.
struct Config {
    double opacity = 1.0;
    QString screenshotsDir;  // 빈 문자열이면 OS 기본 폴더
    bool autoCopy = true;
    bool autoSave = true;
    QString hotkey;     // 빈 문자열이면 OS 기본 단축키, "none"이면 끔
    QString macHotkey;  // 예전 키. hotkey가 비었을 때 macOS에서만 쓴다
    double fadeAfterSeconds = 2.0;  // 0이면 사라지지 않음
};

struct ConfigIssue {
    int line = 0;  // 0이면 줄과 무관한 문제
    QString key;
    QString message;
};

struct ConfigLoadResult {
    Config config;
    bool fileExists = false;
    bool readError = false;
    QList<ConfigIssue> issues;
    QSet<QString> setKeys;  // 파일에서 유효하게 지정된 키
};

enum class ValueSource {
    Default,
    ConfigFile,
    Environment,
    CommandLine,
};

struct ResolvedValue {
    QString value;
    ValueSource source = ValueSource::Default;
};

// 실제 활성 사용자 설정 파일 경로.
// Linux: ${XDG_CONFIG_HOME:-~/.config}/gipin/config.toml
// macOS: ~/Library/Application Support/gipin/config.toml
// Windows: %APPDATA%\gipin\config.toml
QString configFilePath();

// 이 실행 파일과 함께 설치된 readme.txt 후보 경로(존재하는 첫 번째). 없으면 빈 문자열.
QString installedReadmePath();

QString defaultConfigText();
ConfigLoadResult parseConfigText(const QString &text);
ConfigLoadResult loadConfigFile(const QString &path);

// 파일이 없을 때만 주석 포함 기본 설정을 원자적으로 쓴다. 이미 있으면 건드리지 않고 true.
bool writeDefaultConfigIfMissing(const QString &path, bool *created = nullptr, QString *error = nullptr);

// "Cmd+Shift+4" 같은 단축키 문자열 검사. 유효하면 std::nullopt, 아니면 오류 설명.
std::optional<QString> validateHotkey(const QString &value);

// 지금 등록할 단축키 문자열("none"이면 끔).
QString effectiveHotkey(const Config &config);

inline constexpr double kMaxFadeAfterSeconds = 3600.0;

struct ConfigUpdate {
    QString key;
    QString literal;  // TOML 값 그대로
};

// 해당 키의 값만 바꾸고 나머지 줄과 주석은 유지한다. 없는 키는 설명 주석과 함께 덧붙인다.
QString updateConfigText(const QString &text, const QList<ConfigUpdate> &updates);
bool saveConfigValues(const QString &path, const QList<ConfigUpdate> &updates, QString *error = nullptr);
QString tomlQuote(const QString &value);

// 자동 저장 폴더 결정: --screenshots-dir > GIPIN_SCREENSHOTS_DIR > config.toml > OS 기본값.
ResolvedValue resolveScreenshotsDir(const std::optional<QString> &cliValue, const Config &config);

QString valueSourceLabel(ValueSource source);
QString formatConfigIssue(const ConfigIssue &issue);

// --config-path 등 GUI 없이 처리하는 설정 명령. 처리했으면 종료 코드를, 아니면 std::nullopt.
std::optional<int> runConfigCommand(const QStringList &arguments);
bool isConfigCommandArgument(const QString &argument);

}  // namespace gipin
