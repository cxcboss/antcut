#include "studio.h"
#include "core/diagnostics.h"
#include "media/mediaengine.h"
#include "media/manualsavedoutputinspectionmac.h"
#include <QAction>
#include <QEvent>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QThread>
#include <QUrl>
#import <AppKit/AppKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

// One target and one native checkbox per sheet. A restored state bit alone
// is not consent. Neither the target nor the checkbox is a QObject.
@interface AntCutSaveInspectionChoice : NSObject
@property(nonatomic, weak) NSButton *button;
@property(nonatomic, readonly) BOOL optedIn;
- (void)changed:(NSButton *)sender;
@end
@implementation AntCutSaveInspectionChoice
- (void)changed:(NSButton *)sender {
    _optedIn = sender == self.button && sender.enabled && sender.state == NSControlStateValueOn;
}
@end

namespace {
namespace C = ManualSavedOutputMac;
constexpr CGFloat accessoryHitHeight = 32; // desktop Theme.controlSm, in AppKit points
constexpr int noteLifetimeMs = 4000;
void inspectionEvent(const char *code) noexcept {
    try {
        Diagnostics::record("export.inspection_ui", {{"status", QString::fromLatin1(code)}});
    } catch (...) {
        // Diagnostics must not interfere with a confirmed Save.
    }
}
NSWindow *nativeWindow(QQuickWindow *host) {
    if (!host || !host->isVisible() || !host->handle())
        return nil;
    auto view = (__bridge NSView *)reinterpret_cast<void *>(host->winId());
    return view.window;
}
}

struct Studio::ManualVideoUi {
    enum class Phase { Sheet, Submitting, Observing, Note };
    Phase phase = Phase::Sheet;
    QString dialog, exportId, note;
    std::weak_ptr<const ManualSavedOutputWorkspaceEpoch> workspace;
    C::Window deadline;
    QPointer<QAction> stop;
    __weak NSWindow *parent = nil;
    NSSavePanel *panel = nil;
    AntCutSaveInspectionChoice *choice = nil;
    ~ManualVideoUi() {
        if (stop)
            stop->deleteLater();
    }
};

void Studio::bindManualVideoSaveWindow(QQuickWindow *window) {
    if (manualVideoHostBound || !window || QThread::currentThread() != thread() ||
        window->thread() != thread() || QGuiApplication::platformName() != QStringLiteral("cocoa"))
        return;
    manualVideoHostBound = true;
    manualVideoHost = window;
    window->installEventFilter(this);
    connect(window, &QObject::destroyed, this, [this] { invalidateManualSavedOutputScope(); });
}
bool Studio::eventFilter(QObject *object, QEvent *event) {
    if (object == manualVideoHost.data() && (event->type() == QEvent::Close || event->type() == QEvent::Hide))
        invalidateManualSavedOutputScope();
    return QObject::eventFilter(object, event);
}
bool Studio::manualVideoSheetOpen() const {
    return manualVideoUi && (manualVideoUi->phase == ManualVideoUi::Phase::Sheet ||
                             manualVideoUi->phase == ManualVideoUi::Phase::Submitting);
}
QString Studio::manualVideoNote() const {
    return manualVideoUi ? manualVideoUi->note : QString{};
}
QObject *Studio::manualVideoStopAction() const {
    return manualVideoUi ? manualVideoUi->stop.data() : nullptr;
}
bool Studio::manualVideoNoteForExport(const QString &id) const {
    return manualVideoUi && !id.isEmpty() && manualVideoUi->exportId == id;
}

void Studio::retireManualVideoUi(const QString &presentingDialog) noexcept {
    using Phase = ManualVideoUi::Phase;
    if (!manualVideoUi || (!presentingDialog.isEmpty() && manualVideoUi->phase == Phase::Submitting &&
                           manualVideoUi->dialog == presentingDialog))
        return;
    const auto old = std::exchange(manualVideoUi, {});
    // Synchronous loss of identity; no AppKit or QML reentry from a mutation,
    // Store write, shutdown or scope revoke. An old click has no live target.
    if (manualSavedOutputClosing || shuttingDown)
        return;
    QMetaObject::invokeMethod(this, [this, old] {
        const QPointer<Studio> guard(this);
        if (old->phase == Phase::Sheet && old->panel && (!manualVideoUi || manualVideoUi->panel != old->panel))
            [old->panel cancel:nil];
        if (guard && !guard->manualSavedOutputClosing && !guard->shuttingDown)
            emit guard->manualVideoUiChanged(); // getters only reflect the current operation
    }, Qt::QueuedConnection);
}

