#pragma once
#include "typedproposalproof.h"
#include "core/store.h"
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include "platform/assistantprocess.h"
#include <QSet>
#include <QQueue>
#include <QThreadPool>
#include <QTimer>
#include <QTemporaryDir>
#include <QVariant>
#include <functional>
#include <atomic>
#include <memory>
#include <optional>
#include <source_location>
#ifdef Q_OS_MACOS
#include "media/manualsavedoutputmac.h"
class QQuickWindow;
#endif
class MediaEngine;
class VoicePlayer;
class AudioCatalog;
class QFutureWatcherBase;
namespace ProposalSourceProof { struct Monitor; struct LiveFile; }
namespace TypedIntentSession { class Compiled; }
namespace SelectedPlanHost { struct Run; }
namespace SelectedPlanHistory {
// Local reconstruction data, NOT admission, a send permit, or proof of a live review.
// A later durable reader may supply these exact strings after receipt verification.
struct ReplayClock { QString receiptDigest, before, after; };
}
namespace MixedCompositionHost { struct Run; }
namespace RoleCompositionHost { struct Run; }
namespace NormalDraftRoleHandoff { struct LiveState; }
namespace NormalDraftRolePaired { class Run; }

class Studio : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList projects READ projects NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList folders READ folders NOTIFY libraryChanged)
    Q_PROPERTY(QString projectSortMode READ projectSortMode NOTIFY projectOrderingChanged)
    Q_PROPERTY(QStringList manualProjectOrder READ manualProjectOrder NOTIFY projectOrderingChanged)
    Q_PROPERTY(QVariantMap proxyEncoding READ proxyEncoding NOTIFY proxyEncodingChanged)
    Q_PROPERTY(QVariantList importActivity READ importActivity NOTIFY importActivityChanged)
    Q_PROPERTY(QVariantList assets READ assets NOTIFY assetsChanged)
    Q_PROPERTY(int assetRevision READ assetRevision NOTIFY assetsChanged)
    Q_PROPERTY(int assetCatalogRevision READ assetCatalogRevision NOTIFY assetCatalogChanged)
    Q_PROPERTY(int assetCount READ assetCount NOTIFY assetCatalogChanged)
    Q_PROPERTY(QString assetCategory READ assetCategory WRITE setAssetCategory NOTIFY assetCategoryChanged)
    Q_PROPERTY(bool hasVisualAsset READ hasVisualAsset NOTIFY assetCatalogChanged)
    Q_PROPERTY(QVariantMap shotSearch READ shotSearch NOTIFY shotSearchChanged)
    Q_PROPERTY(bool sourceRecognitionUiEnabled READ sourceRecognitionUiEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool ordinaryWholeSubmissionUiEnabled READ ordinaryWholeSubmissionUiEnabled NOTIFY settingsChanged)
    Q_PROPERTY(bool longSourceNativeUiEnabled READ longSourceNativeUiEnabled NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap longSourceNativeConsent READ longSourceNativeConsent NOTIFY sourceRecognitionChanged)
    Q_PROPERTY(bool selectedPlanAvailable READ selectedPlanAvailable NOTIFY selectedPlanChanged)
    Q_PROPERTY(bool mixedCompositionUiEnabled READ mixedCompositionUiEnabled NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap sourceRecognitionConsent READ sourceRecognitionConsent NOTIFY sourceRecognitionChanged)
    Q_PROPERTY(QVariantList transitions READ transitions CONSTANT)
    Q_PROPERTY(QVariantList transitionCuts READ transitionCuts NOTIFY projectChanged)
    Q_PROPERTY(QVariantMap beatDraft READ beatDraft NOTIFY beatDraftChanged)
    Q_PROPERTY(QVariantList pendingProposals READ pendingProposals NOTIFY jobsChanged)
    Q_PROPERTY(QVariantList libraryAudioRows READ libraryAudioRows NOTIFY libraryAudioChanged)
    Q_PROPERTY(QVariantList cachedLibraryAudio READ cachedLibraryAudio NOTIFY libraryAudioChanged)
    Q_PROPERTY(QString libraryAudioStatus READ libraryAudioStatus NOTIFY libraryAudioChanged)
    Q_PROPERTY(bool libraryAudioSearching READ libraryAudioSearching NOTIFY libraryAudioChanged)
    Q_PROPERTY(bool libraryAudioHasMore READ libraryAudioHasMore NOTIFY libraryAudioChanged)
    Q_PROPERTY(QString libraryAudioPreviewId READ libraryAudioPreviewId NOTIFY libraryAudioChanged)
    Q_PROPERTY(QStringList libraryAudioAdding READ libraryAudioAdding NOTIFY libraryAudioChanged)
    Q_PROPERTY(QVariantMap project READ project NOTIFY projectChanged)
    Q_PROPERTY(QString projectId READ projectId NOTIFY projectChanged)
    Q_PROPERTY(QVariantList messages READ messages NOTIFY conversationChanged)
    Q_PROPERTY(QVariantList activeAssistantMessages READ activeAssistantMessages NOTIFY jobsChanged)
    Q_PROPERTY(QVariantList attachments READ attachments NOTIFY conversationChanged)
    Q_PROPERTY(QVariantList jobs READ jobs NOTIFY jobsChanged)
    Q_PROPERTY(QVariantList activeJobsView READ activeJobsView NOTIFY jobsChanged)
    Q_PROPERTY(QVariantList timelineClips READ timelineClips NOTIFY timelineClipsChanged)
    Q_PROPERTY(QVariantList exportTasks READ exportTasks NOTIFY exportsChanged)
    Q_PROPERTY(QVariantList homePlans READ homePlans NOTIFY jobsChanged)
    Q_PROPERTY(QVariantList stickerPresets READ stickerPresets NOTIFY stickerPresetsChanged)
    Q_PROPERTY(QVariantList styles READ styles NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap referenceTasks READ referenceTasks NOTIFY referenceTasksChanged)
    Q_PROPERTY(QVariantMap stemTasks READ stemTasks NOTIFY stemTasksChanged)
    Q_PROPERTY(QVariantMap transcriptionTasks READ transcriptionTasks NOTIFY transcriptionTasksChanged)
    Q_PROPERTY(QVariantMap speechReview READ speechReview NOTIFY speechReviewChanged)
    Q_PROPERTY(QVariantMap portraitReport READ portraitReport NOTIFY finishToolsChanged)
    Q_PROPERTY(QVariantMap qualityReport READ qualityReport NOTIFY finishToolsChanged)
    Q_PROPERTY(bool finishToolsRunning READ finishToolsRunning NOTIFY finishToolsChanged)
    Q_PROPERTY(bool stemModelReady READ stemModelReady NOTIFY stemTasksChanged)
    Q_PROPERTY(QVariantList connections READ connections NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList voiceOptions READ voiceOptions NOTIFY settingsChanged)
    Q_PROPERTY(QStringList speakingClipIds READ speakingClipIds NOTIFY clipSpeechChanged)
    Q_PROPERTY(QVariantMap voiceModel READ voiceModel NOTIFY voiceModelChanged)
    Q_PROPERTY(QString previewVoiceId READ previewVoiceId NOTIFY voicePreviewChanged)
    Q_PROPERTY(QString previewVoiceStatus READ previewVoiceStatus NOTIFY voicePreviewChanged)
    Q_PROPERTY(QVariantList memories READ memories NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList usage READ usage NOTIFY usageChanged)
    Q_PROPERTY(QVariantList history READ history NOTIFY projectChanged)
    Q_PROPERTY(QString status READ status NOTIFY feedbackChanged)
    Q_PROPERTY(QString error READ error NOTIFY feedbackChanged)
    Q_PROPERTY(QString panel READ panel WRITE setPanel NOTIFY panelChanged)
    Q_PROPERTY(QString selectedClipId READ selectedClipId WRITE setSelectedClipId NOTIFY selectionChanged)
    Q_PROPERTY(QStringList selectedClipIds READ selectedClipIds NOTIFY selectionChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)
    Q_PROPERTY(bool editBlocked READ editBlocked NOTIFY busyChanged)
    Q_PROPERTY(bool reduceMotion READ reduceMotion NOTIFY reduceMotionChanged)
    Q_PROPERTY(bool saved READ saved NOTIFY feedbackChanged)
    Q_PROPERTY(QString previewQuality READ previewQuality WRITE setPreviewQuality NOTIFY settingsChanged)
    Q_PROPERTY(QString speechMode READ speechMode WRITE setSpeechMode NOTIFY settingsChanged)
    Q_PROPERTY(bool autoMemory READ autoMemory NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList sources READ sources NOTIFY settingsChanged)
    Q_PROPERTY(QString outputDirectory READ outputDirectory WRITE setOutputDirectory NOTIFY settingsChanged)
    Q_PROPERTY(QVariantList editorSkills READ editorSkills CONSTANT)
    Q_PROPERTY(QString activeSkillId READ activeSkillId WRITE setActiveSkillId NOTIFY settingsChanged)
    Q_PROPERTY(QString activeStyleId READ activeStyleId WRITE setActiveStyleId NOTIFY settingsChanged)
    Q_PROPERTY(
        QString activeConnectionId READ activeConnectionId WRITE setActiveConnectionId NOTIFY settingsChanged)
    Q_PROPERTY(QString managerConnectionId READ managerConnectionId NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap editorModelChoices READ editorModelChoices NOTIFY settingsChanged)
    Q_PROPERTY(QVariantMap managerModelChoices READ managerModelChoices NOTIFY settingsChanged)
    Q_PROPERTY(QString dataPath READ dataPath CONSTANT)
    Q_PROPERTY(QUrl appearanceSettingsUrl READ appearanceSettingsUrl CONSTANT)
  public:
    Studio(const QString &directory, MediaEngine *media, QObject *parent = nullptr);
    ~Studio() override;
    QVariantList projects() const;
    QVariantList folders() const;
    Q_INVOKABLE QVariantMap projectLibraryState(QString previous = {}) const;
    QString projectSortMode() const;
    QStringList manualProjectOrder() const;
    QVariantMap project() const;
    QString projectId() const { return current.value("id").toString(); }
    QString previewQuality() const { return prefs["previewQuality"].toString("720"); }
    QString speechMode() const { return prefs["speechMode"].toString("performance"); }
    void setPreviewQuality(const QString &value);
    void setSpeechMode(const QString &value);
    QVariantMap proxyEncoding() const { return encodingState; }
    QVariantList importActivity() const { return importRows; }
    QVariantList assets() const;
    int assetCount() const;
    QString assetCategory() const { return binCategory; }
    void setAssetCategory(const QString &category);
    int assetRevision() const { return assetGeneration; }
    int assetCatalogRevision() const { return catalogGeneration; }
    bool hasVisualAsset() const;
    Q_INVOKABLE QVariantMap assetById(const QString &id) const;
    Q_INVOKABLE QStringList matchingAssetIds(const QString &query, const QString &category) const;
    QVariantList transitions() const;
    QVariantList transitionCuts() const;
    QVariantMap beatDraft() const { return beatDraftState.toVariantMap(); }
    Q_INVOKABLE QVariantList beatMusicChoices() const;
    Q_INVOKABLE void generateBeatDraft(const QString &musicKey, int targetSeconds, int beatsPerCut);
    Q_INVOKABLE void replanBeatDraft(int beatsPerCut);
    Q_INVOKABLE void changeBeatShot(int row);
    Q_INVOKABLE void lockBeatShot(int row);
    Q_INVOKABLE void loadBeatPreview(QObject *player);
    Q_INVOKABLE bool commitBeatDraft();
    Q_INVOKABLE void clearBeatDraft();
    QVariantList pendingProposals() const;
    Q_INVOKABLE QVariantMap pendingProposal(const QString &id) const;
    Q_INVOKABLE void loadPendingProposalPreview(const QString &id,QObject *player);
    Q_INVOKABLE bool applyPendingProposal(const QString &id);
    Q_INVOKABLE bool discardPendingProposal(const QString &id);
    QVariantList messages() const;
    Q_INVOKABLE QVariantMap messagePage(int limit) const;
    QVariantList activeAssistantMessages() const;
    QVariantList attachments() const;
    QVariantList jobs() const;
    Q_INVOKABLE QVariantList sessionBatches() const;
    Q_INVOKABLE QVariantList sessionExports() const;
    Q_INVOKABLE QVariantList styleSnapshot() const { return styles(); }
    void expireTrash();
    Q_INVOKABLE bool changeLibraryProjects(const QString &operation, const QStringList &ids);
    Q_INVOKABLE QVariantMap projectJobStates() const { return db.projectJobStates(); }
    QVariantList activeJobsView() const;
    Q_INVOKABLE QVariantMap jobSummaryById(const QString &id) const;
    QVariantList timelineClips() const;
    QVariantList exportTasks() const;
    QVariantList homePlans() const;
    QVariantList stickerPresets() const { return db.list("stickerPresets").toVariantList(); }
    QVariantList styles() const;
    QVariantMap referenceTasks() const { return referenceStates; }
    QVariantMap stemTasks() const { return stemStates; }
    QVariantMap transcriptionTasks() const { return transcriptionStates; }
    QVariantMap speechReview() const { return speechReviewData.toVariantMap(); }
    bool stemModelReady() const;
    QVariantList connections() const;
    QVariantList voiceOptions() const;
    QStringList speakingClipIds() const { return readingClips.values(); }
    QVariantMap voiceModel() const { return modelState; }
    QString previewVoiceId() const { return auditionId; }
    QString previewVoiceStatus() const { return auditionStatus; }
    QVariantList memories() const;
    QVariantList usage() const;
    Q_INVOKABLE int requestUsageReport(const QVariantMap &filters, int page, bool includeChoices);
    QVariantList history() const;
    QString status() const {
        return statusText;
    }
    QString error() const {
        return errorText;
    }
    QUrl appearanceSettingsUrl() const { return QUrl::fromLocalFile(directory + "/appearance.ini"); }
    QString dataPath() const {
        return directory;
    }
    QString panel() const {
        return activePanel;
    }
    bool reduceMotion() const { return reducedMotion; }
    bool saved() const {
        return persisted;
    }
    bool busy() const;
    bool editBlocked() const { return busy() && !runningFilm(projectId()); }
    bool autoMemory() const;
    QVariantList sources() const {
        return db.list("sources").toVariantList();
    }
    QString outputDirectory() const;
    void setOutputDirectory(const QString &value);
    QString activeStyleId() const;
    QString activeConnectionId() const;
    QString managerConnectionId() const;
    QVariantMap editorModelChoices() const;
    QVariantMap managerModelChoices() const { return prefs["managerModelChoices"].toObject().toVariantMap(); }
    void setActiveStyleId(const QString &);
    QVariantList editorSkills() const;
    QString activeSkillId() const { return prefs["editorSkillId"].toString("auto"); }
    void setActiveSkillId(const QString &id);
    void setActiveConnectionId(const QString &);
    QString selectedClipId() const {
        return selection;
    }
    void setSelectedClipId(const QString &id);
    QStringList selectedClipIds() const { return clipSelection; }
    Q_INVOKABLE void setClipSelection(const QStringList &ids, const QString &primary);
    void setPanel(const QString &);
    Q_INVOKABLE void newProject(const QString &name);
    Q_INVOKABLE void openProject(const QString &id);
    Q_INVOKABLE void openProjectFromLibrary(const QString &id);
    Q_INVOKABLE void projectWorkspaceReady(const QString &id);
    Q_INVOKABLE void reportPreviewMode(bool fullscreen, bool blocked);
    Q_INVOKABLE void reportEditorFocusTransfer(bool transferred, bool locked);
    Q_INVOKABLE void goHome();
    Q_INVOKABLE void reviseMotionGraphics(const QStringList &clipIds, const QVariantMap &design);
    Q_INVOKABLE void reviseMotionGraphic(const QString &clipId, const QVariantMap &design);
    Q_INVOKABLE QVariantMap previewTailTrim(int shortenMs);
    Q_INVOKABLE bool applyTailTrim(const QString &token);
    Q_INVOKABLE void cancelTailTrim(const QString &token);
    Q_INVOKABLE void perform(const QString &type, const QVariantMap &args);
    Q_INVOKABLE void copyTimeline(bool cut, bool attributes, bool ripple = false);
    Q_INVOKABLE void pasteTimeline(bool attributes);
    Q_INVOKABLE void importUrls(const QVariantList &urls);
    Q_INVOKABLE void importBinUrls(const QVariantList &urls);
    Q_INVOKABLE void dropTimelineUrls(const QVariantList &urls, qint64 at, const QVariantMap &placement = {});
    Q_INVOKABLE void dropTimelineAsset(const QString &assetId, qint64 at, const QVariantMap &placement = {});
    QVariantMap shotSearch() const { return shotState; }
    Q_INVOKABLE void requestShotSearch(const QString &query, bool wholeSource = false);
    Q_INVOKABLE void indexShotAsset(const QString &assetId);
    Q_INVOKABLE void cancelShotIndex();
    Q_INVOKABLE QVariantMap shotPreviewAsset(const QString &resultId);
    Q_INVOKABLE bool appendSearchShot(const QString &resultId);
    Q_INVOKABLE void requestPreviewProxy(const QString &assetId);
    Q_INVOKABLE void retryProxy(const QString &assetId);
    QVariantList libraryAudioRows() const { return audioRows.toVariantList(); }
    QVariantList cachedLibraryAudio() const;
    QString libraryAudioStatus() const { return audioStatus; }
    bool libraryAudioSearching() const { return audioSearching; }
    bool libraryAudioHasMore() const { return audioHasMore; }
    QString libraryAudioPreviewId() const { return audioPreviewId; }
    QStringList libraryAudioAdding() const { return audioAdding.values(); }
    Q_INVOKABLE void searchLibraryAudio(const QString &kind, const QString &query, bool more = false);
    Q_INVOKABLE void previewLibraryAudio(const QString &id);
    Q_INVOKABLE void stopLibraryAudio();
    Q_INVOKABLE void addLibraryAudio(const QString &id, qint64 at);
    Q_INVOKABLE void copyLibraryAudioCredit(const QString &id);
    Q_INVOKABLE void attachUrls(const QVariantList &urls);
    Q_INVOKABLE void attachProject(const QString &id);
    Q_INVOKABLE void attachFolder(const QString &id);
    Q_INVOKABLE void attachLibraryItems(const QVariantList &items);
    Q_INVOKABLE void setAttachmentRole(const QString &id, const QString &role);
    Q_INVOKABLE void removeAttachment(const QString &id);
    Q_INVOKABLE QString selectedPlanDraftHint(const QString &project, const QString &text) const;
    Q_INVOKABLE bool send(const QString &text);
    Q_INVOKABLE bool freshFilmSource() const;
    Q_INVOKABLE bool startFilm(const QString &styleId, const QString &request, const QVariantMap &options);
    Q_INVOKABLE QVariantMap filmProgress() const;
    Q_INVOKABLE void setFilmSettings(const QString &quality, int parallel);
    Q_PROPERTY(QString filmQuality READ filmQuality NOTIFY settingsChanged)
    Q_PROPERTY(int filmParallel READ filmParallel NOTIFY settingsChanged)
    QString filmQuality() const { return prefs.value("filmQuality").toString("fine"); }
    int filmParallel() const { return qBound(1,prefs.value("filmParallel").toInt(2),4); }
    // Controlled default-OFF local text-only scope proposal. No editing or
    // real online provider route; public generation is UI correlation only.
    Q_PROPERTY(bool readOnlyIntentProposalUiEnabled READ readOnlyIntentProposalUiEnabled CONSTANT)
    bool readOnlyIntentProposalUiEnabled() const;
    Q_INVOKABLE QVariantMap prepareReadOnlyIntentProposalUi(const QString &text);
    Q_INVOKABLE bool readOnlyIntentProposalUiCurrent(const QString &text,qint64 generation) const;
    Q_INVOKABLE QVariantMap confirmReadOnlyIntentProposalUi(const QString &text,qint64 generation,const QVariantList &tokens);
    Q_INVOKABLE void discardReadOnlyIntentProposalUi(qint64 generation);
    Q_PROPERTY(bool normalDraftIntentEnabled READ normalDraftIntentEnabled CONSTANT)
    bool normalDraftIntentEnabled() const;
    Q_INVOKABLE QVariantMap takeNormalDraftIntentScopePrompt();
    Q_INVOKABLE QVariantMap normalDraftIntentReview(const QString&job) const;
    Q_INVOKABLE bool confirmNormalDraftIntentReview(const QString&job,const QString&token,const QString&candidateHash);
    // C++ qualification seam; definition stays outside the QML metaobject.
    QVariantMap prepareNormalRoleCreate(const QString &job,bool uiOffer=false);
    bool approveNormalRoleCreate(const QString &job,const QString &createToken);
    bool openNormalRoleRecognitionAfterClose(const QString &job);
    Q_INVOKABLE void discardNormalDraftIntentReview(const QString&job);
    // W62C experimental native modal bridge; separate ordinary review, Create,
    // true old closed, true new opened, and a separate explicit recognition.
    Q_PROPERTY(bool normalRoleUiEnabled READ normalRoleUiEnabled CONSTANT)
    bool normalRoleUiEnabled() const;
    // Presentation only: query synchronously from Editor's projectChanged.
    Q_INVOKABLE bool ownNormalRoleProjectPresentation() const;
    Q_INVOKABLE QVariantMap prepareNormalRoleCreateUi(const QString&job);
    Q_INVOKABLE bool normalRoleCreateUiCurrent(const QString&cycle)const;
    Q_INVOKABLE bool approveNormalRoleCreateUi(const QString&cycle);
    Q_INVOKABLE void retireNormalRoleCreateUi(const QString&cycle);
    Q_INVOKABLE QString normalRoleReviewPopupClosed(const QString&cycle);
    Q_INVOKABLE bool normalRoleRecognitionPopupOpened(const QString&cycle);
    Q_INVOKABLE QVariantMap normalRoleRecognitionUi(const QString&cycle)const;
    Q_INVOKABLE bool confirmNormalRoleRecognitionUi(const QString&cycle);
    Q_INVOKABLE bool retireNormalRoleRecognitionUi(const QString&cycle);
    Q_INVOKABLE void discardNormalRoleUi(const QString&cycle);
    // Source-only native qualification. No QML entry, send, job or provider
    // dispatch until ordinary_whole_v1 is independently qualified.
    QVariantMap prepareOrdinaryWholeDraft();
    QVariantMap qualifyOrdinaryWholeDraft(const QString &token,const QString &text);
    void discardOrdinaryWholeDraft();
    // Distinct explicit Create Draft consent; qualification tokens are
    // never accepted by the submission entry.
    QVariantMap prepareOrdinaryWholeSubmission();
    QVariantMap submitOrdinaryWholeDraft(const QString &token,const QString &text);
    // UI wrappers hold the one-shot token exclusively in native memory.
    bool ordinaryWholeSubmissionUiEnabled() const;
    Q_INVOKABLE QVariantMap prepareOrdinaryWholeSubmissionUi(const QString &text);
    Q_INVOKABLE bool ordinaryWholeSubmissionUiCurrent(const QString &text,qint64 generation) const;
    Q_INVOKABLE QVariantMap confirmOrdinaryWholeSubmissionUi(const QString &text,qint64 generation);
    Q_INVOKABLE void discardOrdinaryWholeSubmissionUi(qint64 generation);
    // Presentation-only result of the last synchronous generic Chat send.
    // It carries no source, provider or native write permission.
    Q_INVOKABLE bool takeOrdinaryWholeChatScopeClarification();



    Q_INVOKABLE void reidentifyAsset(const QString &assetId);
    Q_INVOKABLE void reidentifyAllSource(bool approve);
    bool sourceRecognitionUiEnabled() const;
    QVariantMap sourceRecognitionConsent() const;
    Q_INVOKABLE QVariantMap sourceRecognitionView() const;
    // Read-only local metadata. No preview, queue, provider grant or edit.
    Q_INVOKABLE QVariantMap selectedRecognitionEntry(const QString &project,const QString &action,
                                                    const QVariantList &ids,const QString &basis) const;
    Q_INVOKABLE QString prepareEntryConsent(const QString&project,const QVariantList&ids,const QString&basis);
    Q_INVOKABLE QVariantMap entryConsent(const QString&cycle)const;
    Q_INVOKABLE void confirmEntryConsent(const QString&cycle);
    Q_INVOKABLE void discardEntryConsent(const QString&cycle);
    Q_INVOKABLE void stopEntryRecognition(const QString&project,const QString&queueId,
                                           const QString&expectedJob,double uiActionUtcMs);
    Q_INVOKABLE void prepareSourceRecognition(const QString &action);
    Q_INVOKABLE void prepareSelectedSourceRecognition(const QVariantList &ids,const QString &basis);
    Q_INVOKABLE void discardSourceRecognitionPreview();
    Q_INVOKABLE void confirmSourceRecognition(const QString &token);
    Q_INVOKABLE void stopSourceRecognition();
    bool longSourceNativeUiEnabled() const;
    QVariantMap longSourceNativeConsent() const;
    Q_INVOKABLE QVariantMap longSourceNativeView() const;
    Q_INVOKABLE void prepareLongSourceRecognition(const QString &action);
    Q_INVOKABLE void discardLongSourceRecognitionPreview();
    Q_INVOKABLE void confirmLongSourceRecognition(const QString &token);
    Q_INVOKABLE void stopLongSourceRecognition();
    // Explicit local operator read, separate from recognition/AI editing.
    Q_INVOKABLE void queryLongSourceRange(const QString &assetId,qint64 startMs,qint64 endMs);
    Q_INVOKABLE QVariantMap longSourceRangeView() const;
    Q_INVOKABLE void cancelLongSourceRange();
    Q_INVOKABLE QString selectedPlanTextIssue(const QString&cycle,const QString&source,qint64 ordinal,const QString&text)const;
    // Synchronous native display only; never retain or put in chat, proposals or jobs.
    // Unknown scope is a valid observation, not an implicit whole-draft selection.
    QJsonObject inspectSelectedPlanParent(const QString &expectedProject,qint64 expectedRevision,
        const QStringList &expectedSelection,const QString &expectedPrimary) const;
    bool selectedPlanAvailable()const;
    Q_INVOKABLE QString beginSelectedPlan(const QString&project,const QString&goal);
    Q_INVOKABLE QVariantMap selectedPlanView(const QString&cycle)const;
    Q_INVOKABLE void prepareSelectedPlan(const QString&cycle,const QString&routeKey,const QVariantList&notes);
    Q_INVOKABLE void sendSelectedPlan(const QString&cycle,const QString&reviewKey);
    Q_INVOKABLE bool setSelectedPlanTrackReview(const QString&cycle,const QString&candidateKey,
        const QString&reviewGeneration,const QString&role,bool approved);
    Q_INVOKABLE bool applyReviewedSelectedPlan(const QString&cycle,const QString&candidateKey,const QString&audioId,
        const QString&reviewGeneration);
    // Legacy callers cannot apply without the currently reviewed generation.
    Q_INVOKABLE void applySelectedPlan(const QString&cycle,const QString&candidateKey,const QString&audioId);
    Q_INVOKABLE void cancelSelectedPlan(const QString&cycle);
    bool mixedCompositionUiEnabled() const;
    Q_INVOKABLE QVariantMap mixedCompositionView() const;
    Q_INVOKABLE bool submitMixedComposition(const QString &queueId,const QVariantList &pictureIds,const QString &audioId,const QString &track,double gain,const QString &srtId,const QString &goal,const QString &routeFingerprint);
    Q_INVOKABLE void resumeSourceUnderstanding(const QString &queueId,bool approve);
    Q_INVOKABLE void technicalEdit(const QString &type);
    Q_INVOKABLE void steer(const QString &messageId);
    Q_INVOKABLE void stopTask();
    Q_INVOKABLE void resumeQueue();
    Q_INVOKABLE void sendToBatch(const QString &batchId, const QString &text);
    Q_INVOKABLE void pauseBatch(const QString &batchId);
    Q_INVOKABLE void resumeBatch(const QString &batchId);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void undoRound();
