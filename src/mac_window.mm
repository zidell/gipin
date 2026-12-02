#include "mac_window.hpp"

#include <QGuiApplication>

#import <AppKit/AppKit.h>
#import <CoreGraphics/CoreGraphics.h>

#include <cmath>
#include <unistd.h>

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
        if (@available(macOS 14.0, *)) {
            [NSApp activate];
        } else {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
            [NSApp activateIgnoringOtherApps:YES];
#pragma clang diagnostic pop
        }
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

std::optional<QRect> queryMacActiveWindowRect() {
    if (QGuiApplication::platformName() != QLatin1String("cocoa")) {
        return std::nullopt;
    }
    NSRunningApplication *frontApp = [[NSWorkspace sharedWorkspace] frontmostApplication];
    const pid_t selfPid = ::getpid();
    const pid_t frontPid = frontApp ? [frontApp processIdentifier] : -1;

    CFArrayRef windowList = CGWindowListCopyWindowInfo(
        kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements,
        kCGNullWindowID);
    if (!windowList) {
        return std::nullopt;
    }

    auto findTopWindowForPid = [&](pid_t targetPid) -> std::optional<QRect> {
        const CFIndex count = CFArrayGetCount(windowList);
        for (CFIndex i = 0; i < count; ++i) {
            NSDictionary *info = (__bridge NSDictionary *)CFArrayGetValueAtIndex(windowList, i);
            if (!info) {
                continue;
            }
            const pid_t ownerPid = [[info objectForKey:(__bridge NSString *)kCGWindowOwnerPID] intValue];
            if (ownerPid == selfPid) {
                continue;
            }
            if (targetPid > 0 && ownerPid != targetPid) {
                continue;
            }
            const int layer = [[info objectForKey:(__bridge NSString *)kCGWindowLayer] intValue];
            if (layer != 0) {
                continue;
            }
            const double alpha = [[info objectForKey:(__bridge NSString *)kCGWindowAlpha] doubleValue];
            if (alpha <= 0.01) {
                continue;
            }
            NSDictionary *boundsDict = [info objectForKey:(__bridge NSString *)kCGWindowBounds];
            CGRect cgRect = CGRectZero;
            if (!boundsDict || !CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)boundsDict, &cgRect)) {
                continue;
            }
            const int w = static_cast<int>(std::lround(cgRect.size.width));
            const int h = static_cast<int>(std::lround(cgRect.size.height));
            if (w < 32 || h < 32) {
                continue;
            }
            return QRect(
                static_cast<int>(std::lround(cgRect.origin.x)),
                static_cast<int>(std::lround(cgRect.origin.y)),
                w,
                h);
        }
        return std::nullopt;
    };

    std::optional<QRect> result;
    if (frontPid > 0 && frontPid != selfPid) {
        result = findTopWindowForPid(frontPid);
    }
    if (!result.has_value()) {
        result = findTopWindowForPid(-1);
    }

    CFRelease(windowList);
    return result;
}

}  // namespace gipin