void Studio::showManualVideoNote(const std::shared_ptr<ManualVideoUi> &ui, const QString &text) {
    if (!ui || ui != manualVideoUi || manualSavedOutputClosing || shuttingDown)
        return;
    ui->phase = ManualVideoUi::Phase::Note;
    ui->note = text;
    if (ui->stop) {
        ui->stop->deleteLater();
        ui->stop.clear();
    }
    QTimer::singleShot(noteLifetimeMs, this, [this, weak = std::weak_ptr<ManualVideoUi>(ui)] {
        if (const auto old = weak.lock(); old && old == manualVideoUi)
            retireManualVideoUi();
    });
    emit manualVideoUiChanged();
}

bool Studio::requestManualVideoSave() {
    if (!manualVideoHostBound)
        return false; // Non-product/offscreen host: existing unverified FileDialog.
    if (QThread::currentThread() != thread() || ![NSThread isMainThread] || shuttingDown ||
        manualSavedOutputClosing || manualSavedOutputMutating || manualVideoSheetOpen())
        return true;
    if (manualExportRun || !media || media->exporting() || !renderers.isEmpty()) return true;
    auto *parent = nativeWindow(manualVideoHost);
    if (!parent || !parent.visible || parent.attachedSheet || NSApp.modalWindow)
        return true;

    const QPointer<Studio> guard(this);
    const auto ui = std::make_shared<ManualVideoUi>();
    ui->dialog = beginManualSavedOutputDialogScope();
    if (ui->dialog.isEmpty()) {
        // Only a pre-presentation, otherwise editable legacy draft may use
        // the original unverified panel. No retry on shutdown or stale scope.
        const bool legacy = !current.value("id").toString().isEmpty() && current.value("id") != "home" &&
            current.value("revision").toInteger(-1) < 0 && !current.value("internalTimelineDraft").toBool() &&
            current.value("trashedAt").toString().isEmpty();
        inspectionEvent(legacy ? "legacy_panel" : "scope_unavailable");
        return !legacy;
    }
    ui->workspace = manualSavedOutputWorkspace;
    ui->parent = parent;
    manualVideoUi = ui;
    QFileInfo suggested;
    try {
        suggested.setFile(suggestedExportFile());
    } catch (...) {
        inspectionEvent("suggestion_unavailable");
    }
    NSSavePanel *panel = [NSSavePanel savePanel];
    if (!guard || guard->manualVideoUi != ui)
        return true;
    if (!panel) {
        inspectionEvent("panel_unavailable");
        abandonManualSavedOutputDialogScope(ui->dialog);
        return false;
    }
    panel.title = @"导出视频";
    panel.allowedContentTypes = @[UTTypeMPEG4Movie];
    panel.allowsOtherFileTypes = NO;
    panel.canCreateDirectories = YES;
    if (suggested.filePath().isEmpty()) {
        panel.nameFieldStringValue = @"视频.mp4";
    } else {
        panel.directoryURL = [NSURL fileURLWithPath:suggested.absolutePath().toNSString() isDirectory:YES];
        panel.nameFieldStringValue = suggested.fileName().toNSString();
    }
    ui->panel = panel;
    ui->choice = [AntCutSaveInspectionChoice new];
    NSButton *check = [NSButton checkboxWithTitle:@"本次保存后本机抽检短片音画"
                                          target:ui->choice action:@selector(changed:)];
    check.allowsMixedState = NO;
    check.state = NSControlStateValueOff;
    [check sizeToFit];
    [check setFrameSize:NSMakeSize(check.frame.size.width, MAX(accessoryHitHeight, check.frame.size.height))];
    ui->choice.button = check;
    panel.accessoryView = check;
    if (!guard || guard->manualVideoUi != ui)
        return true;
    emit manualVideoUiChanged(); // claim normal modal/shortcut ownership before entering AppKit
    if (!guard || guard->manualVideoUi != ui)
        return true;
    if (nativeWindow(manualVideoHost) != parent || parent.attachedSheet || NSApp.modalWindow) {
        if (guard && guard->manualVideoUi == ui)
            guard->abandonManualSavedOutputDialogScope(ui->dialog);
        return true;
    }
    const std::weak_ptr<ManualVideoUi> weak(ui);
    [panel beginSheetModalForWindow:parent completionHandler:^(NSModalResponse response) {
        if (![NSThread isMainThread])
            return;
        const auto source = weak.lock();
        if (!guard || !source || guard->manualVideoUi != source)
            return;
        try {
            guard->finishManualVideoSheet(source, response == NSModalResponseOK);
        } catch (...) {
            // Save may already have started. Never retry or reconstruct a URL.
            inspectionEvent("reply_error");
            if (guard && guard->manualVideoUi == source)
                guard->invalidateManualSavedOutputScope();
        }
    }];
    return true; // Once presented, even Cancel consumes this invocation.
}

