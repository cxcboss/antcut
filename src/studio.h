#pragma once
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
class MediaEngine;
class VoicePlayer;
class AudioCatalog;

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
    Q_PROPERTY(QVariantList transitions READ transitions CONSTANT)
    Q_PROPERTY(QVariantList transitionCuts READ transitionCuts NOTIFY projectChanged)
    Q_PROPERTY(QVariantMap beatDraft READ beatDraft NOTIFY beatDraftChanged)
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
    Q_PROPERTY(QVariantMap projectJobStates READ projectJobStates NOTIFY jobsChanged)
    Q_PROPERTY(QVariantList activeJobsView READ activeJobsView NOTIFY jobsChanged)
    Q_PROPERTY(QVariantList timelineClips READ timelineClips NOTIFY timelineClipsChanged)
    Q_PROPERTY(QVariantList exportTasks READ exportTasks NOTIFY exportsChanged)
    Q_PROPERTY(QVariantList homePlans READ homePlans NOTIFY jobsChanged)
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
    QVariantList messages() const;
    Q_INVOKABLE QVariantMap messagePage(int limit) const;
    QVariantList activeAssistantMessages() const;
    QVariantList attachments() const;
    QVariantList jobs() const;
    QVariantMap projectJobStates() const;
    QVariantList activeJobsView() const;
    Q_INVOKABLE QVariantMap jobSummaryById(const QString &id) const;
    QVariantList timelineClips() const;
    QVariantList exportTasks() const;
    QVariantList homePlans() const;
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
    Q_INVOKABLE void goHome();
    Q_INVOKABLE void reviseMotionGraphics(const QStringList &clipIds, const QVariantMap &design);
    Q_INVOKABLE void reviseMotionGraphic(const QString &clipId, const QVariantMap &design);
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
    Q_INVOKABLE bool send(const QString &text);
    Q_INVOKABLE void reidentifyAsset(const QString &assetId);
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
    Q_INVOKABLE void exportTo(const QUrl &url);
    Q_INVOKABLE QString suggestedExportFile() const;
    Q_INVOKABLE void exportSelection(const QVariantMap &range);
    Q_INVOKABLE void exportSavedSegments();
    Q_PROPERTY(QStringList loadingModelConnections READ loadingModelConnections NOTIFY modelCatalogChanged)
    Q_PROPERTY(QStringList testingConnections READ testingConnections NOTIFY modelCatalogChanged)
    QStringList loadingModelConnections() const;
    QStringList testingConnections() const;
    Q_INVOKABLE void refreshChatModels(const QString &id);
    Q_INVOKABLE bool chooseChatModel(const QString &id, const QString &model);
    Q_INVOKABLE void selectChatConnection(const QString &id, bool management);
    Q_INVOKABLE bool selectChatModel(const QString &id, const QString &model, bool management);
    Q_INVOKABLE bool saveChatModels(const QString &id, const QStringList &models);
    Q_INVOKABLE bool saveConnection(const QVariantMap &map);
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
    void conversationChanged();
    void settingsChanged();
    void usageChanged();
    void usageReportReady(int requestId, QVariantMap report);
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
    void reduceMotionChanged();
    void panelChanged();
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
    mutable std::optional<QVariantList> projectHeadsView, folderView;
    mutable std::optional<QVariantMap> projectJobStateView;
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
    void runFinishAnalysis(bool portrait, const QString &projectId,
                           std::function<QJsonObject(const std::function<bool()> &)> operation);
    QJsonObject beatDraftState, beatDraftInput;
    qint64 beatDraftEpoch = 0;
    void beatDraftIssue(const QString &reason, const QString &message);
    QString activeTranscriptionClip;
    QPointer<QProcess> transcriptionProcess;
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
    QString statusText = QStringLiteral("已保存"), errorText, activePanel = QStringLiteral("素材");
    bool persisted = true;
    QHash<QString, QPointer<AssistantProcess>> workers;
    QHash<QString, QPointer<QProcess>> cliWorkers;
    QSet<QString> activeJobs, imports;
    QHash<QString, QString> dispatching;
    QHash<QString, quint64> epochs;
    QHash<QString, QPointer<MediaEngine>> renderers;
    QHash<QString, std::shared_ptr<std::atomic_bool>> motionRenders;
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
    void expertReview(QJsonObject job);
    void executeFinishing(const QJsonObject &job, const QJsonObject &command, const QString &step,
                          const std::function<void()> &done);
    void executeAudioTiming(const QJsonObject &job, const QJsonObject &command, const QString &step,
                            const std::function<void()> &done);
    void refreshProject(const QString &id, bool mediaChanged = true, const QJsonObject &saved = {});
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
    bool edit(const QString &id, const QString &type, QJsonObject args, const QString &actor = "用户",
              const QString &round = {}, const QString &step = {});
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
    void pump();
    void advance(const QString &id);
    void beginTimelineRebuild(QJsonObject &job);
    void publishTimelineRebuild(QJsonObject &job);
    void queueAdvance(const QString &id, int ms = 0);
    void updateJob(QJsonObject job);
    void failJob(const QString &id, const QString &reason, const std::source_location &where = std::source_location::current());
    void executeMotion(const QJsonObject &job, const QJsonObject &command, const QString &step,
                       const std::function<void()> &done);
    void finishJob(QJsonObject job);
    void stopJob(const QString &id, bool pauseScope, bool cancel = false);
    void setGuideStatus(const QJsonObject &job, const QString &status);
    void runLocalVision(const QString &key, const QString &action, std::function<void(QString)> done);
    void launchWorker(const QString &key, QJsonObject request,
                      std::function<void(QJsonObject, QString)> onDone,
                      std::function<void(const QString &)> onStage = {});
    void planJob(QJsonObject job);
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
    void finishManualExport(const QString &path, const QString &error);
    void applyGuides(QJsonObject job);
    QString helperPath() const;
    void acceptCommands(QJsonObject job, const QJsonObject &reply, bool guiding);
    bool keepReviewedDraft(QJsonObject job, const QString &reason);
    void beginAnalysis(QJsonObject job, const QJsonObject &identified = {});
    void releaseSourceAnalysis(const QString &jobId);
    QHash<QString, QString> analysisOwners;
    QMultiHash<QString, QString> analysisWaiters;
};
