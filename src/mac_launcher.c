#include <Carbon/Carbon.h>
#include <ctype.h>
#include <libgen.h>
#include <limits.h>
#include <mach-o/dyld.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

extern char **environ;

static char g_ui_path[PATH_MAX];

static int resolve_ui_binary(void) {
    char exe_buf[PATH_MAX];
    uint32_t size = sizeof(exe_buf);
    if (_NSGetExecutablePath(exe_buf, &size) != 0) {
        return -1;
    }

    char resolved[PATH_MAX];
    const char *base_path = realpath(exe_buf, resolved) ? resolved : exe_buf;
    char dir_copy[PATH_MAX];
    snprintf(dir_copy, sizeof(dir_copy), "%s", base_path);
    const char *dir = dirname(dir_copy);
    int n = snprintf(g_ui_path, sizeof(g_ui_path), "%s/GipinUI", dir);
    return (n > 0 && (size_t)n < sizeof(g_ui_path)) ? 0 : -1;
}


// ---- mac_hotkey: ~/Library/Application Support/gipin/config.toml ----
// 문법과 허용값은 GipinUI의 gipin_config.cpp(validateMacHotkey)와 같다. 이 리스너는 Qt 없이 그 키 하나만 읽는다.
// 잘못됐거나 없으면 경고를 남기고 기본값 Cmd+Shift+4를 쓴다(LaunchAgent KeepAlive 재시작 루프를 피하려고 종료하지 않는다).

#define GIPIN_DEFAULT_HOTKEY "Cmd+Shift+4"

typedef struct {
    const char *name;
    UInt32 code;
} KeyName;

static const KeyName kKeyNames[] = {
    {"a", kVK_ANSI_A}, {"b", kVK_ANSI_B}, {"c", kVK_ANSI_C}, {"d", kVK_ANSI_D}, {"e", kVK_ANSI_E},
    {"f", kVK_ANSI_F}, {"g", kVK_ANSI_G}, {"h", kVK_ANSI_H}, {"i", kVK_ANSI_I}, {"j", kVK_ANSI_J},
    {"k", kVK_ANSI_K}, {"l", kVK_ANSI_L}, {"m", kVK_ANSI_M}, {"n", kVK_ANSI_N}, {"o", kVK_ANSI_O},
    {"p", kVK_ANSI_P}, {"q", kVK_ANSI_Q}, {"r", kVK_ANSI_R}, {"s", kVK_ANSI_S}, {"t", kVK_ANSI_T},
    {"u", kVK_ANSI_U}, {"v", kVK_ANSI_V}, {"w", kVK_ANSI_W}, {"x", kVK_ANSI_X}, {"y", kVK_ANSI_Y},
    {"z", kVK_ANSI_Z},
    {"0", kVK_ANSI_0}, {"1", kVK_ANSI_1}, {"2", kVK_ANSI_2}, {"3", kVK_ANSI_3}, {"4", kVK_ANSI_4},
    {"5", kVK_ANSI_5}, {"6", kVK_ANSI_6}, {"7", kVK_ANSI_7}, {"8", kVK_ANSI_8}, {"9", kVK_ANSI_9},
    {"f1", kVK_F1}, {"f2", kVK_F2}, {"f3", kVK_F3}, {"f4", kVK_F4}, {"f5", kVK_F5}, {"f6", kVK_F6},
    {"f7", kVK_F7}, {"f8", kVK_F8}, {"f9", kVK_F9}, {"f10", kVK_F10}, {"f11", kVK_F11}, {"f12", kVK_F12},
};