#ifdef Q_OS_MACOS
    // The app binds its root once in main(). QML can only ask to show the
    // system panel. No path, approval, read capability or panel reply crosses it.
    void bindManualVideoSaveWindow(QQuickWindow *window);
    Q_INVOKABLE bool requestManualVideoSave();
    Q_PROPERTY(bool manualVideoSheetOpen READ manualVideoSheetOpen NOTIFY manualVideoUiChanged)
    Q_PROPERTY(QString manualVideoNote READ manualVideoNote NOTIFY manualVideoUiChanged)
    Q_PROPERTY(QObject *manualVideoStopAction READ manualVideoStopAction NOTIFY manualVideoUiChanged)
    bool manualVideoSheetOpen() const;
    QString manualVideoNote() const;
    QObject *manualVideoStopAction() const;
#endif
    Q_INVOKABLE void exportTo(const QUrl &url);
    Q_INVOKABLE QString suggestedExportFile() const;
    Q_INVOKABLE void exportSelection(const QVariantMap &range);
    Q_INVOKABLE void exportSavedSegments();
    Q_PROPERTY(QStringList loadingModelConnections READ loadingModelConnections NOTIFY modelCatalogChanged)
    Q_PROPERTY(QStringList testingConnections READ testingConnections NOTIFY modelCatalogChanged)
    QStringList loadingModelConnections() const;
    QStringList testingConnections() const;
    Q_INVOKABLE void previewModels(int token, QString id, QString endpoint, QString key);
    Q_INVOKABLE void refreshChatModels(const QString &id);
    Q_INVOKABLE bool chooseChatModel(const QString &id, const QString &model);
    Q_INVOKABLE void selectChatConnection(const QString &id, bool management);
    Q_INVOKABLE bool selectChatModel(const QString &id, const QString &model, bool management);
    Q_INVOKABLE bool saveChatModels(const QString &id, const QStringList &models);
    Q_INVOKABLE bool saveConnection(const QVariantMap &map);
    Q_INVOKABLE QString videoRoute(const QString &kind, const QString &endpoint, const QString &model) const;
    Q_INVOKABLE QString connectionEndpointError(const QString &address) const;
    Q_INVOKABLE void deleteConnection(const QString &id);
    Q_INVOKABLE void testConnection(const QString &id);
    Q_INVOKABLE void authorizeConnection(const QString &id);
    Q_INVOKABLE void saveStyle(const QVariantMap &map);
    Q_INVOKABLE void learnStyle(const QString &id, const QUrl &url, const QVariantList &dimensions);
    Q_INVOKABLE QString learnNewStyle(const QString &name, const QUrl &url, const QVariantList &dimensions);
    Q_INVOKABLE void learnStyleFiles(const QString &id, const QList<QUrl> &urls, const QVariantList &dimensions,
                                     const QString &connectionId = {}, const QString &model = {});
    Q_INVOKABLE QString learnNewStyleFiles(const QString &name, const QList<QUrl> &urls, const QVariantList &dimensions,
                                           const QString &connectionId = {}, const QString &model = {});
    Q_INVOKABLE void importVoiceReference(const QString &styleId, const QUrl &url);
    Q_INVOKABLE void separateVocals(const QString &clipId, const QString &keep = "both");
    Q_INVOKABLE void cancelStemSeparation(const QString &clipId);
    QVariantMap portraitReport() const { return portraitResult.toVariantMap(); }
    QVariantMap qualityReport() const { return qualityResult.toVariantMap(); }
    bool finishToolsRunning() const { return bool(finishCancel); }
    Q_INVOKABLE void analyzePortrait();
    Q_INVOKABLE void applyPortraitSuggestions(const QStringList &selected);
    Q_INVOKABLE void scanFinishedVideo(const QString &path, const QString &exportId);
    Q_INVOKABLE void scanFinishedRecord(const QString &path, const QString &exportId, const QString &expectedProjectId);
    Q_INVOKABLE bool finishedRecordMatches(const QString &path, const QString &exportId, const QString &expectedProjectId) const;
    Q_INVOKABLE bool finishedReviewCurrent(const QString &requestId, const QString &workspaceId) const;
    Q_INVOKABLE bool cancelFinishRequest(const QString &requestId, const QString &workspaceId);
    Q_INVOKABLE void releaseFinishRequest(const QString &requestId, const QString &workspaceId);
    Q_INVOKABLE void cancelFinishAnalysis();
    Q_INVOKABLE void generateTimelineCaptions();
    Q_INVOKABLE void generateCaptions(const QString &clipId);
    Q_INVOKABLE void cancelCaptions(const QString &clipId);
    Q_INVOKABLE void prepareSpeechReview(const QString &clipId);
    Q_INVOKABLE void clearSpeechReview();
    Q_INVOKABLE bool loadSpeechReviewPreview(QObject *engine);
    Q_INVOKABLE bool applySpeechReview(const QVariantList &selectedRows);
    Q_INVOKABLE void previewVoice(const QString &presetId, const QString &styleId, const QString &draftReferencePreset = {});
    Q_INVOKABLE void stopVoicePreview();
    Q_INVOKABLE bool addCaption(const QString &text, qint64 at);
    Q_INVOKABLE void readClip(const QString &clipId, const QString &choice, bool audition = false);
    Q_INVOKABLE void refreshVoiceModel();
    Q_INVOKABLE void installLocalVision();
    Q_INVOKABLE void installVoiceModel(const QString &styleId);
    Q_INVOKABLE void deleteStyle(const QString &id);
    Q_INVOKABLE void saveMemory(const QVariantMap &map);
    Q_INVOKABLE void deleteMemory(const QString &id);
    Q_INVOKABLE void retryJob(const QString &id);
    Q_INVOKABLE void cancelJob(const QString &id);
    Q_INVOKABLE void resolveProjectTitle(const QString &messageId, bool adopt);
    Q_INVOKABLE void showFile(const QString &path);
    Q_INVOKABLE void openLogDirectory();
    Q_INVOKABLE void clearError();
    Q_INVOKABLE void setDraft(const QString &text);
    Q_INVOKABLE QString draft() const;
    void resumeAfterOpen();
  signals:
    void proxyEncodingChanged();
    void importActivityChanged();
    void shotSearchChanged();
    void sourceRecognitionChanged();
    void ordinaryWholeSubmissionUiChanged();
    void sourceComposeRecognitionRequested();
    void normalDraftIntentReviewReady(const QString&job);
    void assetsArrived(QString projectId, QString assetId, int count);
    void libraryChanged();
    void libraryAudioChanged();
    void projectOrderingChanged();
    void timelineClipsChanged();
    void projectChanged();
    void projectViewPrepared(QString id, qint64 elapsedMs);
    void libraryViewPrepared(QString previousId, qint64 elapsedMs);
    void assetsChanged();
    void assetCatalogChanged();
    void assetCategoryChanged();
    void connectionSaved(QString id);
    void jobsChanged();
    void busyChanged();
    void exportsChanged();
    void selectedPlanChanged();
    void conversationChanged();
    void stickerPresetsChanged();
    void settingsChanged();
    void usageChanged();
    void usageReportReady(int requestId, QVariantMap report);
    void modelsPreviewed(int token, QStringList models);
    void modelCatalogChanged();
    void appearanceRequested(QString mode);
    void updateCheckRequested();
    void voicePreviewChanged();
    void clipSpeechChanged();
    void timelineEditCommitted(QString projectId, QString operation, QString sourceClipId,
                               bool assistant, QVariantList clips);
    void voiceModelChanged();
    void referenceTasksChanged();
    void referenceSaved(QString styleId, QString taskId, bool clonedVoice);
    void audioSplitCommitted(QString projectId, QString sourceClipId, QString resultClipId, QString label);
    void stemTasksChanged();
    void transcriptionTasksChanged();
    void speechReviewChanged();
    void finishToolsChanged();
    void beatDraftChanged();
    void stemsSeparated(QString projectId, QString clipId);
    void feedbackChanged();
    void feedbackPosted(QString message, bool error);
