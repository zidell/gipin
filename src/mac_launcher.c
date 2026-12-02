#include <Carbon/Carbon.h>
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

    EventHotKeyRef hotkey_ref = NULL;
    // Cmd+Shift+4 (kVK_ANSI_4 = 0x15)
    if (RegisterEventHotKey(
            kVK_ANSI_4,
            cmdKey | shiftKey,
            hk_id,
            GetApplicationEventTarget(),
            0,
            &hotkey_ref) != noErr) {
        fprintf(stderr, "Gipin: failed to register Cmd+Shift+4\n");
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