// "Cmd+Shift+4" → keycode/modifiers. 성공 0, 실패 -1.
static int parse_hotkey(const char *text, UInt32 *out_code, UInt32 *out_mods) {
    char buf[128];
    if (snprintf(buf, sizeof(buf), "%s", text) >= (int)sizeof(buf)) {
        return -1;
    }
    UInt32 mods = 0;
    int key_count = 0;
    UInt32 code = 0;
    char *save = NULL;
    for (char *tok = strtok_r(buf, "+", &save); tok; tok = strtok_r(NULL, "+", &save)) {
        while (isspace((unsigned char)*tok)) {
            ++tok;
        }
        char *end = tok + strlen(tok);
        while (end > tok && isspace((unsigned char)end[-1])) {
            *--end = '\0';
        }
        for (char *p = tok; *p; ++p) {
            *p = (char)tolower((unsigned char)*p);
        }
        if (!strcmp(tok, "cmd") || !strcmp(tok, "command")) {
            mods |= cmdKey;
        } else if (!strcmp(tok, "shift")) {
            mods |= shiftKey;
        } else if (!strcmp(tok, "option") || !strcmp(tok, "opt") || !strcmp(tok, "alt")) {
            mods |= optionKey;
        } else if (!strcmp(tok, "ctrl") || !strcmp(tok, "control")) {
            mods |= controlKey;
        } else {
            int found = 0;
            for (size_t i = 0; i < sizeof(kKeyNames) / sizeof(kKeyNames[0]); ++i) {
                if (!strcmp(tok, kKeyNames[i].name)) {
                    code = kKeyNames[i].code;
                    found = 1;
                    break;
                }
            }
            if (!found) {
                return -1;
            }
            ++key_count;
        }
    }
    if (key_count != 1 || mods == 0) {
        return -1;
    }
    *out_code = code;
    *out_mods = mods;
    return 0;
}

// config.toml에서 최상위 `mac_hotkey = "..."`(또는 '...') 값을 읽는다. 찾으면 1, 없으면 0, 형식 오류 -1.
static int read_config_hotkey(char *out, size_t out_size) {
    const char *home = getenv("HOME");
    if (!home) {
        return 0;
    }
    char path[PATH_MAX];
    snprintf(path, sizeof(path), "%s/Library/Application Support/gipin/config.toml", home);
    FILE *fp = fopen(path, "r");
    if (!fp) {
        return 0;
    }
    char line[512];
    int result = 0;
    while (fgets(line, sizeof(line), fp)) {
        char *p = line;
        while (*p == ' ' || *p == '\t') {
            ++p;
        }
        const char *key = "mac_hotkey";
        const size_t key_len = strlen(key);
        if (strncmp(p, key, key_len) != 0) {
            continue;
        }
        p += key_len;
        while (*p == ' ' || *p == '\t') {
            ++p;
        }
        if (*p != '=') {
            continue;
        }
        ++p;
        while (*p == ' ' || *p == '\t') {
            ++p;
        }
        const char quote = *p;
        if (quote != '"' && quote != '\'') {
            result = -1;
            break;
        }
        ++p;
        char *close = strchr(p, quote);
        if (!close || (size_t)(close - p) >= out_size || memchr(p, '\\', (size_t)(close - p))) {
            result = -1;
            break;
        }
        memcpy(out, p, (size_t)(close - p));
        out[close - p] = '\0';
        result = 1;
        break;
    }
    fclose(fp);
    return result;
}

static OSStatus handle_hotkey(EventHandlerCallRef next_handler, EventRef event, void *user_data) {
    (void)next_handler;
    (void)user_data;

    EventHotKeyID hk_id;
    if (GetEventParameter(
            event,
            kEventParamDirectObject,
            typeEventHotKeyID,
            NULL,
            sizeof(hk_id),
            NULL,
            &hk_id) == noErr &&
        hk_id.signature == 'GIPN' && hk_id.id == 1) {
        char *spawn_argv[] = {g_ui_path, NULL};
        pid_t pid = 0;
        if (posix_spawn(&pid, g_ui_path, NULL, NULL, spawn_argv, environ) != 0) {
            fprintf(stderr, "Gipin: failed to launch %s\n", g_ui_path);
        }
    }
    return noErr;
}