#ifdef Q_OS_MACOS
    void manualVideoUiChanged();
#endif
    void reduceMotionChanged();
    void panelChanged();
    void tailRequestReady(const QVariantMap &proposal);
    void tailPreviewReset();
    void selectionChanged();

  private:
    QVariantMap encodingState;
    QVariantList importRows;
    QVariantMap shotState;
    QHash<QString, QJsonObject> shotResults;
    QString shotQuery, shotProject, shotIndexKey;
    bool shotWholeSource = false;
    int shotRequest = 0;
    qint64 shotDocumentRevision = -1;
    std::shared_ptr<std::atomic_bool> shotCancel;
    QJsonObject checkedShot(const QString &resultId);
    void endShotIndex(const QString &key, const QString &reason, const QString &message, int scenes = 0, int frames = 0);
    void updateImport(const QString &key, const QVariantMap &changes);
    bool reducedMotion = false;
    QString directory;
    Store db;
    QSet<QString> sessionBatchJobs, sessionManualExports, sessionJobExports;
    QVariantList exportRows(bool sessionOnly) const;
    QTimer draftWriteTimer, jobProgressTimer;
    bool lastBusy = false;
    QHash<QString, QString> pendingDrafts;
    void flushDrafts();
    MediaEngine *media;
    QString mediaProjectId, openingProjectId;
    QElapsedTimer projectOpenTime;
    void activateProject(const QString &id, bool preparePreviewInBackground);
    AudioCatalog *audioCatalog = nullptr;
    VoicePlayer *audioPlayer = nullptr;
    QJsonArray audioRows;
    QVariantList audioCachedRows;
    QString audioStatus, audioPreviewId;
    QSet<QString> audioAdding;
    int audioSearchRevision = 0, audioPage = 0;
    quint64 audioPreviewRevision = 0;
    bool audioSearching = false, audioHasMore = false;
    void initializeAudioLibrary();
    void refreshAudioCache();
    QJsonObject findLibraryAudio(const QString &id) const;
    void executeLibraryAudio(const QJsonObject &job, const QJsonObject &command, const QString &step,
                             const std::function<void()> &done);
    QJsonObject current, prefs, projectOrdering;
    QJsonObject manualEditDocument; // stored read basis, before preview-only asset decoration
    QJsonArray savedAssetRows;
    QString binCategory = QStringLiteral("all");
    mutable std::optional<QVariantMap> projectView;
    mutable std::optional<QVariantList> clipView;
    mutable std::optional<QSet<QString>> clipIds;
    bool containsClip(const QString &id) const;
    mutable std::optional<QVariantList> assetView, cutView;
    mutable std::optional<QHash<QString, qsizetype>> assetIndex;
    mutable QHash<QString, QVariantMap> visibleAssetViews;
    int assetGeneration = 0, catalogGeneration = 0;
    void invalidateAssetViews();
    void publishProxyAssets(const QString &source);
    QStringList completeManualProjectOrder(QVariantList projectHeads) const;
    void saveProjectOrdering(const QString &mode, const QStringList &ids);
    void reorderProjects(const QJsonArray &ids);
    int usageRequestId = 0, usagePage = 0;
    bool readingUsage = false, usageChoicesRequested = false;
    QVariantMap usageFilters;
    void readUsageReport();
    QVariantList voices;
    QSet<QString> readingClips;
    QVariantMap modelState;
    QVariantMap referenceStates;
    QVariantMap stemStates;
    QVariantMap transcriptionStates;
    QJsonObject portraitResult, qualityResult;
    std::shared_ptr<std::atomic_bool> finishCancel;
    QString finishRequestId, finishWorkspaceId, finishReviewWorkspace, finishReviewStamp;
    QJsonObject resolveFinishedRecord(const QString &file, const QString &exportId, const QString *expectedProjectId) const;
    void scanFinishedVideoInternal(const QString &file, const QString &exportId, const QString *expectedProjectId);
    void runFinishAnalysis(bool portrait, const QString &projectId,
                           std::function<QJsonObject(const std::function<bool()> &)> operation);
    QJsonObject beatDraftState, beatDraftInput;
    QSet<QString> pendingProposalApplies;
    QHash<QString,std::shared_ptr<ProposalSourceProof::Monitor>> pendingProposalProofs;
    // Geometry authority exists only in one actual worker completion stack.
    void invalidateBinGeometryProofs(bool reschedule);
    // Process-local single-use authority for the optional directional fresh
    // proof. Only a real accepted native step can create this; the SQLite
    // marker is a fail-closed recovery guard, never a replacement permit.
    struct DirectionalFreshRun {
        QJsonObject binding;
        QString nonce;
        QString selectedVoiceGainLease;
        quint64 epoch=0;
        std::shared_ptr<ProposalSourceProof::Monitor> monitor;
        // The finite pilot returns its actual hashed native file object;
        // directional v1 retains its pre-existing separate hold semantics.
        std::shared_ptr<ProposalSourceProof::LiveFile> held;
        bool finite=false,ready=false,executing=false,consumed=false;
    };
    QHash<QString,std::shared_ptr<DirectionalFreshRun>> directionalFreshRuns;
    void cancelDirectionalFreshProof(const QString &id);
    void invalidateDirectionalFreshProofs(bool reschedule);
    void invalidateDelegatedCreativeProofs(bool reschedule);
    bool delegatedCreativeAuthorityCurrent(const std::shared_ptr<ProposalSourceProof::Monitor>&) const;
    void observeDelegatedCreativeAuthority();
    void observeNativeCreativeAuthorityMutation();
    QJsonObject ordinaryWholeDraftScope() const;
    QJsonObject ordinaryWholeCompletedBindings(const QJsonObject&scope);
    QVariantMap submitOrdinaryWholePrepared(const QString&token,const QString&text,bool uiAction);
    void observeOrdinaryWholeDraftScope();
    QJsonObject ordinaryWholeDraftPrepared; // process-local; includes connection only in RAM
    QElapsedTimer ordinaryWholeDraftAge;
    qint64 ordinaryWholeUiGeneration=0; // public view correlation, never an authorization token
    bool ordinaryWholeChatScopeClarified=false;
    struct ReadOnlyIntentRun;
    QHash<QString,std::shared_ptr<ReadOnlyIntentRun>> readonlyIntentRuns;
    QJsonObject readonlyIntentUiPrepared;
    QElapsedTimer readonlyIntentUiAge;
    qint64 readonlyIntentUiGeneration=0;
    bool readOnlyIntentCurrent(const QString&id,const std::shared_ptr<ReadOnlyIntentRun>&r) const;
    void beginReadOnlyIntentProposal(QJsonObject job);
    void dropReadOnlyIntentProposal(const QString&id);
    void revokeReadOnlyIntentProposals();
    QVariantMap prepareReadOnlyIntentProposalUiFor(const QString&text,bool normal);
    QVariantMap normalDraftIntentScopeDisclosure;
    bool handleNormalDraftIntentScopePrompt(const QString&text);
    bool normalDraftIntentCurrent(const QString&id,const std::shared_ptr<ReadOnlyIntentRun>&r,bool review) const;
    void beginNormalDraftIntentProposal(QJsonObject job);
    void revokeNormalDraftIntentOnDraftChange(const QString&text);

    bool directionalFreshCurrent(const QString &id,const std::shared_ptr<DirectionalFreshRun>&run,
                                 const QJsonObject &job,const QJsonObject&doc,const QJsonObject&cmd) const;
    bool prepareDirectionalFreshStep(const QJsonObject&job,const QJsonObject&doc,const QJsonObject&cmd);
    qint64 beatDraftEpoch = 0;
    void beatDraftIssue(const QString &reason, const QString &message);
    QString activeTranscriptionClip;
    QPointer<AssistantProcess> transcriptionProcess;
    QPointer<QFutureWatcherBase> transcriptionPostprocess;
    struct CaptionRun;
    void startCaptions(const QString &key, bool wholeTimeline, bool review = false);
    void recognizeNextCaptionClip(const std::shared_ptr<CaptionRun> &run);
    bool speechReviewRunning(const QString &clipId) const;
    QJsonObject checkedSpeechReview() const;
    QJsonObject speechReviewData, speechReviewSource;
    QString speechReviewProject, speechReviewSignature;
    void updateTranscription(const QString &clipId, const QString &state, const QString &message, int count = 0);
    void finishTranscription(const QString &clipId, const QString &state, const QString &message, int count = 0);
    void launchTranscriptionProcess(const QString &projectId, const QString &clipId, const QString &program,
                                    const QStringList &arguments,
                                    std::function<void(const QString &, const QByteArray &)> completed);
    QString auditionId, auditionStatus, auditionWorker;
    VoicePlayer *auditionPlayer = nullptr;
    std::shared_ptr<QTemporaryDir> auditionDir;
    quint64 auditionRevision = 0;
    QString selection;
    QStringList clipSelection;
    QString selectedVoiceGainSelectionLease;
    void revokeSelectedVoiceGainLease();
    QStringList selectedVoiceGainEditorRoute();
    QList<std::function<void()>> selectedVoiceGainContinuations;
    QString statusText = QStringLiteral("已保存"), errorText, activePanel = QStringLiteral("素材");
    bool persisted = true;
    QHash<QString, QPointer<AssistantProcess>> workers;
    QHash<QString, std::function<void()>> videoTasks;
    void launchVideoTask(const QString &key, QJsonObject request, std::function<bool()> authorized,
                         std::function<void(QJsonObject,QString)> done, std::function<void(const QString &)> onStage);
    QHash<QString, QPointer<QProcess>> cliWorkers;
    QSet<QString> activeJobs, imports;
    QHash<QString, QString> dispatching;
    QHash<QString, quint64> epochs;
    // Process-local continuity from an explicit send, never source consent.
    struct FlashOriginRun {
        quint64 session = 0, epoch = 0, sendGeneration = 0;
        QString project, owner, sendOwnerHash, job;
        QJsonObject basis, observations, planner;
        QJsonObject committed; // Readback only, assigned after the native COMMIT.
        bool consumed = false;
    };
    std::shared_ptr<FlashOriginRun> flashOriginRun;
    quint64 flashOriginSendGeneration=0;
    static bool flashOriginRequired(const QJsonObject &job);
    bool flashOriginOwnerCurrent(const QString &project,const QJsonObject &owner) const;
    bool flashOriginJobOwnerCurrent(const QJsonObject &job) const;
    bool stopUnstartedFlashOwner(const QString &project,QString owner,bool continueQueue=false);
    QJsonObject flashOriginBasis(const QJsonObject &job,const QJsonObject &doc) const;
    QJsonObject flashOriginObservations(const QJsonObject &job,const QJsonObject &accepted) const;
    QJsonObject flashOriginReceiptForJob(const QJsonObject &job,int index,bool completed) const;
    bool flashOriginCommitCurrent(const QJsonObject &job) const;
    QJsonObject flashOriginStepReceipt(const QJsonObject &job,int index) const;
    // Private read-only reconstruction, not an admission or a send permit.
    QJsonObject flashOriginParent(const QString &project) const;
    inline static const QString flashOriginSpace = QStringLiteral("ordinarySingleVisionOrigin/v1");
    QHash<QString, QPointer<MediaEngine>> renderers;
    QHash<QString, std::shared_ptr<std::atomic_bool>> motionRenders;
    QHash<QString, QJsonObject> filmRetryAudio;
    QHash<QString, std::shared_ptr<std::atomic_bool>> sourceAudioCancels;
    QHash<QString,std::shared_ptr<MixedCompositionHost::Run>> mixedCompositionRuns;
    // Display correlation only; no durable or replayable send capability.
    mutable QByteArray mixedPreviewBinding;
    mutable QString mixedPreviewNonce;
    QHash<QString,std::shared_ptr<RoleCompositionHost::Run>> roleCompositionRuns;
    QHash<QString,std::shared_ptr<ProposalSourceProof::Monitor>> currentTimelineEvidenceMonitors;
    QHash<QString, QJsonObject> pendingConnections;
    struct ProxyTask {
        QString source, state, error;
        int hasAudio = -1;
        qint64 size = -1, modified = -1;
    };
    QHash<QString, ProxyTask> previewProxies;
    QQueue<QString> proxyQueue;
    QHash<QString, QList<int>> proxyAssetRows;
    QHash<QString, QString> proxyAssetTargets;
    QSet<QString> timelineProxyAssets, timelineProxyTargets, previewedProxySources;
    QString preferredProxy, activeProxy, activeProxyProject, proxyProject;
    QThreadPool proxyPool;
    const std::shared_ptr<std::atomic_bool> appShutdown = std::make_shared<std::atomic_bool>(false);
    std::shared_ptr<std::atomic_bool> stopProxy = std::make_shared<std::atomic_bool>(false);
    bool proxyActive = false, proxyTimelinePending = false;
    bool cachedProxy(const QString &source, const QString &target, int hasAudio, bool &adopted);
    void saveProxyRecord(const QString &target);
    void scheduleProxy(const QString &source, const QString &target, bool persist = true);
    void pumpProxies();
    void prepareProxies(QJsonObject &document, const QString &onlySource = {});
    void notifyProxyChange(const QString &source, bool ready);
    void restoreProxyQueue();
    void prioritizeProxy(const QString &assetId, bool retry);
    bool pumping = false, shuttingDown = false;
    QString scope() const;
    void safe(const std::function<void()> &fn, const std::source_location &where = std::source_location::current());
    void feedback(const QString &text);
    void failure(const QString &text, const std::source_location &where = std::source_location::current());
    void persistPrefs();
    QString createDocument(const QString &name, bool manualName = false);
    QString uniqueGeneratedTitle(const QString &title, const QString &projectId) const;
    void suggestProjectTitle(QJsonObject &job, bool allowAutomaticName);
    QString editIntent(const QJsonObject &job) const;
    void configureEditReview(QJsonObject &job, const QJsonArray &commands, int completed);
    bool prepareRequestedEditReview(QJsonObject &job);
    void reviewEdit(QJsonObject job);
    void reviewSelectedStyle(QJsonObject job);
    void expertReview(QJsonObject job);
    bool confirmedReviewCurrent(const QJsonObject &job, const QJsonObject &document) const;
    void executeFinishing(const QJsonObject &job, const QJsonObject &command, const QString &step,
                          const std::function<void()> &done);
    void executeAudioTiming(const QJsonObject &job, const QJsonObject &command, const QString &step,
                            const std::function<void()> &done);
    struct ProjectPresentation {
        const QJsonObject *saved=nullptr;
        const RoleCompositionHost::Run *run=nullptr;
        QString job;
        quint64 epoch=0,generation=0;
        bool retired=false;
    };
    ProjectPresentation *projectPresentation=nullptr;
    bool normalRoleProjectPresentationCurrent(const ProjectPresentation &presentation) const;
    void publishProjectChanged(ProjectPresentation *own=nullptr);
    void refreshProject(const QString &id, bool mediaChanged = true, const QJsonObject &saved = {},
                        const std::function<bool()> &ownRoleCatalogPermit = {}, ProjectPresentation *own=nullptr);
    void attach(QJsonObject value);
    QJsonObject connectionConfig(QString id) const;
    QJsonObject learningConnection(const QString &connectionId = {}, const QString &model = {}, bool needsVision = true) const;
    QString chatModel(const QString &id, bool management, const QString &projectId = {}) const;
    QString editorConnectionFor(const QString &projectId, const QString &fallback) const;
    bool configureChatModel(const QString &id, const QString &model, bool management, const QString &projectId);
    QJsonObject speechConnection(const QJsonObject &style) const;
    QJsonObject styleConfig(QString id) const;
    QJsonObject learnProjectStyle(const QString &projectId, const QString &requestedName, bool save = true);
    QString mentionedStyleId(const QString &prompt) const;
    QVariantMap voiceOption(const QString &id) const;
    void initializeVoices();
    void initializeBuiltInStyles();
    void initializeLearnedVoices();
    void registerLearnedVoice(QJsonObject &style);
    void applyLearnedVoice(QJsonObject &style) const;
    void reportTimelineEdit(const QString &projectId, const QString &operation, const QString &clipId,
                            bool assistant, const QJsonArray &patch);
    void analyzeOriginalVoice(QJsonObject job, const QJsonObject &document, const QString &intent);
    void extractOriginalVoice(const QJsonObject &job, const QJsonObject &reference,
                              std::function<void(QJsonObject)> ready);
    static void useOriginalVoice(QJsonObject &style, const QJsonObject &reference);
    void synthesizeClip(const QString &pid, const QString &clipId, QString choice, bool audition,
                        const QString &round = {}, const QString &step = {}, std::function<void()> done = {},
                        qint64 pictureSlot = 0, QJsonObject originalVoice = {});
    void startVoicePreview(const QString &key, const QString &line, const QJsonObject &style,
                          const QJsonObject &service);
    void learnReference(const QString &id, const QList<QUrl> &urls, const QVariantList &dimensions, bool useForCloning,
                        const QString &connectionId = {}, const QString &model = {});
    void runStemSeparation(const QString &pid, const QString &clipId, const QString &actor,
                           const QString &round, const QString &step, std::function<void(QString)> done,
                           const QString &keep = "both");
    void remember(QString text, QString scope, QString source = QString(), QString id = QString());
    void logUsage(const QJsonObject &result, const QJsonObject &job, const QString &operation);
    void saveSource(const QString &path);
    void saveSources(const QStringList &paths);
    void recordMessage(const QString &scope, QJsonObject message);
    void setMessageStatus(const QString &scope, const QString &id, const QString &status);
    void say(const QString &scope, const QString &text, const QJsonObject &job = {});
    QJsonObject assistantExecution(const QJsonObject &job) const;
    void guardManual() const;
    bool isLocked(const QString &projectId) const;
    struct TailPreview {
        QString token, clipId, stamp, request;
        QStringList selection;
        quint64 session = 0;
        QJsonObject before, expected, args;
        QJsonArray tip;
    };
    TailPreview pendingTail;
    bool handleTailRequest(const QString &input);
    QVariantMap prepareTailTrim(int shortenMs, const QString &target, const QString &request);
    void resetTailPreview();
    void verifyTail(const TailPreview &preview, const QJsonObject &live);
    bool edit(const QString &id, const QString &type, QJsonObject args, const QString &actor = "用户",
              const QString &round = {}, const QString &step = {}, const QJsonObject &typedReceipt = {},
              const QJsonObject &scopedAuthorization = {}, const TailPreview *tail = nullptr);
    void assetCommand(const QString &projectId, const QString &type, const QJsonObject &args,
                      const QJsonObject &job = {}, const QString &step = {}, std::function<void()> done = {});
    void recycleCommand(const QJsonObject &job, const QJsonObject &cmd, const QString &step);
    void reverseEdit(bool redo, bool round);
    enum class ImportDestination { Default, Bin, Timeline };
    void importUrlsTo(const QVariantList &urls, ImportDestination destination, qint64 at = 0, const QJsonObject &placement = {});
    void handleUrls(const QString &id, QStringList paths, ImportDestination destination, qint64 at, const QJsonObject &placement);
    void dispatchNext(const QString &scope);
    void dispatchMessage(const QString &scope, QJsonObject message);
    void createHomeJob(QJsonObject message, const QStringList &files);
    void planHomeJob(QJsonObject job);
    void planProjectOrganization(QJsonObject job);
    void organizeProjects(QJsonObject job, const QJsonObject &command, const QString &step);
    void continueHomeAnalysis(QJsonObject job);
    void planVideoTitle(QJsonObject job, const QJsonArray &analysis);
    bool executeHomeCommand(const QJsonObject &job, const QJsonObject &command, const QString &step,
                            std::function<void()> done);
    QJsonObject connectionFromMessage(const QString &input) const;
    void connectFromHome(QJsonObject job);
    void learnAttachedReferences(const QString &scope, QJsonObject message, const QStringList &files,
                                 bool batch);
    void createJobs(const QString &scope, QJsonObject message, const QStringList &sourceFiles, bool batch,
                    const QString &dispatchStep = {});
    void retireSelectedVoiceGainAndContinue(const QString &id);
    void queueSelectedVoiceGainContinuation(std::function<void()> next);
    void pump();
    void advance(const QString &id);
    void beginTimelineRebuild(QJsonObject &job);
    void publishTimelineRebuild(QJsonObject &job);
    QJsonObject creativeBasis(const QJsonObject&job) const;
    bool creativeStillCurrent(const QJsonObject&job) const;
    void stopCreativeDraft(QJsonObject job,const QString&reason);
    void prepareCreativeDraft(QJsonObject job);
    void stageCreativePublication(QJsonObject job);
    void hashCreativePublication(QJsonObject job);
    void finishCreativePublished(QJsonObject job);
    bool offerCreativeBoundedPreview(QJsonObject job,const QJsonObject&basis,const QJsonArray&commands);
    void queueAdvance(const QString &id, int ms = 0);
    void updateJob(QJsonObject job,const QJsonArray&deferredGuidance={});
    void failJob(const QString &id, const QString &reason, const std::source_location &where = std::source_location::current());
    void executeMotion(const QJsonObject &job, const QJsonObject &command, const QString &step,
                       const std::function<void()> &done);
    bool verifyRequestedOutcome(QJsonObject &job);
    void finishJob(QJsonObject job);
    void finishVerifiedSelectedPlan(const QJsonObject &job);
    void completeDialogue(QJsonObject job,const QString&text,bool needsInput,const QJsonArray &requeueGuidance={},bool detachGuidanceLifecycle=false);
    bool finishUnwrittenGuidance(QJsonObject job);

    enum class SelectedPlanExit { Normal, CountedRefusal };
    void stopJob(const QString &id, bool pauseScope, bool cancel = false,
                 SelectedPlanExit planExit = SelectedPlanExit::Normal);
    void setGuideStatus(const QJsonObject &job, const QString &status);
    void runLocalVision(const QString &key, const QString &action, std::function<void(QString)> done);
    struct SelectedRecognitionPhase;
    void launchWorker(const QString &key, QJsonObject request,
                      std::function<void(QJsonObject, QString)> onDone,
                      std::function<void(const QString &)> onStage = {},
                      std::function<bool()> nativeRolePhase = {},
                      std::shared_ptr<MixedCompositionHost::Run> mixedOwner = {},
                      std::shared_ptr<SelectedRecognitionPhase> selectedPhase = {},
                      std::shared_ptr<SelectedPlanHost::Run> selectedPlan = {});
    int normalRoleWorkerReservation(const QString&key)const;
    void planJob(QJsonObject job);
    bool filmFollowup(const QString &text);
    bool runningFilm(const QString &pid) const;
    void filmStep(QJsonObject job);
    void directEffects(QJsonObject job);
    void checkEffects(QJsonObject job, const QString &path, const QStringList &issues);
    void acceptFilmBoard(QJsonObject job, const QJsonObject &board, const QString &error);
    void reviewFilm(QJsonObject job);
    void fitFilmVoice(QJsonObject job, qint64 measuredMs);
    void completeFilm(QJsonObject job, const QStringList &issues);
    bool manageCommand(const QJsonObject &job, const QJsonObject &cmd, const QString &step);
    void executeCommand(QJsonObject job, QJsonObject cmd);
    QString verifyEditStep(QJsonObject &job, const QJsonObject &command, const QString &step);
    bool repairEditStep(QJsonObject job, const QString &reason);
    void acceptCompletionCheck(QJsonObject job, const QJsonObject &reply);
    void exportJob(QJsonObject job);
    void restoreManualExport();
    void prepareExportJob(QJsonObject job);
    QJsonArray exportParts(const QJsonObject &document, const QJsonArray &requests, const QJsonObject &options) const;
    void saveExportTasks(const QJsonObject &document, const QJsonArray &parts, const QJsonObject &origin);
    QString exportFolder(const QJsonObject &document, const QString &specified = {}, const QString &sourcePath = {}) const;
    QString relocateExport(const QString &id, const QJsonObject &options, const QString &step);
