#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>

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

static char g_gipin_path[PATH_MAX];

static int resolve_gipin_binary(int argc, char *argv[]) {
    if (argc >= 2 && argv[1][0] != '\0') {
        snprintf(g_gipin_path, sizeof(g_gipin_path), "%s", argv[1]);
        return 0;
    }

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
    int n = snprintf(g_gipin_path, sizeof(g_gipin_path), "%s/Gipin", dir);
    return (n > 0 && (size_t)n < sizeof(g_gipin_path)) ? 0 : -1;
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
        char *spawn_argv[] = {g_gipin_path, NULL};
        pid_t pid = 0;
        if (posix_spawn(&pid, g_gipin_path, NULL, NULL, spawn_argv, environ) != 0) {
            fprintf(stderr, "gipin-hotkey: failed to launch %s\n", g_gipin_path);
        }
    }
    return noErr;
}

int main(int argc, char *argv[]) {
    @autoreleasepool {
        if (resolve_gipin_binary(argc, argv) != 0) {
            fprintf(stderr, "gipin-hotkey: failed to resolve Gipin binary path\n");
            return 1;
        }

        signal(SIGCHLD, SIG_IGN);

        NSApplication *app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyProhibited];

        EventTypeSpec event_type;
        event_type.eventClass = kEventClassKeyboard;
        event_type.eventKind = kEventHotKeyPressed;

        EventHandlerRef handler_ref = NULL;
        if (InstallApplicationEventHandler(&handle_hotkey, 1, &event_type, NULL, &handler_ref) != noErr) {
            fprintf(stderr, "gipin-hotkey: failed to install event handler\n");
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
            fprintf(stderr, "gipin-hotkey: failed to register Cmd+Shift+4\n");
            RemoveEventHandler(handler_ref);
            return 1;
        }

        [app run];

        if (hotkey_ref) {
            UnregisterEventHotKey(hotkey_ref);
        }
        if (handler_ref) {
            RemoveEventHandler(handler_ref);
        }
    }
    return 0;
}
