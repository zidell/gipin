#include "hotkey.hpp"

#include <QCoreApplication>
#include <QStringList>

#if defined(Q_OS_WIN)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#elif defined(Q_OS_MACOS)
#include <Carbon/Carbon.h>
#include <QList>

// 시스템 단축키(스크린샷 등)는 Carbon 등록보다 우선한다. 공개 API가 없어 CoreGraphics의 비공개 함수를 쓴다.
extern "C" {
int CGSGetSymbolicHotKeyValue(int hotKey, UniChar *equivalent, UniChar *keyCode, int *modifiers);
bool CGSIsSymbolicHotKeyEnabled(int hotKey);
int CGSSetSymbolicHotKeyEnabled(int hotKey, bool enabled);
}
#else
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QList>
#endif

namespace gipin {

std::optional<Hotkey> parseHotkey(const QString &text) {
    Hotkey out;
    int keys = 0;
    for (const QString &raw : text.split(QLatin1Char('+'))) {
        const QString part = raw.trimmed().toLower();
        if (part == u"cmd" || part == u"command" || part == u"meta" || part == u"win" || part == u"super") {
            out.command = true;
        } else if (part == u"ctrl" || part == u"control") {
            out.control = true;
        } else if (part == u"alt" || part == u"option" || part == u"opt") {
            out.alt = true;
        } else if (part == u"shift") {
            out.shift = true;
        } else if (part.size() == 1 && part[0] >= u'a' && part[0] <= u'z') {
            out.key = Qt::Key_A + (part[0].unicode() - u'a');
            ++keys;
        } else if (part.size() == 1 && part[0] >= u'0' && part[0] <= u'9') {
            out.key = Qt::Key_0 + (part[0].unicode() - u'0');
            ++keys;
        } else {
            bool ok = false;
            const int f = part.startsWith(u'f') ? part.mid(1).toInt(&ok) : 0;
            if (!ok || f < 1 || f > 12) {
                return std::nullopt;
            }
            out.key = Qt::Key_F1 + f - 1;
            ++keys;
        }
    }
    if (keys != 1 || !(out.command || out.control || out.alt || out.shift)) {
        return std::nullopt;
    }
    return out;
}

QString formatHotkey(const Hotkey &hotkey) {
    QStringList parts;
    if (hotkey.control) {
        parts << QStringLiteral("Ctrl");
    }
    if (hotkey.alt) {
#if defined(Q_OS_MACOS)
        parts << QStringLiteral("Option");
#else
        parts << QStringLiteral("Alt");
#endif
    }
    if (hotkey.shift) {
        parts << QStringLiteral("Shift");
    }
    if (hotkey.command) {
#if defined(Q_OS_MACOS)
        parts << QStringLiteral("Cmd");
#elif defined(Q_OS_WIN)
        parts << QStringLiteral("Win");
#else
        parts << QStringLiteral("Meta");
#endif
    }
    if (hotkey.key >= Qt::Key_F1 && hotkey.key <= Qt::Key_F12) {
        parts << QStringLiteral("F%1").arg(hotkey.key - Qt::Key_F1 + 1);
    } else {
        parts << QString(QChar(hotkey.key));
    }
    return parts.join(QLatin1Char('+'));
}

QString defaultHotkeyText() {
#if defined(Q_OS_MACOS)
    return QStringLiteral("Cmd+Shift+4");
#else
    return QStringLiteral("Ctrl+Shift+4");
#endif
}

std::optional<Hotkey> hotkeyFromSequence(const QKeySequence &sequence) {
    if (sequence.isEmpty()) {
        return std::nullopt;
    }
    const QKeyCombination combo = sequence[0];
    const Qt::KeyboardModifiers mods = combo.keyboardModifiers();
    Hotkey out;
#if defined(Q_OS_MACOS)
    // Qt는 macOS에서 Cmd를 ControlModifier, Ctrl을 MetaModifier로 알린다.
    out.command = mods.testFlag(Qt::ControlModifier);
    out.control = mods.testFlag(Qt::MetaModifier);
#else
    out.control = mods.testFlag(Qt::ControlModifier);
    out.command = mods.testFlag(Qt::MetaModifier);
#endif
    out.alt = mods.testFlag(Qt::AltModifier);
    out.shift = mods.testFlag(Qt::ShiftModifier);
    int key = combo.key();
    // Shift+숫자는 기호(Ctrl+$ 등)로 들어오므로 숫자로 되돌린다.
    const qsizetype symbol = QStringLiteral(")!@#$%^&*(").indexOf(QChar(key));
    if (key < 0x80 && symbol >= 0) {
        key = Qt::Key_0 + static_cast<int>(symbol);
        out.shift = true;
    }
    out.key = key;
    const bool supported = (key >= Qt::Key_A && key <= Qt::Key_Z) || (key >= Qt::Key_0 && key <= Qt::Key_9) ||
                           (key >= Qt::Key_F1 && key <= Qt::Key_F12);
    if (!supported || !(out.command || out.control || out.alt || out.shift)) {
        return std::nullopt;
    }
    return out;
}

QKeySequence sequenceFromHotkey(const Hotkey &hotkey) {
    Qt::KeyboardModifiers mods;
#if defined(Q_OS_MACOS)
    mods.setFlag(Qt::ControlModifier, hotkey.command);
    mods.setFlag(Qt::MetaModifier, hotkey.control);
#else
    mods.setFlag(Qt::ControlModifier, hotkey.control);
    mods.setFlag(Qt::MetaModifier, hotkey.command);
#endif
    mods.setFlag(Qt::AltModifier, hotkey.alt);
    mods.setFlag(Qt::ShiftModifier, hotkey.shift);
    return QKeySequence(QKeyCombination(mods, static_cast<Qt::Key>(hotkey.key)));
}

#if defined(Q_OS_WIN)

struct GlobalHotkey::Impl {
    static inline Impl *active = nullptr;
    GlobalHotkey *owner = nullptr;
    HHOOK hook = nullptr;
    Hotkey wanted;
    DWORD vk = 0;
    bool down = false;