#ifdef Q_OS_MACOS
    struct ManualVideoUi;
    QPointer<QQuickWindow> manualVideoHost;
    bool manualVideoHostBound = false;
    std::shared_ptr<ManualVideoUi> manualVideoUi;
    bool eventFilter(QObject *object, QEvent *event) override;
    void finishManualVideoSheet(const std::shared_ptr<ManualVideoUi> &ui, bool saved);
    void showManualVideoNote(const std::shared_ptr<ManualVideoUi> &ui, const QString &text);
    void retireManualVideoUi(const QString &presentingDialog = {}) noexcept;
    bool manualVideoNoteForExport(const QString &id) const;
    struct ManualSavedOutputWorkspaceEpoch {
        const QString nonce;
    };
    struct ManualSavedOutputDialogScope {
        std::weak_ptr<const ManualSavedOutputWorkspaceEpoch> workspace;
        QString nonce, projectId;
        qint64 revision = -1;
        ManualSavedOutputMac::Window age;
    };
    std::shared_ptr<const ManualSavedOutputWorkspaceEpoch> manualSavedOutputWorkspace;
    std::optional<ManualSavedOutputDialogScope> manualSavedOutputDialog;
    QMetaObject::Connection manualSavedOutputQuit;
    bool manualSavedOutputClosing = false;
    // The unaccepted dialog has no path, consumer or media-read permission.
    // Only acceptManualSavedOutputDialog may assemble this after a genuine
    // native Save acknowledgement and its independent, one-shot opt-in.
    struct ApprovedManualOutputSnapshot {
        friend class Studio;
      private:
        const std::shared_ptr<const ManualSavedOutputWorkspaceEpoch> workspace;
        const QString dialogNonce, projectId, absoluteDestination;
        const qint64 revision;
        const ManualSavedOutputMac::Window window = ManualSavedOutputMac::Window::start();
        QString acceptedRunNonce; // returned only for this operation's private Stop
        ManualSavedOutputMac::Consumer consumer;
        ManualSavedOutputMac::Completion completion;
        ApprovedManualOutputSnapshot(std::shared_ptr<const ManualSavedOutputWorkspaceEpoch> epoch,
                                     QString dialog, QString project, QString path, qint64 rev,
                                     ManualSavedOutputMac::Consumer consume, ManualSavedOutputMac::Completion done)
            : workspace(std::move(epoch)), dialogNonce(std::move(dialog)), projectId(std::move(project)),
              absoluteDestination(std::move(path)), revision(rev), consumer(std::move(consume)), completion(std::move(done)) {}
        ApprovedManualOutputSnapshot(const ApprovedManualOutputSnapshot &) = delete;
      public:
        ~ApprovedManualOutputSnapshot() = default;
    };
    struct ManualSavedOutputRun {
        QPointer<MediaEngine> engine;
        std::shared_ptr<const ManualSavedOutputWorkspaceEpoch> workspace;
        std::shared_ptr<ManualSavedOutputMac::Capture> capture;
        ManualSavedOutputMac::Consumer consumer;
        ManualSavedOutputMac::Completion completion;
        std::optional<ManualSavedOutputMac::Result> terminal;
        QJsonObject saved;
        QString receipt;
        // QObject-thread only. Retired owners continue occupying this slot
        // until native settling and both optional workers are reaped.
        bool admitting = true, retired = false, exportSettled = false, deliveryQueued = false;
        bool preparing = false, preparedReturn = false, reading = false, readReturn = false;
    };
    struct ManualSavedOutputMutationGuard {
        QPointer<Studio> studio;
        const bool previous;
        ManualSavedOutputMutationGuard(Studio *, bool active) noexcept;
        ~ManualSavedOutputMutationGuard();
        ManualSavedOutputMutationGuard(const ManualSavedOutputMutationGuard &) = delete;
    };
    bool manualSavedOutputMutating = false;
    std::shared_ptr<ManualSavedOutputRun> manualSavedOutputOwner;