void Studio::finishManualVideoSheet(const std::shared_ptr<ManualVideoUi> &ui, bool saved) {
    using Phase = ManualVideoUi::Phase;
    using Decision = ManualSavedOutputDialogAcceptance::Status;
    if (!ui || ui != manualVideoUi || ui->phase != Phase::Sheet || QThread::currentThread() != thread())
        return;
    ui->phase = Phase::Submitting;
    const QPointer<Studio> guard(this);
    const auto epoch = ui->workspace.lock();
    if (!saved || shuttingDown || manualSavedOutputClosing || !epoch || epoch != manualSavedOutputWorkspace ||
        !manualSavedOutputDialog || manualSavedOutputDialog->nonce != ui->dialog ||
        !ui->parent || nativeWindow(manualVideoHost) != ui->parent) {
        inspectionEvent(saved ? "reply_stale" : "sheet_cancelled");
        if (guard && guard->manualVideoUi == ui)
            guard->invalidateManualSavedOutputScope();
        return;
    }

    // Read only this panel's single response. Preserve URL components for the
    // native acceptor; do not resolve aliases, rebuild a path or reopen by name.
    NSURL *selected = ui->panel.URL;
    NSButton *check = ui->choice.button;
    const bool wanted = ui->choice.optedIn;
    const bool checked = wanted && check && ui->panel.accessoryView == check && check.target == ui->choice &&
        check.enabled && check.state == NSControlStateValueOn;
    const QUrl url = selected.isFileURL ? QUrl::fromNSURL(selected) : QUrl{};
    ui->panel = nil;
    ui->choice = nil;
    if (!guard || guard->manualVideoUi != ui || !guard->manualSavedOutputDialog)
        return;

    const std::weak_ptr<ManualVideoUi> weak(ui);
    C::Consumer consume;
    C::Completion complete;
    if (checked && manualSavedOutputDialog->age.current() && url.isLocalFile() &&
        !selected.baseURL && !selected.isFileReferenceURL && !selected.host.length &&
        !selected.query && !selected.fragment && !selected.user && !selected.password && !selected.port &&
        url.toLocalFile() == QString::fromNSString(selected.path)) {
        try {
            auto pair = C::makeInspection();
            if (pair.consume && pair.matches) {
                complete = [guard, weak, matches = std::move(pair.matches)](C::Result result) {
                    const auto active = weak.lock();
                    if (!guard || !active || guard->manualVideoUi != active || active->phase != Phase::Observing ||
                        !guard->manualSavedOutputWorkspace || active->workspace.lock() != guard->manualSavedOutputWorkspace)
                        return;
                    bool observed = false;
                    if (result.status == C::Status::SnapshotObserved && active->deadline.current() &&
                        result.sha256.size() == 32 && result.byteCount > 0 && result.byteCount <= C::maxSnapshotBytes) {
                        try { observed = matches(result); } catch (...) { observed = false; }
                    }
                    if (!guard || guard->manualVideoUi != active || active->phase != Phase::Observing)
                        return;
                    const bool expired = result.status == C::Status::Expired || !active->deadline.current();
                    QString note;
                    if (result.status == C::Status::Cancelled)
                        note = QStringLiteral("核验已取消");
                    else if (expired)
                        note = QStringLiteral("核验超时");
                    else if (observed)
                        note = QStringLiteral("读到导出音画");
                    else if (result.status == C::Status::TooLarge)
                        note = QStringLiteral("文件过大，未核验");
                    else
                        note = QStringLiteral("本次未核验");
                    guard->showManualVideoNote(active, note);
                    inspectionEvent(observed && !expired ? "samples_observed" : "not_observed");
                };
                consume = std::move(pair.consume);
            }
        } catch (...) {
            // An unavailable inspector does not veto a genuine ordinary Save.
            inspectionEvent("inspector_unavailable");
        }
    }
    if (!guard || guard->manualVideoUi != ui || guard->manualSavedOutputWorkspace != epoch)
        return;
    const auto decision = acceptManualSavedOutputDialog(ui->dialog, url, checked, std::move(consume), std::move(complete));
    if (!guard || guard->manualVideoUi != ui)
        return; // includes Stop, mutation, second save or teardown during export signals
    ui->dialog.clear();
    if (decision.status == Decision::Rejected) {
        inspectionEvent("reply_rejected");
        showManualVideoNote(ui, QStringLiteral("请重新导出"));
        return;
    }
    if (!wanted) {
        inspectionEvent("ordinary");
        retireManualVideoUi();
        return;
    }
    if (decision.status != Decision::Admitted || decision.runNonce.isEmpty()) {
        const bool expired = decision.status == Decision::OptInExpired;
        inspectionEvent(expired ? "opt_in_expired" : "not_admitted");
        showManualVideoNote(ui, expired ? QStringLiteral("核验授权已超时") : QStringLiteral("本次未核验"));
        return;
    }
    const auto owner = manualSavedOutputOwner;
    if (!owner || owner->workspace != epoch || !owner->capture ||
        owner->capture->binding().nonce != decision.runNonce) {
        stopManualSavedOutputVerification(decision.runNonce);
        retireManualVideoUi();
        return;
    }
    ui->deadline = owner->capture->binding().window;
    ui->exportId = owner->capture->binding().exportId;
    if (owner->retired || !owner->capture->active()) {
        const auto status = owner->capture->unavailable().status;
        inspectionEvent("inactive_at_admission");
        showManualVideoNote(ui, status == C::Status::Cancelled ? QStringLiteral("核验已取消") :
            status == C::Status::Expired ? QStringLiteral("核验超时") : QStringLiteral("本次未核验"));
        return;
    }
    ui->phase = Phase::Observing;
    // A fresh cancel-only target per run. The nonce never goes to QML. A
    // queued press cannot cancel a replacement observation or the export.
    ui->stop = new QAction(this);
    connect(ui->stop.data(), &QAction::triggered, this, [this, weak, nonce = decision.runNonce] {
        const auto active = weak.lock();
        if (!active || active != manualVideoUi || active->phase != Phase::Observing)
            return;
        stopManualSavedOutputVerification(nonce);
        inspectionEvent("stop_requested");
        showManualVideoNote(active, QStringLiteral("核验已取消"));
    });
    // Even a lost observer cannot strand the optional Stop button. The
    // capture's sleep-inclusive clock, not timer delivery, gates actual I/O.
    QTimer::singleShot(C::snapshotLifetimeMs, Qt::PreciseTimer, this, [this, weak] {
        const auto active = weak.lock();
        if (active && active == manualVideoUi && active->phase == Phase::Observing && !active->deadline.current()) {
            inspectionEvent("timed_out");
            showManualVideoNote(active, QStringLiteral("核验超时"));
        }
    });
    inspectionEvent("admitted");
    emit manualVideoUiChanged();
}
