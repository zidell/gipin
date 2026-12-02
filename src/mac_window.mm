#include "mac_window.hpp"

#include <QGuiApplication>

#import <AppKit/AppKit.h>

namespace gipin {

namespace {

NSWindow *nsWindowForWidget(QWidget *widget) {
    if (!widget || QGuiApplication::platformName() != QLatin1String("cocoa")) {
        return nil;
    }
    widget->winId();
    NSView *view = reinterpret_cast<NSView *>(widget->winId());
    if (!view) {
        return nil;
    }
    return [view window];
}

}  // namespace

void configureMacOverlayWindow(QWidget *widget) {
    NSWindow *nsWin = nsWindowForWidget(widget);
    if (!nsWin) {
        return;
    }
    [nsWin setLevel:NSMainMenuWindowLevel + 1];
    [nsWin setCollectionBehavior:
               NSWindowCollectionBehaviorCanJoinAllSpaces |
               NSWindowCollectionBehaviorFullScreenAuxiliary |
               NSWindowCollectionBehaviorStationary];
    [nsWin setHasShadow:NO];
    [nsWin setAnimationBehavior:NSWindowAnimationBehaviorNone];
    [nsWin setAcceptsMouseMovedEvents:YES];
    [nsWin setIgnoresMouseEvents:NO];

    void (^activateOverlay)(void) = ^{
        [[NSRunningApplication currentApplication]
            activateWithOptions:NSApplicationActivateAllWindows |
                                NSApplicationActivateIgnoringOtherApps];
        [NSApp activateIgnoringOtherApps:YES];
        [nsWin makeKeyAndOrderFront:nil];
        [nsWin orderFrontRegardless];
    };
    activateOverlay();
    dispatch_async(dispatch_get_main_queue(), activateOverlay);
}

void configureMacFloatingWindow(QWidget *widget) {
    NSWindow *nsWin = nsWindowForWidget(widget);
    if (!nsWin) {
        return;
    }
    [nsWin setLevel:NSFloatingWindowLevel];
    [nsWin setCollectionBehavior:
               NSWindowCollectionBehaviorCanJoinAllSpaces |
               NSWindowCollectionBehaviorFullScreenAuxiliary];
    [nsWin setHidesOnDeactivate:NO];
    [nsWin setAnimationBehavior:NSWindowAnimationBehaviorNone];
    [nsWin orderFrontRegardless];
}

}  // namespace gipin