#endif
    struct ManualExportRun {
        const QPointer<MediaEngine> engine;
        const QJsonObject marker, record;
        const QByteArray markerBody;
        const QString absolutePath;
        const bool recovered;
        bool settling = false;
#ifdef Q_OS_MACOS
        std::shared_ptr<ManualSavedOutputRun> savedOutput;
#endif
    };
#ifdef Q_OS_MACOS
    // Native controller only. No QML, URL handler, background or restoration
    // entry. No admitted run nonce means no callback. Invalidation of the
    // workspace also silences the old completion; saving settles separately.
    struct ManualSavedOutputDialogAcceptance {
        enum class Status { Rejected, NotAdmitted, OptInExpired, Admitted };
        Status status = Status::Rejected;
        QString runNonce; // Only Admitted carries a nonce for this run's private Stop.
    };
    QString beginManualSavedOutputDialogScope();
    void abandonManualSavedOutputDialogScope(const QString &scopeNonce) noexcept;
    // OptInExpired routes this valid Save through ordinary export. Its status
    // is synchronous, for this dialog only, and says nothing about save success.
    [[nodiscard]] ManualSavedOutputDialogAcceptance acceptManualSavedOutputDialog(
        const QString &scopeNonce, const QUrl &nativeUrl, bool approvedThisSave,
        ManualSavedOutputMac::Consumer consume, ManualSavedOutputMac::Completion complete);
    QString exportToWithApprovedOutputSnapshot(const QUrl &url, std::unique_ptr<ApprovedManualOutputSnapshot> approval);
    void exportToInternal(const QUrl &url, ApprovedManualOutputSnapshot *approval);
    void prepareManualSavedOutput(const std::shared_ptr<ManualExportRun> &run, const QJsonObject &document,
                                  ApprovedManualOutputSnapshot &approval) noexcept;
    // Distinct from saving Stop. The private UI/controller must use the
    // exact approved run nonce; a late Stop cannot cancel its replacement.
    void stopManualSavedOutputVerification(const QString &runNonce) noexcept;
    void invalidateManualSavedOutputScope(const QString &presentingDialog = {}) noexcept;
    void revokeManualSavedOutput() noexcept;
    void retireManualSavedOutput(const std::shared_ptr<ManualSavedOutputRun> &owner,
                                 ManualSavedOutputMac::Result result) noexcept;
    void finishManualSavedOutputExport(const std::shared_ptr<ManualSavedOutputRun> &owner) noexcept;
    void queueManualSavedOutputDelivery(const std::shared_ptr<ManualSavedOutputRun> &owner) noexcept;
    bool manualSnapshotMatchesEditor(const QJsonObject &document) const;
    bool manualSavedOutputCurrent(const std::shared_ptr<ManualSavedOutputRun> &owner) const;
    void finishManualSavedOutput(const std::shared_ptr<ManualExportRun> &run, const QJsonObject &saved,
                                 const QString &error) noexcept;
    static void deliverManualSavedOutput(ManualSavedOutputMac::Completion completion,
                                         ManualSavedOutputMac::Result result) noexcept;
