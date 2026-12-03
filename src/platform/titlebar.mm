#include "titlebar.h"

#include <QWindow>
#import <AppKit/AppKit.h>

void hideNativeTitle(QWindow *window) {
    if (!window)
        return;
    auto view = (__bridge NSView *)reinterpret_cast<void *>(window->winId());
    view.window.titleVisibility = NSWindowTitleHidden;
}
