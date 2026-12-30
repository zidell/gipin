#include "autostart.hpp"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#if defined(Q_OS_WIN)
#include <QSettings>
#endif

namespace gipin {

#if defined(Q_OS_WIN)

namespace {
const QString kRunKey = QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run");
const QString kRunValue = QStringLiteral("Gipin");
}  // namespace

bool autostartEnabled() {
    return QSettings(kRunKey, QSettings::NativeFormat).contains(kRunValue);
}

bool setAutostartEnabled(bool enabled, QString *error) {
    QSettings run(kRunKey, QSettings::NativeFormat);
    if (enabled) {
        run.setValue(kRunValue, QStringLiteral("\"%1\" --tray")
                                    .arg(QDir::toNativeSeparators(QCoreApplication::applicationFilePath())));
    } else {
        run.remove(kRunValue);
    }
    run.sync();
    if (run.status() != QSettings::NoError) {
        if (error) {
            *error = QStringLiteral("레지스트리에 쓸 수 없습니다");
        }
        return false;
    }
    return true;
}

void migrateAutostart() {}

#else

namespace {

QString autostartPath() {
#if defined(Q_OS_MACOS)
    // 예전 상주 리스너와 같은 라벨을 써서 이중 등록을 막는다.
    return QDir::homePath() + QStringLiteral("/Library/LaunchAgents/dev.zidell.gipin.hotkey.plist");
#else
    QString base = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (base.isEmpty()) {
        base = QDir::homePath() + QStringLiteral("/.config");
    }
    return base + QStringLiteral("/autostart/dev.zidell.Gipin.desktop");
#endif
}

QString autostartText() {
#if defined(Q_OS_MACOS)
    return QStringLiteral(
               "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
               "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
               "<plist version=\"1.0\">\n<dict>\n"
               "  <key>Label</key><string>dev.zidell.gipin.hotkey</string>\n"
               "  <key>ProgramArguments</key>\n"
               "  <array><string>%1</string><string>--tray</string></array>\n"
               "  <key>RunAtLoad</key><true/>\n"
               "  <key>ProcessType</key><string>Interactive</string>\n"
               "</dict>\n</plist>\n")
        .arg(QCoreApplication::applicationFilePath().toHtmlEscaped());
#else
    return QStringLiteral(
               "[Desktop Entry]\n"
               "Type=Application\n"
               "Name=Gipin\n"
               "Exec=\"%1\" --tray\n"
               "Icon=dev.zidell.Gipin\n"
               "Terminal=false\n"
               "X-KDE-DBUS-Restricted-Interfaces=org.kde.KWin.ScreenShot2\n")
        .arg(QCoreApplication::applicationFilePath());
#endif
}

}  // namespace

bool autostartEnabled() {
    return QFileInfo::exists(autostartPath());
}

bool setAutostartEnabled(bool enabled, QString *error) {
    const QString path = autostartPath();
    if (!enabled) {
        if (QFileInfo::exists(path) && !QFile::remove(path)) {
            if (error) {
                *error = QStringLiteral("파일을 지울 수 없습니다: %1").arg(path);
            }
            return false;
        }
        return true;
    }
    QDir().mkpath(QFileInfo(path).absolutePath());
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(autostartText().toUtf8()) < 0 || !file.commit()) {
        if (error) {
            *error = file.errorString();
        }
        return false;
    }
    return true;
}

void migrateAutostart() {
#if defined(Q_OS_MACOS)
    QFile file(autostartPath());
    if (file.open(QIODevice::ReadOnly) && file.readAll().contains("<string>--hotkey</string>")) {
        file.close();
        setAutostartEnabled(true);
    }
#endif
}

#endif

}  // namespace gipin