#endif
    // Pointer identity is per invocation, including recovery of an existing id.
    std::shared_ptr<ManualExportRun> manualExportRun;
    void beginManualExport(const std::shared_ptr<ManualExportRun> &run);
    bool manualExportCurrent(const std::shared_ptr<ManualExportRun> &run) const;
    void finishManualExport(const std::shared_ptr<ManualExportRun> &run, const QString &path, const QString &error);
    void applyGuides(QJsonObject job);
    QString helperPath() const;
    void acceptCommands(QJsonObject job, const QJsonObject &reply, bool guiding);
    bool prepareTypedPlan(QJsonObject job);
    void acceptTypedPlan(QJsonObject job,const QJsonObject &reply,bool guiding);
    void advanceTypedPlan(QJsonObject job);
    QJsonObject typedBasis(const QJsonObject &job) const;
    QJsonObject typedAcceptedRequest(const QJsonObject &job, const QJsonObject &basis,
                                     const QJsonObject &intent, const QJsonObject &action);
    // A bounded process-local cache only; durable authority remains in the
    // original typed basis and SQLite receipts, not this optional pointer.
    QHash<QString,std::shared_ptr<TypedIntentSession::Compiled>> typedPlanSessions;
    QJsonObject typedJournal(const QJsonObject &job) const;
    QJsonObject typedPlannerContract(const QJsonObject &job) const;
    bool offerTypedProposalPreview(QJsonObject job,const QJsonObject &basis,const QJsonObject &candidate,const QJsonArray &evidence);
    void cancelPendingProposalProof(const QString &key);
    void cancelAllPendingProposalProofs();
    void rejectPendingProposal(const QString &id,const QString &reason);
    void finishPendingProposalApply(const QString &id,const QString &nonce,const QJsonObject &hashed);

    bool keepReviewedDraft(QJsonObject job, const QString &reason);
    void beginAnalysis(QJsonObject job, const QJsonObject &identified = {});
    QJsonObject manualUnderstandingBasis(const QJsonObject &asset,const QString &projectId,const QString &owner,
                                        const QString &connectionId,const QString &selectedModel) const;
    void beginManualSourceUnderstanding(QJsonObject job);
    void beginLocalSourceUnderstanding(QJsonObject job);
    void beginSourceUnderstandingQueue(QJsonObject job);
    struct LongNativeWork;
    void beginLongSourceNativeQueue(QJsonObject job);
    void runLongSourceNativeChunk(const std::shared_ptr<LongNativeWork>&work);
    void beginSourceUnderstandingPlan(QJsonObject job);
    // One native transaction entry shared by explicit current UI selection
    // and a complete independently parsed owner turn. Throws on stale proof.
    void startMixedComposition(const QString &queueId,const QVariantList &pictureIds,const QString &audioId,
        const QString &track,double gain,const QString &srtId,const QString &goal,const QString &routeFingerprint,
        const QString &ownerId={},const QString &ownerText={},const QJsonObject &directProof={});
    bool handleDirectMixedComposition(const QString &ownerId,const QString &ownerText,bool uncontested);
    void beginMixedComposition(QJsonObject job);
    bool roleCompositionV2Enabled() const;
    bool roleCompositionV2Attempt(const QString&text) const;
    bool handleRoleCompositionV2(const QString&ownerId,const QString&text,bool uncontested);
    void dropRoleCompositionV2(const QString&id);
    bool roleCompositionV2Live(const QString&id,bool before) const;
    bool roleCompositionV2Committed(const QJsonObject&job) const;
    void beginRoleCompositionV2(QJsonObject job);
    bool roleCompositionSemanticLive(const QString&id,bool selection) const;
    void beginRoleCompositionSemantic(QJsonObject job);
    void beginLegacyCompound(QJsonObject job);
    void dropMixedComposition(const QString &id);
    quint64 selectedHistorySession=0;
    bool changingHistorySession=false;
    std::optional<SelectedPlanHistory::ReplayClock> selectedHistoryClock;
    std::shared_ptr<SelectedPlanHost::Run> selectedPlanRun;
    bool selectedPlanCurrent(const std::shared_ptr<SelectedPlanHost::Run>&r,bool allowSave=false,
                             QJsonArray*localDisplayPoints=nullptr)const;
    bool selectedPlanCustody(const std::shared_ptr<SelectedPlanHost::Run>&r,bool allowSave=false,
                             QJsonArray*localDisplayPoints=nullptr)const;
    void prepareSelectedSources(const std::shared_ptr<SelectedPlanHost::Run>&r,const QString&routeKey);
    void presentSelectedCandidate(const std::shared_ptr<SelectedPlanHost::Run>&r,const QByteArray&raw);
    bool selectedPlanCommitted(const QJsonObject&job)const;
    bool selectedPlanReserved(const QString&key)const;
    QJsonObject selectedPlanWorkerPin(const QString&key,const std::shared_ptr<SelectedPlanHost::Run>&r)const;
    bool selectedPlanWorkerCurrent(const QString&key,const QJsonObject&request,
        const std::shared_ptr<SelectedPlanHost::Run>&r,bool handoff);
    void endSelectedPlan(const std::shared_ptr<SelectedPlanHost::Run>&r,const QString&why,bool stop=true,
                         SelectedPlanExit planExit=SelectedPlanExit::Normal);
    void retireSelectedPlanJob(const QString&id);
    void selectedPlanDraftChanging(const QString&text);
    void observeSelectedPlan(bool force=false);
    bool selectedPlanActive()const;
    QByteArray mixedCompositionBinding() const;
    void failMixedComposition(const QString &id,const std::shared_ptr<MixedCompositionHost::Run>&run,const QString &why);
    void observeMixedCompositionAuthority(bool leaving=false);
    bool mixedCompositionLive(const QString &id,bool before,bool allowQueued=false) const;
    bool mixedCompositionWorkerCurrent(const QString &id,const QJsonObject &request,
        const std::shared_ptr<MixedCompositionHost::Run> &run,bool handoff);
    bool mixedCompositionCommitted(const QJsonObject &job) const;
    void beginCurrentTimelineEvidence(QJsonObject job);
    void beginStandardConsultation(QJsonObject job);
    void beginRecognizedMaterialRead(QJsonObject job);
    void advanceSourceUnderstandingExecution(QJsonObject job);
    bool sourceUnderstandingPlanLive(const QJsonObject &job,const QJsonObject &document,bool post) const;
    bool sourceUnderstandingPlanPostVerified(const QJsonObject &job,const QJsonObject &document) const;
    void pauseSourceUnderstandingQueue(const QJsonObject &job,bool cancel);
    void requestSourceUnderstandingQueue(const QString &queueId,bool approve,const QJsonObject &uiProof={},bool ordinary=false);
    QJsonObject sourceRecognitionRequestSnapshot(const QString &queueId,const QString &selectionHash={},bool ordinary=false) const;
    // A suspended planner is never a generic active owner. All continuing
    // authority lives only in this process-local one-use lease.
    // One active original normal owner. A pending pair and a published role
    // proof never derive from persisted rows. No generic recovery or retry.
    enum class NormalRoleUiPhase { None, Review, Creating, AwaitReviewClosed, AwaitRecognitionOpened, Recognition, Confirming };
    struct NormalRoleUiCycle {
        NormalRoleUiPhase phase=NormalRoleUiPhase::None;
        QString job,project,review,recognition,nativeCreate;
        QJsonObject recognitionSnapshot,descriptors,sourceKinds;
        QVariantList displaySources;
    };
    NormalRoleUiCycle normalRoleUi;
    bool normalRoleUiOwnsPending()const;
    bool normalRoleCreateNativeCurrent(const QString&job,const QString&token)const;
    void retireNormalRoleCreateToken(const QString&job,const QString&token);
    bool normalRoleRecognitionCycleCurrent(const QString&cycle)const;
    bool normalRolePhysicalPreviewMatches(const QJsonObject&snapshot,const QJsonObject&stamps)const;
    bool beginNormalRoleRecognition(const QString&job,bool notifyLegacyUi);
    void prepareSourceRecognitionImpl(const QString&action,const QStringList&ids={},const QString&basis={});
    void confirmSourceRecognitionImpl(const QString&token);
    QElapsedTimer normalRoleConsentAge;
    QString normalRoleJob,normalRoleChildJob;
    std::function<bool()> normalRoleOwnAssetSignal;
    quint64 normalRoleGeneration=1;
    std::shared_ptr<NormalDraftRolePaired::Run> normalRolePending;
    NormalDraftRoleHandoff::LiveState normalRoleMachine(const QString&id)const;
    void revokeNormalRole();
    void observeNormalRoleDocument();
    bool normalRolePendingCurrent()const;
    bool normalRoleChildCurrent(const QString&owner,const QString&queue)const;
    bool bindNormalRoleChild(const QString&owner,const QString&queue);
    bool bindNormalRoleDispatched(const QJsonObject&job);
    bool sealNormalRoleCompletion(const QJsonObject&job,const QJsonObject&state,const QJsonObject&summary);
    bool resumeNormalRoleChild(const QJsonObject&completed);
    bool advanceNormalRoleOnly(const QJsonObject&job);
    bool normalRolePlannerEgressCurrent(const QString&id,const QJsonObject&request)const;
    QJsonObject sourceComposeContinuation;
    bool suspendSourceCompose(const QJsonObject &job,const QJsonObject &document,const QJsonObject &descriptors);
    bool sourceComposeCurrent() const;
    bool roleRecognitionContinuationCurrent(const QJsonObject&,const QJsonObject&,const QJsonObject&,const QJsonObject&) const;
    bool resumeRoleRecognitionContinuation(const QJsonObject&,const QString&);
    void cancelSourceCompose(bool stopChild=true);
    void checkSourceCompose();
    void sourceComposeRecognitionFinished(const QJsonObject &child);
    QJsonObject sourceRecognitionPrepared;
    quint64 sourceRecognitionPreviewEpoch=0;
    QString entryCycle,startedEntryCycle;
    std::shared_ptr<std::atomic_bool> entryReadCancel;
    QVariantMap recognitionConsentView()const;
    // One confirmed queue per active Studio. No reusable or persisted send capability.
    struct SelectedRecognitionContext {
        QJsonObject snapshot,connection; // actual effective credential stays in process memory
        bool ordinary=false;
    } selectedRecognitionPreview;
    struct SelectedRecognitionPhase {
        QString owner,queue,job,asset;
        QJsonObject body;
        quint64 epoch=0;
        std::function<bool()> current;
        bool sent=false;
    };
    struct SelectedRecognition {
        SelectedRecognitionContext context;
        QJsonObject sources,ownerRow,jobIdentity;
        QString owner,queue,job;
        QSet<QString> visualArmed;
        std::shared_ptr<SelectedRecognitionPhase> phase;
        quint64 epoch=0,jobEpoch=0;
    } selectedRecognition;
    quint64 selectedRecognitionEpoch=0;
    QJsonObject selectedRecognitionConnection(const QJsonObject&snapshot)const;
    bool selectedRecognitionContextCurrent(const SelectedRecognitionContext&context)const;
    bool selectedRecognitionPhysicalCurrent()const;
    void observeSelectedRecognition(bool force=false);
    bool selectedRecognitionCurrent(const QString&owner,const QString&queue,const QString&job={},const QString&asset={})const;
    static QJsonObject selectedRecognitionJobIdentity(const QJsonObject&job);
    bool selectedRecognitionWorkerCurrent(const QString&job,const QJsonObject&request,
        const std::shared_ptr<SelectedRecognitionPhase>&phase,bool handoff);
    void mintSelectedRecognitionJob(const QString&project,const QJsonObject&owner);
    void finishSelectedRecognition(const QString&job,const QJsonObject&summary);
    void retireSelectedRecognition(const QString&owner);
    void stopSelectedRecognition(const QString&owner,const QString&job={},bool notify=true);

    QJsonObject longSourceNativePrepared;
    // Process-local only; no credential or credential-derived identity enters a record.
    struct LongNativeAuthority {
        QString project,connection,selected;
        QJsonObject route,config;
        quint64 generation=0;
    };
    LongNativeAuthority longSourceNativePreparedAuthority;
    struct LongRangeRead;
    std::shared_ptr<LongRangeRead> longRangeRead;
    std::shared_ptr<ProposalSourceProof::Monitor> longRangeMonitor;
    LongNativeAuthority longRangeAuthority;
    QString longRangeStatus;
    QHash<QString,LongNativeAuthority> longSourceNativeOwnerConfigs;
    quint64 longSourceNativeAuthorityGeneration=1;
    bool longSourceNativeAuthorityCurrent(const LongNativeAuthority&) const;
    void observeLongSourceNativeAuthority();
    void retireLongSourceNativeOwner(const QString &project,const QJsonObject &owner);
    quint64 longSourceNativePreviewEpoch=0;
    // Independent manual source-clock authority: credentials/config stay in
    // process memory only. An invalidated native admission is never rebuilt
    // from a persisted owner or a later restored configuration.
    struct SourceClock16NativeLease {
        QString owner,project,asset,connection,selected,job,armedReceipt,completionHash;
        QJsonObject basis,ownerRow,config;
        quint64 generation=0,epoch=0;
        std::shared_ptr<std::atomic_bool> token;
    };
    SourceClock16NativeLease sourceClock16Lease;
    quint64 sourceClock16Generation=1;
    void admitSourceClock16(const QString &project,const QString &owner);
    bool sourceClock16OwnerCurrent(const QString &owner) const;
    bool bindSourceClock16Job(const QString &owner,const QString &job,quint64 epoch,const std::shared_ptr<std::atomic_bool>& token);
    bool armSourceClock16Terminal(const QString &job,const QString &receipt,const QJsonObject &completion);
    bool sourceClock16TerminalAllowed(const QJsonObject &job);
    void observeSourceClock16Authority();
    void retireSourceClock16Owner(const QString &owner,bool notify=false);
    void releaseSourceAnalysis(const QString &jobId);
    QHash<QString, QString> analysisOwners;
    QMultiHash<QString, QString> analysisWaiters;
};