    static bool pressed(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

    // RegisterHotKey보다 먼저 받으므로 다른 프로그램이 같은 키를 등록해도 Gipin이 처리한다.
    static LRESULT CALLBACK proc(int code, WPARAM wParam, LPARAM lParam) {
        Impl *self = active;
        if (code == HC_ACTION && self) {
            const auto *key = reinterpret_cast<const KBDLLHOOKSTRUCT *>(lParam);
            const bool keyDown = wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN;
            if (key->vkCode == self->vk) {
                if (!keyDown && self->down) {
                    self->down = false;
                    return 1;
                }
                const Hotkey &h = self->wanted;
                if (keyDown && h.control == pressed(VK_CONTROL) && h.alt == pressed(VK_MENU) &&
                    h.shift == pressed(VK_SHIFT) && h.command == (pressed(VK_LWIN) || pressed(VK_RWIN))) {
                    if (!self->down) {
                        self->down = true;
                        if (h.command) {
                            // Win 키를 떼어도 시작 메뉴가 열리지 않게 빈 키를 끼운다.
                            keybd_event(0xE8, 0, 0, 0);
                            keybd_event(0xE8, 0, KEYEVENTF_KEYUP, 0);
                        }
                        QMetaObject::invokeMethod(self->owner, &GlobalHotkey::activated, Qt::QueuedConnection);
                    }
                    return 1;
                }
            }
        }
        return CallNextHookEx(nullptr, code, wParam, lParam);
    }
};

GlobalHotkey::GlobalHotkey(QObject *parent) : QObject(parent), impl_(new Impl) {
    impl_->owner = this;
}

bool GlobalHotkey::registerHotkey(const Hotkey &hotkey, QString *error, QString *) {
    unregisterHotkey();
    impl_->wanted = hotkey;
    // A-Z·0-9의 가상 키 코드는 Qt::Key와 같다.
    impl_->vk = hotkey.key >= Qt::Key_F1 ? VK_F1 + (hotkey.key - Qt::Key_F1) : static_cast<DWORD>(hotkey.key);
    Impl::active = impl_;
    impl_->hook = SetWindowsHookExW(WH_KEYBOARD_LL, &Impl::proc, GetModuleHandleW(nullptr), 0);
    if (!impl_->hook && error) {
        *error = QStringLiteral("키보드 훅을 설치할 수 없습니다 (%1)").arg(GetLastError());
    }
    return impl_->hook != nullptr;
}

void GlobalHotkey::unregisterHotkey() {
    if (impl_->hook) {
        UnhookWindowsHookEx(impl_->hook);
        impl_->hook = nullptr;
    }
    impl_->down = false;
}

void GlobalHotkey::onShortcutPressed(const QString &, const QString &, qlonglong) {}

#elif defined(Q_OS_MACOS)

struct GlobalHotkey::Impl {
    EventHandlerRef handler = nullptr;
    EventHotKeyRef ref = nullptr;
    QList<int> disabled;  // 등록해 둔 동안 끈 시스템 단축키

