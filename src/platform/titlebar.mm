#include "titlebar.h"

#include <QGuiApplication>
#include <QWindow>
#import <AppKit/AppKit.h>

void hideNativeTitle(QWindow *window) {
    // Only the Cocoa platform plugin returns an NSView from winId().
    if (!window || QGuiApplication::platformName() != QStringLiteral("cocoa"))
        return;
    auto view = (__bridge NSView *)reinterpret_cast<void *>(window->winId());
    view.window.titleVisibility = NSWindowTitleHidden;
}
