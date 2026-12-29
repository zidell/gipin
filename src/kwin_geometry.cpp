#include "kwin_geometry.hpp"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QDir>
#include <QTemporaryFile>
#include <QTimer>

#include <utility>

namespace gipin {

namespace {

// KWin 스크립트의 답을 한 번 받고 스크립트를 내린 뒤 사라진다.
class GeometryQuery : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "dev.zidell.Gipin.GeometryQuery")

public:
    GeometryQuery(QObject *owner, std::function<void(const QString &)> done)
        : QObject(owner), done_(std::move(done)) {}

    void start() {
        static int sequence = 0;
        const QString id = QStringLiteral("%1_%2").arg(QCoreApplication::applicationPid()).arg(++sequence);
        const QString path = QStringLiteral("/GeometryQuery/") + id;
        QDBusConnection bus = QDBusConnection::sessionBus();
        script_.setFileTemplate(QDir::tempPath() + QStringLiteral("/gipin-geometry-XXXXXX.js"));
        if (!bus.registerObject(path, this, QDBusConnection::ExportScriptableSlots) || !script_.open()) {
            report(QString());
            return;
        }
        script_.write(QStringLiteral(R"(workspace.windowList().forEach(function (window) {
    if (window.pid === %1) {
        const g = window.frameGeometry;
        callDBus("%2", "%3", "dev.zidell.Gipin.GeometryQuery", "report",
                 [g.x, g.y, g.width, g.height].join(","));
    }
});
)")
                          .arg(QCoreApplication::applicationPid())
                          .arg(bus.baseService(), path)
                          .toUtf8());
        script_.flush();

        name_ = QStringLiteral("gipin-geometry-") + id;
        QDBusInterface scripting(QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
                                 QStringLiteral("org.kde.kwin.Scripting"), bus);
        const QDBusReply<int> loaded = scripting.call(QStringLiteral("loadScript"), script_.fileName(), name_);
        if (!loaded.isValid() || loaded.value() < 0) {
            report(QString());
            return;
        }
        QDBusInterface(QStringLiteral("org.kde.KWin"),
                       QStringLiteral("/Scripting/Script%1").arg(loaded.value()),
                       QStringLiteral("org.kde.kwin.Script"), bus)
            .call(QStringLiteral("run"));
        QTimer::singleShot(500, this, [this]() { report(QString()); });
    }

public Q_SLOTS:
    Q_SCRIPTABLE void report(const QString &geometry) {
        if (!done_) {
            return;
        }
        if (!name_.isEmpty()) {
            QDBusInterface(QStringLiteral("org.kde.KWin"), QStringLiteral("/Scripting"),
                           QStringLiteral("org.kde.kwin.Scripting"), QDBusConnection::sessionBus())
                .call(QStringLiteral("unloadScript"), name_);
        }
        const auto done = std::exchange(done_, nullptr);
        deleteLater();
        done(geometry);
    }

private:
    std::function<void(const QString &)> done_;
    QTemporaryFile script_;
    QString name_;
};

}  // namespace

void queryPinGeometry(QObject *owner, std::function<void(const QString &)> done) {
    (new GeometryQuery(owner, std::move(done)))->start();
}

}  // namespace gipin

#include "kwin_geometry.moc"