    static OSStatus handle(EventHandlerCallRef, EventRef, void *data) {
        emit static_cast<GlobalHotkey *>(data)->activated();
        return noErr;
    }
};

namespace {

UInt32 macKeyCode(int key) {
    static const UInt32 letters[] = {
        kVK_ANSI_A, kVK_ANSI_B, kVK_ANSI_C, kVK_ANSI_D, kVK_ANSI_E, kVK_ANSI_F, kVK_ANSI_G, kVK_ANSI_H, kVK_ANSI_I,
        kVK_ANSI_J, kVK_ANSI_K, kVK_ANSI_L, kVK_ANSI_M, kVK_ANSI_N, kVK_ANSI_O, kVK_ANSI_P, kVK_ANSI_Q, kVK_ANSI_R,
        kVK_ANSI_S, kVK_ANSI_T, kVK_ANSI_U, kVK_ANSI_V, kVK_ANSI_W, kVK_ANSI_X, kVK_ANSI_Y, kVK_ANSI_Z};
    static const UInt32 digits[] = {kVK_ANSI_0, kVK_ANSI_1, kVK_ANSI_2, kVK_ANSI_3, kVK_ANSI_4,
                                    kVK_ANSI_5, kVK_ANSI_6, kVK_ANSI_7, kVK_ANSI_8, kVK_ANSI_9};
    static const UInt32 functions[] = {kVK_F1, kVK_F2, kVK_F3, kVK_F4,  kVK_F5,  kVK_F6,
                                       kVK_F7, kVK_F8, kVK_F9, kVK_F10, kVK_F11, kVK_F12};
    if (key >= Qt::Key_F1) return functions[key - Qt::Key_F1];
    if (key >= Qt::Key_A) return letters[key - Qt::Key_A];
    return digits[key - Qt::Key_0];
}

}  // namespace

GlobalHotkey::GlobalHotkey(QObject *parent) : QObject(parent), impl_(new Impl) {
    const EventTypeSpec type{kEventClassKeyboard, kEventHotKeyPressed};
    InstallApplicationEventHandler(&Impl::handle, 1, &type, this, &impl_->handler);
}

bool GlobalHotkey::registerHotkey(const Hotkey &hotkey, QString *error, QString *notice) {
    unregisterHotkey();
    UInt32 mods = 0;
    if (hotkey.command) mods |= cmdKey;
    if (hotkey.control) mods |= controlKey;
    if (hotkey.alt) mods |= optionKey;
    if (hotkey.shift) mods |= shiftKey;
    // NSEvent 수식키 비트: Shift 17, Control 18, Option 19, Command 20.
    const int flags = (hotkey.shift << 17) | (hotkey.control << 18) | (hotkey.alt << 19) | (hotkey.command << 20);
    for (int symbolic = 0; symbolic < 256; ++symbolic) {
        UniChar equivalent = 0;
        UniChar code = 0;
        int modifiers = 0;
        if (CGSGetSymbolicHotKeyValue(symbolic, &equivalent, &code, &modifiers) == 0 && code == macKeyCode(hotkey.key) &&
            (modifiers & 0x1E0000) == flags && CGSIsSymbolicHotKeyEnabled(symbolic)) {
            CGSSetSymbolicHotKeyEnabled(symbolic, false);
            impl_->disabled << symbolic;
        }
    }
    if (!impl_->disabled.isEmpty() && notice) {
        *notice = QStringLiteral("겹치는 macOS 단축키는 Gipin이 실행 중인 동안 꺼 둡니다");
    }
    const EventHotKeyID id{'GIPN', 1};
    const OSStatus status =
        RegisterEventHotKey(macKeyCode(hotkey.key), mods, id, GetApplicationEventTarget(), 0, &impl_->ref);
    if (status != noErr) {
        impl_->ref = nullptr;
        if (error) {
            *error = QStringLiteral("단축키를 등록할 수 없습니다 (OSStatus %1)").arg(status);
        }
        return false;
    }
    return true;
}

void GlobalHotkey::unregisterHotkey() {
    if (impl_->ref) {
        UnregisterEventHotKey(impl_->ref);
        impl_->ref = nullptr;
    }
    for (const int symbolic : std::as_const(impl_->disabled)) {
        CGSSetSymbolicHotKeyEnabled(symbolic, true);
    }
    impl_->disabled.clear();
}

void GlobalHotkey::onShortcutPressed(const QString &, const QString &, qlonglong) {}

#else

namespace {

const QString kService = QStringLiteral("org.kde.kglobalaccel");
const QString kPath = QStringLiteral("/kglobalaccel");
const QString kInterface = QStringLiteral("org.kde.KGlobalAccel");

QStringList actionId() {
    return {QStringLiteral("gipin"), QStringLiteral("capture"), QStringLiteral("Gipin"), QStringLiteral("화면 캡처")};
}

QDBusMessage accelCall(const QString &method, const QVariantList &args) {
    QDBusMessage message = QDBusMessage::createMethodCall(kService, kPath, kInterface, method);
    message.setArguments(args);
    return QDBusConnection::sessionBus().call(message, QDBus::Block, 2000);
}

}  // namespace

struct GlobalHotkey::Impl {
    bool registered = false;
    // 키를 넘겨받기 전의 소유 동작과 그 연결
    QList<std::pair<QStringList, QList<int>>> taken;
};

GlobalHotkey::GlobalHotkey(QObject *parent) : QObject(parent), impl_(new Impl) {
    qDBusRegisterMetaType<QList<int>>();
    QDBusConnection::sessionBus().connect(kService, QStringLiteral("/component/gipin"),
                                          QStringLiteral("org.kde.kglobalaccel.Component"),
                                          QStringLiteral("globalShortcutPressed"), this,
                                          SLOT(onShortcutPressed(QString, QString, qlonglong)));
}

bool GlobalHotkey::registerHotkey(const Hotkey &hotkey, QString *error, QString *notice) {
    unregisterHotkey();
    const auto fail = [error](const QString &message) {
        if (error) {
            *error = message;
        }
        return false;
    };
    QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
    if (!bus || !bus->isServiceRegistered(kService).value()) {
        return fail(QStringLiteral("KDE 전역 단축키 서비스가 없습니다. 데스크톱 설정에서 `gipin`을 단축키에 연결하세요"));
    }

    QList<int> keys{sequenceFromHotkey(hotkey)[0].toCombined()};
    // KDE는 Shift+숫자를 기호 키(Ctrl+$)로도 보낸다.
    if (hotkey.shift && hotkey.key >= Qt::Key_0 && hotkey.key <= Qt::Key_9) {
        Hotkey symbol = hotkey;
        symbol.shift = false;
        symbol.key = QStringLiteral(")!@#$%^&*(")[hotkey.key - Qt::Key_0].unicode();
        keys << sequenceFromHotkey(symbol)[0].toCombined();
    }

    // 다른 동작이 쓰는 키는 그 연결에서 빼고 가져온다. 시스템 설정의 단축키 화면과 같은 호출이다.
    QStringList takenFrom;
    for (const int key : keys) {
        const QStringList owner = accelCall(QStringLiteral("action"), {key}).arguments().value(0).toStringList();
        if (owner.size() < 4 || owner[0].isEmpty() || owner[0] == u"gipin") {
            continue;
        }
        const QList<int> before =
            qdbus_cast<QList<int>>(accelCall(QStringLiteral("shortcut"), {owner}).arguments().value(0));
        QList<int> after = before;
        after.removeAll(key);
        accelCall(QStringLiteral("setForeignShortcut"), {owner, QVariant::fromValue(after)});
        const QStringList now = accelCall(QStringLiteral("action"), {key}).arguments().value(0).toStringList();
        if (!now.value(0).isEmpty() && now.value(0) != u"gipin") {
            return fail(QStringLiteral("%1의 '%2'에서 단축키를 가져오지 못했습니다").arg(owner[2], owner[3]));
        }
        impl_->taken.append({owner, before});
        takenFrom << QStringLiteral("%1의 '%2'").arg(owner[2], owner[3]);
    }
    if (!takenFrom.isEmpty() && notice) {
        *notice = QStringLiteral("%1에 연결돼 있던 키를 Gipin이 가져왔습니다").arg(takenFrom.join(QStringLiteral(", ")));
    }

    accelCall(QStringLiteral("doRegister"), {actionId()});
    constexpr uint kSetPresent = 2;
    constexpr uint kNoAutoloading = 4;
    const QDBusMessage reply = accelCall(
        QStringLiteral("setShortcut"),
        {actionId(), QVariant::fromValue(keys), QVariant::fromValue<uint>(kSetPresent | kNoAutoloading)});
    if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty()) {
        return fail(QStringLiteral("KDE 단축키 등록에 실패했습니다: %1").arg(reply.errorMessage()));
    }
    const QList<int> assigned = qdbus_cast<QList<int>>(reply.arguments().constFirst());
    impl_->registered = true;
    if (assigned.isEmpty() || assigned.constFirst() == 0) {
        return fail(QStringLiteral("다른 동작이 이미 쓰는 단축키입니다"));
    }
    return true;
}

void GlobalHotkey::unregisterHotkey() {
    if (impl_->registered) {
        accelCall(QStringLiteral("unregister"), {QStringLiteral("gipin"), QStringLiteral("capture")});
        impl_->registered = false;
    }
    for (const auto &[owner, keys] : std::as_const(impl_->taken)) {
        accelCall(QStringLiteral("setForeignShortcut"), {owner, QVariant::fromValue(keys)});
    }
    impl_->taken.clear();
}

void GlobalHotkey::onShortcutPressed(const QString &component, const QString &action, qlonglong) {
    if (component == u"gipin" && action == u"capture") {
        emit activated();
    }
}

#endif

GlobalHotkey::~GlobalHotkey() {
    unregisterHotkey();
#if defined(Q_OS_WIN)
    Impl::active = nullptr;
#elif defined(Q_OS_MACOS)
    if (impl_->handler) {
        RemoveEventHandler(impl_->handler);
    }
#endif
    delete impl_;
}

}  // namespace gipin