int main(int argc, char *argv[]) {
    if (resolve_ui_binary() != 0) {
        fprintf(stderr, "Gipin: failed to resolve GipinUI binary path\n");
        return 1;
    }

    // Normal launch (direct CLI, `open /Applications/Gipin.app`, etc.) execs Qt UI directly.
    if (argc < 2 || strcmp(argv[1], "--hotkey") != 0) {
        char **ui_argv = (char **)calloc((size_t)argc + 1, sizeof(char *));
        if (!ui_argv) {
            return 1;
        }
        ui_argv[0] = g_ui_path;
        for (int i = 1; i < argc; ++i) {
            ui_argv[i] = argv[i];
        }
        ui_argv[argc] = NULL;
        execv(g_ui_path, ui_argv);
        fprintf(stderr, "Gipin: failed to exec %s\n", g_ui_path);
        free(ui_argv);
        return 1;
    }

    // --hotkey mode: pure Carbon listener (no Qt/AppKit linkage, ~5MB physical footprint).
    signal(SIGCHLD, SIG_IGN);

    EventTypeSpec event_type;
    event_type.eventClass = kEventClassKeyboard;
    event_type.eventKind = kEventHotKeyPressed;

    EventHandlerRef handler_ref = NULL;
    if (InstallApplicationEventHandler(&handle_hotkey, 1, &event_type, NULL, &handler_ref) != noErr) {
        fprintf(stderr, "Gipin: failed to install hotkey event handler\n");
        return 1;
    }

    EventHotKeyID hk_id;
    hk_id.signature = 'GIPN';
    hk_id.id = 1;

    char hotkey_text[128] = GIPIN_DEFAULT_HOTKEY;
    UInt32 key_code = kVK_ANSI_4;
    UInt32 key_mods = cmdKey | shiftKey;
    char configured[128];
    const int config_state = read_config_hotkey(configured, sizeof(configured));
    if (config_state < 0) {
        fprintf(stderr, "Gipin: config.toml mac_hotkey is not a quoted string; using %s\n", GIPIN_DEFAULT_HOTKEY);
    } else if (config_state > 0) {
        if (parse_hotkey(configured, &key_code, &key_mods) == 0) {
            snprintf(hotkey_text, sizeof(hotkey_text), "%s", configured);
        } else {
            fprintf(stderr, "Gipin: invalid mac_hotkey \"%s\" in config.toml; using %s\n", configured, GIPIN_DEFAULT_HOTKEY);
            key_code = kVK_ANSI_4;
            key_mods = cmdKey | shiftKey;
        }
    }

    EventHotKeyRef hotkey_ref = NULL;
    OSStatus reg = RegisterEventHotKey(key_code, key_mods, hk_id, GetApplicationEventTarget(), 0, &hotkey_ref);
    if (reg != noErr && strcmp(hotkey_text, GIPIN_DEFAULT_HOTKEY) != 0) {
        fprintf(stderr, "Gipin: failed to register %s; falling back to %s\n", hotkey_text, GIPIN_DEFAULT_HOTKEY);
        snprintf(hotkey_text, sizeof(hotkey_text), "%s", GIPIN_DEFAULT_HOTKEY);
        reg = RegisterEventHotKey(kVK_ANSI_4, cmdKey | shiftKey, hk_id, GetApplicationEventTarget(), 0, &hotkey_ref);
    }
    if (reg != noErr) {
        fprintf(stderr, "Gipin: failed to register %s\n", hotkey_text);
        RemoveEventHandler(handler_ref);
        return 1;
    }

    EventRef event = NULL;
    while (ReceiveNextEvent(0, NULL, kEventDurationForever, true, &event) == noErr) {
        SendEventToEventTarget(event, GetEventDispatcherTarget());
        ReleaseEvent(event);
    }

    if (hotkey_ref) {
        UnregisterEventHotKey(hotkey_ref);
    }
    if (handler_ref) {
        RemoveEventHandler(handler_ref);
    }
    return 0;
}
