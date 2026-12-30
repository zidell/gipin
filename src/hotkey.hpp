#pragma once

#include <QKeySequence>
#include <QObject>
#include <QString>

#include <optional>

namespace gipin {

// "Cmd+Shift+4" 형식의 단축키. key는 Qt::Key_A..Z, Key_0..9, Key_F1..F12.
struct Hotkey {
    bool command = false;  // macOS Cmd, Windows 키, Linux Meta
    bool control = false;
    bool alt = false;
    bool shift = false;
    int key = 0;
};

// 수식키 하나 이상 + 키 하나. 해석할 수 없으면 std::nullopt.
std::optional<Hotkey> parseHotkey(const QString &text);
QString formatHotkey(const Hotkey &hotkey);
QString defaultHotkeyText();

// 설정 창의 QKeySequenceEdit 값과 변환. 지원하지 않는 조합이면 std::nullopt.
std::optional<Hotkey> hotkeyFromSequence(const QKeySequence &sequence);
QKeySequence sequenceFromHotkey(const Hotkey &hotkey);

// 전역 단축키 등록. Linux는 KDE KGlobalAccel, Windows는 RegisterHotKey, macOS는 Carbon.
class GlobalHotkey : public QObject {
    Q_OBJECT
public:
    explicit GlobalHotkey(QObject *parent = nullptr);
    ~GlobalHotkey() override;

    // 기존 등록을 풀고 새로 등록한다. 실패하면 false와 이유.
    bool registerHotkey(const Hotkey &hotkey, QString *error);
    void unregisterHotkey();

signals:
    void activated();

private slots:
    void onShortcutPressed(const QString &component, const QString &action, qlonglong timestamp);

private:
    struct Impl;
    Impl *impl_;
};

}  // namespace gipin
