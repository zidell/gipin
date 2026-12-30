#include "tray_app.hpp"

#include "autostart.hpp"
#include "gipin_config.hpp"
#include "gipin_core.hpp"
#include "hotkey.hpp"
#include "settings_dialog.hpp"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QLockFile>
#include <QMenu>
#include <QPointer>
#include <QProcess>
#include <QStandardPaths>
#include <QSystemTrayIcon>
#include <QTextStream>
#include <QTimer>

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace gipin {

namespace {

void startCapture() {
#if defined(Q_OS_WIN)
    // 단축키를 받은 트레이의 전경 권한을 캡처 프로세스에 넘긴다.
    AllowSetForegroundWindow(ASFW_ANY);
#endif
    QProcess::startDetached(QCoreApplication::applicationFilePath(), {QStringLiteral("--capture")});
}

QString lockPath() {
    QString dir = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    if (dir.isEmpty()) {
        dir = QDir::tempPath();
    }
    return dir + QStringLiteral("/gipin-tray.lock");
}

}  // namespace

int runSettings(QApplication &app) {
    const QString path = configFilePath();
    writeDefaultConfigIfMissing(path);
    SettingsDialog dialog(path);
    dialog.show();
    forceActivatePlatformWindow(&dialog);
    QObject::connect(&dialog, &QDialog::finished, &app, [](int result) {
        QLockFile probe(lockPath());
        probe.setStaleLockTime(0);
        if (result == QDialog::Accepted && probe.tryLock()) {
            probe.unlock();
            QProcess::startDetached(QCoreApplication::applicationFilePath(), {QStringLiteral("--tray")});
        }
        QApplication::quit();
    });
    return app.exec();
}

int runTray(QApplication &app) {
    QLockFile lock(lockPath());
    lock.setStaleLockTime(0);
    if (!lock.tryLock()) {
        // 이미 상주 중이다. 자동 실행(--tray)은 조용히 끝내고, 앱을 직접 실행한 경우에만 설정 창을 연다.
        return app.arguments().size() > 1 ? 0 : runSettings(app);
    }

    app.setQuitOnLastWindowClosed(false);
    migrateAutostart();
    const QString path = configFilePath();
    writeDefaultConfigIfMissing(path);

    GlobalHotkey hotkey;
    QSystemTrayIcon tray(loadAppIcon());
    QMenu menu;
    QString hotkeyError;
    QString applied;
    QPointer<SettingsDialog> dialog;

    QAction *captureAction = menu.addAction(QStringLiteral("화면 캡처"));
    QAction *settingsAction = menu.addAction(QStringLiteral("설정…"));
    menu.addSeparator();
    QAction *quitAction = menu.addAction(QStringLiteral("종료"));

    const auto applyConfig = [&]() {
        const QString wanted = effectiveHotkey(loadConfigFile(path).config);
        if (wanted == applied) {
            return;
        }
        applied = wanted;
        hotkeyError.clear();
        QString notice;
        const auto parsed = parseHotkey(wanted);
        if (!parsed) {
            hotkey.unregisterHotkey();
        } else if (!hotkey.registerHotkey(*parsed, &hotkeyError, &notice)) {
            hotkeyError = QStringLiteral("%1: %2").arg(wanted, hotkeyError);
            QTextStream(stderr) << "gipin: " << hotkeyError << "\n";
            tray.showMessage(QStringLiteral("Gipin 단축키"), hotkeyError, QSystemTrayIcon::Warning);
        } else if (!notice.isEmpty()) {
            QTextStream(stderr) << "gipin: " << notice << "\n";
            tray.showMessage(QStringLiteral("Gipin 단축키"), notice);
        }
        captureAction->setText(parsed && hotkeyError.isEmpty() ? QStringLiteral("화면 캡처 (%1)").arg(wanted)
                                                              : QStringLiteral("화면 캡처"));
        tray.setToolTip(QStringLiteral("Gipin"));
        if (dialog) {
            dialog->setHotkeyStatus(hotkeyError);
        }
    };

    const auto openSettings = [&]() {
        if (!dialog) {
            dialog = new SettingsDialog(path);
            dialog->setAttribute(Qt::WA_DeleteOnClose);
            dialog->setHotkeyStatus(hotkeyError);
        }
        dialog->show();
        forceActivatePlatformWindow(dialog);
    };

    // 편집기·설정 창은 파일을 바꿔 쓰므로 폴더도 감시한다.
    QFileSystemWatcher watcher;
    QTimer reload;
    reload.setSingleShot(true);
    reload.setInterval(200);
    const auto watch = [&]() {
        watcher.addPath(QFileInfo(path).absolutePath());
        if (QFileInfo::exists(path)) {
            watcher.addPath(path);
        }
    };
    watch();
    QObject::connect(&watcher, &QFileSystemWatcher::directoryChanged, &reload, qOverload<>(&QTimer::start));
    QObject::connect(&watcher, &QFileSystemWatcher::fileChanged, &reload, qOverload<>(&QTimer::start));
    QObject::connect(&reload, &QTimer::timeout, &app, [&]() {
        watch();
        applyConfig();
    });

    QObject::connect(&hotkey, &GlobalHotkey::activated, &app, []() { startCapture(); });
    // 메뉴가 닫힌 뒤 화면을 찍는다.
    QObject::connect(captureAction, &QAction::triggered, &app,
                     [&app]() { QTimer::singleShot(250, &app, []() { startCapture(); }); });
    QObject::connect(settingsAction, &QAction::triggered, &app, openSettings);
    QObject::connect(quitAction, &QAction::triggered, &app, &QApplication::quit);
#if !defined(Q_OS_MACOS)
    QObject::connect(&tray, &QSystemTrayIcon::activated, &app, [](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger) {
            startCapture();
        }
    });
#endif

    tray.setContextMenu(&menu);
    tray.show();
    applyConfig();
    return app.exec();
}

}  // namespace gipin
