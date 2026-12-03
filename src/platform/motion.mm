#include "motion.h"
#include <QObject>
#include <QPointer>
#import <AppKit/AppKit.h>

void observeReducedMotion(QObject *owner, std::function<void(bool)> changed) {
    NSWorkspace *workspace = NSWorkspace.sharedWorkspace;
    changed(workspace.accessibilityDisplayShouldReduceMotion);
    QPointer<QObject> alive(owner);
    id token = [workspace.notificationCenter
        addObserverForName:NSWorkspaceAccessibilityDisplayOptionsDidChangeNotification
                    object:nil queue:NSOperationQueue.mainQueue
                usingBlock:^(NSNotification *) {
                    if (alive) changed(workspace.accessibilityDisplayShouldReduceMotion);
                }];
    QObject::connect(owner, &QObject::destroyed, [token, workspace] {
        [workspace.notificationCenter removeObserver:token];
    });
}
