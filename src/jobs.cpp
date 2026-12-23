#include "selectionintentproposal.h"
#include "currenttimelineevidence.h"
#include "typedproposalproof.h"
#include "finiteartifact.h"
#include "finitetiming.h"
#include "recognizedcreativeowner.h"
#include "sourceunderstandingrecognitionview.h"
#include "sourceunderstandingplanproof.h"
#include "core/sourceunderstandingplan.h"
#include "chatstylelearning.h"
#include "common.h"
#include "stylenames.h"
#include "core/analysisinput.h"
#include "core/videochannel.h"
#include "core/readevidence.h"
#include "core/sourceanalysis.h"
#include "core/visualtextevidence.h"
#include "core/nativevisualevidence.h"
#include "core/diagnostics.h"
#include "core/managercontext.h"
#include "core/edits.h"
#include "core/files.h"
#include "editplan.h"
#include "editrequest.h"
#include "scopeevidence.h"
#include "providerrequest.h"
#include "standardconsultation.h"
#include "emptycreativeconstraints.h"
#include "projectroute.h"
#include "filmboard.h"
#include "filmbrief.h"
#include "legacyscoped.h"
#include "selectedvoicegain.h"
#include "legacycompoundcommit.h"
#include "ownerauthorityexclusive.h"
#include "ownerturnrouting.h"
#include "legacypublication.h"
#include "ownerroute.h"
#include "sourcescopecertificate.h"
#include "guidancelifecycle.h"
#include "localconversationhistory.h"
#include "homescope.h"
#include "homebatchstyle.h"
#include "directionalfreshproof.h"
#include "finitesourcefresh.h"
#include "typedintent.h"
#include "creativeauthority.h"
#include "media/audiotiming.h"
#include "media/speechevidence.h"
#include "media/mediaengine.h"
#include "studio.h"
#include "mixedownerintent.h"
#include "bingeometryproof.h"
#include "priorreference.h"
#include "retrybinding.h"
#include "core/localprojectreceipt.h"
#include "core/localprojectintent.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QFutureWatcher>
#include <QThread>
#include <QTimer>
#include <QtConcurrent>
#include <algorithm>
#include <optional>
#ifdef Q_OS_MACOS
#include <sys/sysctl.h>
#elif defined(Q_OS_WIN)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
namespace Read=RecognizedMaterialReadHost;
namespace Catalog=SourceUnderstandingCatalog;
bool requestsTimelineRebuild(const QString &text) {
    static const QRegularExpression clear(QStringLiteral(
        R"((?:清空[^。！？
]{0,10}时间线|时间线[^。！？
]{0,15}(?:所有|全部)[^。！？
]{0,10}(?:清空|清理|删除|删掉|去掉|清除)|(?:清理|删除|删掉|清除)[^。！？
]{0,12}时间线[^。！？
]{0,12}(?:所有|全部|整个)))"));
    static const QRegularExpression recut(QStringLiteral(R"((?:重新[^。！？
]{0,45}剪|重剪|从头剪))"));
    return clear.match(text).hasMatch() && recut.match(text).hasMatch() &&
        !containsAny(text, {"不要清空", "不用清空", "别清空", "不清空", "保留旧时间线", "保留原时间线"});
}
// Keep a second project moving on four-core desktops when a batch is
// waiting for a remote plan. Larger machines retain the three-thread budget.
constexpr int editCapacity(int threads, quint64 memory) {
    const int minimum = threads >= 4 && memory >= (quint64(8) << 30) ? 2 : 1;
    return qBound(minimum, threads / 3, memory >= (quint64(16) << 30) ? 4 : 2);
}
static_assert(editCapacity(4, quint64(16) << 30) == 2);
static_assert(editCapacity(2, quint64(16) << 30) == 1);
static_assert(editCapacity(4, quint64(4) << 30) == 1);
static_assert(editCapacity(12, quint64(16) << 30) == 4);

quint64 physicalMemoryBytes() {
#ifdef Q_OS_MACOS
    quint64 bytes = 0;
    size_t size = sizeof(bytes);
    if (sysctlbyname("hw.memsize", &bytes, &size, nullptr, 0) == 0) return bytes;
#elif defined(Q_OS_WIN)
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory)) return memory.ullTotalPhys;
#endif
    return 0;
}
bool live(const QJsonObject &j) {
    return j["status"] == "queued" || j["status"] == "running";
}
bool ended(const QJsonObject &j) {
    return j["status"] == "completed" || j["status"] == "failed" || j["status"] == "cancelled" || j["status"] == "awaiting_input";
}
bool batchRequest(const QString &p) {
    return containsAny(p, {"批量", "每条", "每一条", "逐个", "逐条", "分别", "每个视频", "每一个", "所有视频",
                           "所有的视频", "全部视频", "整批", "分别剪", "各自", "batch", "each video"});
}
bool continuesFilm(const QString &prompt) {
    static const QRegularExpression continuation(QStringLiteral(
        R"(^(?:你倒是剪(?:啊|呀)?|(?:那就|请|帮我|接着|现在|可以|那你)?(?:继续|接着|开始)(?:剪辑|剪|做)?|(?:就|请)?按(?:刚才|前面|之前|上面)(?:的(?:需求|要求|方案))?继续(?:剪辑|剪)?)[。！!？?\s]*$)"));
    return continuation.match(prompt.trimmed()).hasMatch();
}
bool requestsFilmStudy(const QString &prompt, const QJsonObject &project) {
    if (EditPlan::montage(prompt)) return true;
    if (!project["clips"].toArray().isEmpty()) return false;
    static const QRegularExpression simple(QStringLiteral(
        R"(^(?:(?:请|帮我|给我|麻烦|直接|按照选择的风格)\s*)*(?:智能剪辑|自动剪辑|剪辑视频|剪辑素材|剪辑|剪一下|剪一剪|剪|剪一个)(?:一下)?[。！!\s]*$)"));
    if (!simple.match(prompt.trimmed()).hasMatch()) return false;
    const auto assets = project["assets"].toArray();
    return std::count_if(assets.cbegin(), assets.cend(), [](const QJsonValue &value) {
        const auto asset = value.toObject();
        return (asset["kind"] == "video" || asset["kind"] == "image") && QFileInfo(asset["path"].toString()).isFile();
    }) >= 2;
}
std::optional<QString> projectStyleRequest(const QString &prompt) {
    const QString subject = QStringLiteral(
        R"((?:这[个条部份段](?:项目|视频|时间线|成片|片子)?|当前(?:项目|时间线|成片|草稿|这[个条版])?|本项目|我这[个条]项目)(?:的)?)");
    const QString learn = QStringLiteral(R"((?:学(?:习)?|提炼|提取|总结|保存|另存)(?:一下|下来)?)");
    const QString suffix = QStringLiteral(
        R"re((?:\s*[，,]?\s*(?:并|然后)?\s*(?:保存为|存为|另存为|命名为|取名为|叫作?|名称为)\s*([^。！？!]+?))?\s*[。！？!]*$)re");
    static const QRegularExpression request(
        QStringLiteral(R"(^(?:请帮我|请|麻烦|帮我|给我)*\s*(?:%1\s*%2\s*(?:剪辑)?风格|(?:把|将)?\s*%2\s*(?:剪辑)?风格\s*%1|(?:从|根据)\s*%2\s*%1\s*(?:这[个套])?(?:剪辑)?风格)%3)")
            .arg(learn, subject, suffix));
    const auto result = request.match(prompt);
    if (!result.hasMatch())
        return std::nullopt;
    const auto quotes = QStringLiteral("「」『』“”《》\"'");
    auto name = result.captured(1).trimmed();
    if (!name.isEmpty() && quotes.contains(name.front())) name.remove(0, 1);
    if (!name.isEmpty() && quotes.contains(name.back())) name.chop(1);
    return name.trimmed();
}
bool hasExplicitScript(const QString &prompt) {
    static const QRegularExpression explicitScript(
        QStringLiteral(R"re((?:字幕|旁白|配音|解说)(?:写成|内容为|改为|为|说)?[：:\s]*[「“『"]|(?:字幕|旁白|配音|解说)(?:内容为|[：:]))re"));
    return explicitScript.match(prompt).hasMatch();
}
bool needsSceneDescriptions(const QString &prompt) {
    if (!containsAny(prompt, {"旁白", "解说", "配音", "成片", "风格", "按画面", "根据画面", "视频内容", "讲解", "智能剪辑"}))
        return false;
    return !hasExplicitScript(prompt) &&
           !containsAny(prompt, {"朗读现有", "朗读已有", "只换音色", "列出风格", "查看风格", "新建风格", "创建风格"});
}
QString scopeMessageId(const QJsonObject &j) {
    return j["messageId"].toString();
}
QString readReference(const QString &p, int limit = 20000) {
    QFile f(p);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return QString::fromUtf8(f.read(limit)).trimmed();
}
QStringList explicitPaths(const QString &s) {
    QStringList paths;
    static const QRegularExpression quoted(QStringLiteral(R"re(["“「『]((?:/|~/)[^"”」』\n]+)["”」』])re"));
    auto it = quoted.globalMatch(s);
    while (it.hasNext())
        paths << it.next().captured(1);
    static const QRegularExpression bare(QStringLiteral(R"re(((?:/|~/)[^\s，。！？、"”「」]+))re"));
    it = bare.globalMatch(s);
    while (it.hasNext())
        paths << it.next().captured(1);
    QStringList good;
    for (const auto &p : paths) {
        auto path = localPath(p);
        if (QFileInfo::exists(path) && !good.contains(path))
            good << path;
    }
    return good;
}
bool requestsOtherMedia(const QString &prompt) {
    static const QRegularExpression separators(QStringLiteral("[，。！？；,;\\n]"));
    static const QRegularExpression action(QStringLiteral(
        R"(^(?:(?:请|麻烦|帮我|给我|再|先|顺便|另外)\s*)*(?:(?:从|在)[^，。]{1,40}(?:目录|文件夹|素材库)(?:里|中)?\s*)?(导入|搜索|查找|找(?:一下|出|到)?)\s*(.+)$)"));
    for (const auto &clause : prompt.split(separators, Qt::SkipEmptyParts)) {
        const auto match = action.match(clause.trimmed());
        if (!match.hasMatch()) continue;
        const auto description = match.captured(2);
        if (!containsAny(description, {"视频", "素材", "片段", "文件"})) continue;
        if (match.captured(1) == "导入" || containsAny(clause, {"目录", "文件夹", "素材库"})) return true;
        if (!containsAny(description, {"当前", "本项目", "这条", "这段", "视频中", "视频里", "素材中", "素材里",
                                      "时间线", "线索", "精彩", "亮点", "高光"})) return true;
    }
    return false;
}
QStringList findSource(const QString &q, const QStringList &roots, const QJsonArray &facts) {
    struct Candidate {
        int score;
        QString path;
    };
    QVector<Candidate> found;
    QHash<QString, QString> desc;
    for (auto v : facts) {
        auto f = v.toObject();
        desc.insert(f["path"].toString(), f["text"].toString().left(500));
    }
    auto terms = q.toLower();
    for (const QString &w : {"帮我", "视频", "录的", "素材", "那段", "文件", "目录", "上周", "最近", "上次",
                             "导入", "一下", "找一下", "找出", "搜索", "今天", "昨天", "剪辑", "给我"})
        terms.replace(w, " ");
    const auto files = collectFiles(roots, true);
    const auto now = QDateTime::currentDateTime();
    for (const auto &p : files) {
        QFileInfo f(p);
        int score = 0;
        QString title = f.completeBaseName().toLower(), body = (p + " " + desc[p]).toLower();
        for (const auto &word : terms.split(QRegularExpression("[[:space:]，。!?、]+"), Qt::SkipEmptyParts)) {
            if (word.size() < 2)
                continue;
            if (title.contains(word))
                score += 10;
            for (int i = 0; i + 1 < word.size(); ++i) {
                auto bit = word.mid(i, 2);
                if (title.contains(bit))
                    score += 3;
                else if (body.contains(bit))
                    ++score;
            }
        }
        auto age = f.lastModified().daysTo(now);
        if (q.contains("上周") && age >= 5 && age <= 14)
            score += 2;
        if (q.contains("昨天") && age == 1)
            score += 2;
        if (score > 0)
            found.push_back({score, p});
    }
    std::stable_sort(found.begin(), found.end(),
                     [](const Candidate &a, const Candidate &b) { return a.score > b.score; });
    QStringList r;
    for (const auto &c : found) {
        if (r.size() >= 5 || c.score < found.first().score)
            break;
        r << c.path;
    }
    return r;
}
} // namespace
// This is a local, disposable UI hint, never a submission or source grant.
// Both the original Send and the batch reviewer keep their own admission.
// No provider, media path, credential load, or persistent write is allowed.
QString Studio::selectedPlanDraftHint(const QString &project, const QString &text) const {
#ifdef Q_OS_MAC
    try {
        const auto goal = text.trimmed();
        if (goal.isEmpty() || text.size() > 300 || project.isEmpty() || project != scope() ||
            current.value("id") != project || !selection.isEmpty() || !clipSelection.isEmpty() ||
            !selectedPlanAvailable() || text != draft())
            return {};
        // Offer a choice only for a fresh, unscoped creative turn. Do not
        // intercept consultation, history, other projects or explicit edits.
        static const QRegularExpression reserved(QStringLiteral(
            R"rx([?？@/\\:：%％\p{N}]|不|别|仅|只用|全部|所有|指定|本批|这批|选中|所选|刚才|刚刚|上次|原来|项目|工程|素材库|文件|链接|删除|替换|修改|添加|加上|分割|重剪|字幕|配音|音乐|旁白|原音|原声|静音|音轨|转场|特效|时长|秒|分钟|帧率|画幅|上传|发送|导出|发布|解释|建议|计划|怎么办|怎么剪|示例|参考|风格预设)rx"));
        if (reserved.match(goal).hasMatch() || ProviderRequest::privateText(goal) ||
            LocalConversationHistory::parse(goal).kind != LocalConversationHistory::Kind::None ||
            (StandardConsultation::available() &&
             StandardConsultation::inspect(goal) != StandardConsultation::Kind::Unclaimed))
            return {};
        const auto parsed = ClauseCertificate::classify(goal);
        if (!parsed.complete || parsed.spans.isEmpty() || parsed.spans.size() > 5) return {};
        // Accept an informal request without a conventional output noun,
        // for presentation only. Never promote its adjective to a command.
        static const QRegularExpression loose(QStringLiteral(
            R"rx(^(?:(?:请|帮我|替我|给我|麻烦你|我想|我想要|直接|简单)\s*){0,3}(?:剪(?:辑)?(?:一下|一版|一条|一段|一支|个|一部|一个|成|出)?|编排(?:一下|一版|一条|一段|成)?|做(?:成|一部|一支|一条|一个)|制作(?:成|一部|一支|一条|一个))(?:[\p{Han} ]{0,48}(?:短片|成片|影片|故事|视频|作品|片子|片段|混剪|草稿|预告片|小片))?[吧呀啊]?$)rx"));
        bool first = true;
        for (const auto &part : parsed.spans) {
            using Act = ClauseCertificate::Act;
            const auto literal = ClauseCertificate::text(goal, part);
            if ((part.act != Act::EditNow && part.act != Act::Unknown) ||
                literal != ClauseCertificate::masked(goal, part)) return {};
            if (first) {
                if (!OwnerRoute::wholeForm(literal) &&
                    !loose.match(ClauseCertificate::speechHead(literal)).hasMatch()) return {};
                first = false;
            } else if (!OwnerRoute::creativeBrief(literal)) return {};
        }
        const auto scopeRoute = ProjectRoute::resolve(goal, project, db.list("projects"));
        if (scopeRoute.state != ProjectRoute::State::Active || scopeRoute.target != project ||
            scopeRoute.effective != goal || !scopeRoute.contextOperands.isEmpty()) return {};
        const auto queue = db.get(SourceRecognitionView::pointerSpace, project).value("queue").toString();
        if (!Catalog::fingerprint(queue)) return {};
        const auto connection = activeConnectionId();
        return Catalog::hash({{"project", project}, {"revision", current.value("revision")},
                              {"ownerQueue", queue}, {"text", text}, {"connection", connection},
                              {"model", chatModel(connection, false, project)}});
    } catch (...) {
        // Failure cannot mint a review token or a model call.
    }
#else
    Q_UNUSED(project);
    Q_UNUSED(text);
#endif
    return {};
}
bool Studio::send(const QString &input) {
    if(selectedPlanActive())return false;
    const auto filmScope=scope();
    if (filmScope!="home" && attachments().isEmpty() && filmFollowup(input.trimmed())) {
        if (scope()==filmScope && draft().trimmed()==input.trimmed()) setDraft({});
        return true;
    }
    ordinaryWholeChatScopeClarified=false;
    // A preview is not a submitted job. Keep the composer intact until confirmation.
    if (handleTailRequest(input)) return false;
    QElapsedTimer timer;
    timer.start();
    bool accepted = false;
    const auto flashSendSession=selectedHistorySession,flashSendGeneration=flashOriginSendGeneration;
    safe([&] {
        auto prompt = input.trimmed();
        require(!prompt.isEmpty(), "请输入消息");
        revokeNormalRole();
        if(!sourceComposeContinuation.isEmpty())cancelSourceCompose();
        revokeReadOnlyIntentProposals();
        // Copied chat bubbles include a display-only style caption. Only
        // accept an exact match to the current single-line selection.
        const auto starter = QStringLiteral("按照选择的风格剪辑视频");
        if (scope() != "home" && prompt.startsWith(starter + "\n风格 · ")) {
            const auto name = db.get("styles", activeStyleId()).value("name").toString();
            if (!name.isEmpty() && !name.contains('\n') && !name.contains('\r') &&
                prompt == starter + "\n风格 · " + name) prompt = starter;
        }
        const QString origin = scope(), id = newId(), submitted = prompt;
        const auto route=ProjectRoute::resolve(prompt,origin,db.list("projects"));
        const auto clarifyProject=[&](const QString& question=QStringLiteral("请明确目标项目。"),bool localRead=false){
            localRead|=RecognizedMaterialReadHost::parse(submitted).matched;
            const auto jid=newId();
            QJsonObject job{{"id",jid},{"scope",origin},{"projectId",origin},{"messageId",id},{"prompt",submitted},
                {"status","awaiting_input"},{"stage","awaiting_input"},{"phase","待补充"},{"reply",question},
                {"needsInputQuestion",question},{"outcomeNotVerified",true},{"outcomePartial",false},
                {"wantsExport",false},{"commands",QJsonArray{}},{"createdAt",nowISO()}};
            QJsonObject owner{{"id",id},{"role","user"},{"text",submitted},{"status","done"}};
            QJsonObject reply{{"role","assistant"},{"text",question},{"status","done"},
                {"replyTo",id},{"jobId",jid},{"terminalKind","question"}};
            if(localRead){owner["localEvidenceOnly"]=true;job["localEvidenceOnly"]=true;reply["localEvidenceOnly"]=true;}
            db.transaction([&]{
                recordMessage(origin,owner);
                db.put("jobs",jid,job);db.put("jobHeads",jid,jobSummary(job));
                recordMessage(origin,reply);
                db.erase("draftText",origin);
            });
            pendingDrafts.remove(origin);accepted=true;emit conversationChanged();emit jobsChanged();
        };
        if(RecognizedMaterialReadHost::ordinaryShapeReserved(db,origin,submitted)&&route.state!=ProjectRoute::State::Active){
            clarifyProject(QStringLiteral("请在当前项目查询。"),true);return;
        }
        if(route.state==ProjectRoute::State::Clarify){clarifyProject();return;}
        if(route.state==ProjectRoute::State::Switch&&LocalConversationHistory::parse(route.effective).kind!=LocalConversationHistory::Kind::None){
            clarifyProject(QStringLiteral("请先切换项目，再查看历史。"));return;
        }
        const bool switched=route.state==ProjectRoute::State::Switch;
        const auto initialEffective=switched?route.effective:prompt;
        const auto initialStance=TurnExecutionContract::inspect(initialEffective);
        const bool earlyWriteBarrier=OwnerTurnRouting::blocksTimelineClaim(initialEffective,initialStance);
        if(switched&&db.get("connections",activeConnectionId()).value("kind")=="api"&&
           SelectedVoiceGain::shape(LegacyGrammar::parse(initialEffective))){
            clarifyProject(QStringLiteral("请在目标项目选择一段配音。"),true);return;
        }
        if(switched&&LegacyCompound::standardAvailable()&&LegacyCompound::standardAttempt(initialEffective)){
            clarifyProject(QStringLiteral("请在目标项目重新发起。"));return;
        }
        if(switched&&!earlyWriteBarrier&&(roleCompositionV2Attempt(submitted)||(MixedOwnerIntent::enabled()&&MixedOwnerIntent::parse(submitted).state!=MixedOwnerIntent::State::Other)||
            (OccurrenceOwner::enabled()&&OccurrenceOwner::attempt(route.effective)))){
            clarifyProject(QStringLiteral("请在目标项目重新发起。"));return;
        }
        if(switched){
            if(!ProjectRoute::contextValid(route,db.get("documents",route.target),db.list("projects"))){
                clarifyProject();return;
            }
            // Do not reinterpret either project's pending attachments,
            // prior selection, or in-flight owner request as switch inputs.
            if(!db.list("attachment/"+origin).isEmpty()||!db.list("attachment/"+route.target).isEmpty()||
               dispatching.contains(origin)||dispatching.contains(route.target)||
               !db.activeMessages(origin,true,1).isEmpty()||!db.activeMessages(route.target,true,1).isEmpty()){
                clarifyProject();return;
            }
            for(auto v:db.activeJobHeads()){
                auto j=v.toObject();
                if(live(j)&&(j["projectId"]==origin||j["scope"]==origin||j["projectId"]==route.target||j["scope"]==route.target)){
                    clarifyProject();return;
                }
            }
            // No document/media/selection from A is used to construct B's
            // owner request. Only the local directory chose B.
            activateProject(route.target,true);
            if(scope()!=route.target||current["id"]!=route.target||
                db.get("documents",route.target)["id"]!=route.target){clarifyProject();return;}
            setClipSelection({},{});media->seek(0);
            prompt=route.effective;
        }
        const QString s = scope();
        const bool management = s == "home";
        if(!management&&LocalProjectIntent::parse(prompt).matched&&
           db.get("connections",activeConnectionId())["kind"]!="local"){
            // Recycle/restore is a narrow native project operation, and
            // selecting a remote model is never authority to disclose the
            // current workspace while asking to restore another project.
            clarifyProject(QStringLiteral("请切换本机助手再操作。"));return;
        }
        const auto credentials = connectionFromMessage(prompt);
        if (!credentials.isEmpty()) {
            require(management, "请在首页项目助手中添加 API 连接");
            prompt = QStringLiteral("检测并添加 API 连接");
        }
        bool outstanding = dispatching.contains(s) || !db.activeMessages(s, true, 1).isEmpty();
        if (!outstanding) {
            for (const auto &value : db.activeJobHeads()) {
                const auto job = value.toObject();
                if ((!management || job["manager"].toBool()) &&
                    (job["scope"] == s || job["projectId"] == s) && live(job)) {
                    outstanding = true;
                    break;
                }
            }
        }
        const auto linked=switched?QJsonArray{}:db.list("attachment/"+s);
        // Fresh, exact user text only. Reserve the ordinary local inquiry
        // before consultation, history, retry, style, or source-path heuristics.
        if(Read::ordinaryShapeReserved(db,s,prompt)){
            const auto localRequest=Read::parse(prompt);
            const auto pointer=db.get("sourceRecognitionManager/v1/project",s);
            const auto queue=pointer["queue"].toString();
            const bool ordinaryOrigin=!management&&Read::R::ordinaryOriginMarked(db,s,queue);
            if(db.get("paused",s)["value"].toBool()){clarifyProject(QStringLiteral("队列已暂停，请先继续。"),true);return;}
            if(management||switched||outstanding||current["id"]!=s||!linked.isEmpty()||!credentials.isEmpty()||
               !ordinaryOrigin||localRequest.modality==Read::R::Modality::Compare){
                clarifyProject(QStringLiteral("本批证据查询不可用。"),true);return;
            }
            const auto doc=db.get("documents",s);
            auto ids=clipSelection;if(ids.isEmpty()&&!selection.isEmpty())ids.append(selection);
            const auto cert=Read::certificate(doc,id,prompt,ids);
            const auto turn=TurnExecutionContract::freeze(prompt,doc,id);
            if(cert.isEmpty()||!QStringList{"read","source_read"}.contains(turn["kind"].toString())){
                clarifyProject(QStringLiteral("请指定素材和时间。"),true);return;
            }
            const auto manifest=Catalog::manifest(db,queue),state=Catalog::state(db,queue);
            const auto row=Catalog::assetRow(doc,cert["asset"].toString());
            const auto evidence=Read::R::selectedReadEvidence(db,s,queue,manifest,state,row,true);
            const auto batch=evidence["batch"].toString();
            const auto producer=Catalog::ownerRow(db,s,manifest["owner"].toString());
            const auto readRoute=[this,producer]{
                return SourceUnderstandingPlanProof::recognitionRoute(db.get("connections",producer["connectionId"].toString()),
                    producer["requestedModel"].toString());
            };
            const auto recognition=readRoute();
            if(pointer["project"]!=s||!Catalog::fingerprint(batch)||recognition.isEmpty()||
               Catalog::hash(recognition)!=manifest["consent"].toObject()["configurationFingerprint"]){
                clarifyProject(QStringLiteral("本批素材尚无可用证据。"),true);return;
            }
            const auto jid=newId();
            const auto projectRoute=ProjectRoute::certificate(route,s,id,prompt,doc);
            QJsonObject msg{{"id",id},{"role","user"},{"text",prompt},{"status","running"},
                {"ownerProjectRoute",projectRoute},{"selectedClipId",selection},{"selectedClipIds",QJsonArray::fromStringList(ids)},
                {"currentTimelineEvidenceAtSend",cert},{"recognizedMaterialReadAtSend",cert},
                {Read::ordinaryKey,batch},{"turnExecutionContract",turn},{"localEvidenceOnly",true}};
            QJsonObject job{{"id",jid},{"scope",s},{"projectId",s},{"messageId",id},{"prompt",prompt},
                {"ownerProjectRoute",projectRoute},{"currentTimelineEvidenceAtSend",cert},{"recognizedMaterialReadAtSend",cert},
                {Read::ordinaryKey,batch},{"turnExecutionContract",turn},{"localEvidenceOnly",true},
                {"status","queued"},{"stage","current_timeline_evidence"},
                {"phase","核对原片"},{"connectionId","local"},{"requestedModel",""},{"name",doc["name"]},{"createdAt",nowISO()},
                {"commands",QJsonArray{}},{"index",0},{"requiresTimelineEdit",false},{"wantsExport",false},{"sourceStudy",false}};
            const auto seal=Read::ordinarySeal(job,msg);
            if(projectRoute.isEmpty()||seal.isEmpty()){clarifyProject(QStringLiteral("请重新指定素材。"),true);return;}
            // Lifetime-bound monotone veto. No provider config or credential
            // is retained; recognition is normalized registry metadata only.
            using Monitor=ProposalSourceProof::Monitor;
            const auto guard=std::shared_ptr<QObject>(new QObject,[](QObject*p){p->deleteLater();});
            auto monitor=std::shared_ptr<Monitor>(new Monitor(Catalog::hash(seal),s),[guard](Monitor*p){delete p;});
            const auto invalidate=[this,w=std::weak_ptr<Monitor>(monitor),s,doc,ids,bin=localRequest.bin,pointer,queue,state,readRoute,recognition]{
                if(const auto m=w.lock()){
                    auto now=clipSelection;if(now.isEmpty()&&!selection.isEmpty())now.append(selection);
                    if(shuttingDown||scope()!=s||current["id"]!=s||db.get("documents",s)!=doc||
                       (!bin&&now!=ids)||db.get("paused",s)["value"].toBool()||
                       db.get("sourceRecognitionManager/v1/project",s)!=pointer||Catalog::state(db,queue)!=state||readRoute()!=recognition)
                        m->cancelled.store(true);
                }
            };
            connect(this,&Studio::projectChanged,guard.get(),invalidate);
            if(!localRequest.bin)
                connect(this,&Studio::selectionChanged,guard.get(),[w=std::weak_ptr<Monitor>(monitor)]{
                    if(const auto m=w.lock())m->cancelled.store(true);
                });
            connect(this,&Studio::sourceRecognitionChanged,guard.get(),invalidate);
            connect(this,&Studio::settingsChanged,guard.get(),invalidate);
            connect(this,&Studio::jobsChanged,guard.get(),invalidate);
            db.transaction([&]{
                recordMessage(s,msg);db.put("jobs",jid,job);db.put("jobHeads",jid,jobSummary(job));
                db.put(Read::ordinarySpace,"job/"+jid,seal);db.put(Read::ordinarySpace,"owner/"+id,seal);
                db.erase("draftText",s);
            });
            currentTimelineEvidenceMonitors[jid]=monitor;invalidate();
            pendingDrafts.remove(s);accepted=true;emit conversationChanged();emit jobsChanged();
            QTimer::singleShot(0,this,[this]{safe([&]{pump();});});return;
        }
        // A finite query over a selected pointer is already claimed here.
        // Do not let generic history, attachment/file or planner heuristics
        // touch a named path, including with the typed read switch disabled.
        const bool selectedRead=!management&&
            (RecognizedMaterialReadHost::parse(prompt).matched||CurrentTimelineEvidence::parse(prompt).matched)&&
            SourceUnderstandingCatalog::selectedProjectPointer(db,s);
        if(selectedRead){
            if(db.get("paused",s).value("value").toBool()){
                clarifyProject(QStringLiteral("队列已暂停，请先继续。"));return;
            }
            if(!RecognizedMaterialReadHost::enabled()||!RecognizedMaterialReadHost::parse(prompt).matched){
                clarifyProject(QStringLiteral("本批证据查询不可用。"));return;
            }
        }
        // Exact current-project history belongs to the local user. Never
        // construct an analyzer/model request or broad manager-memory lookup.
        const auto localHistory=LocalConversationHistory::parse(prompt);
        if(!selectedRead&&!management&&localHistory.kind!=LocalConversationHistory::Kind::None){
            using H=LocalConversationHistory::Kind;
            const auto jid=newId();
            db.transaction([&]{
                QString reply,kind;
                if(switched||origin!=s||scope()!=s||current.value("id")!=s||
                   !LocalConversationHistory::current(db,s))reply=QStringLiteral("请重新打开当前项目。");
                else if(outstanding||!linked.isEmpty()||!credentials.isEmpty())
                    reply=QStringLiteral("请先结束任务并移除附件。");
                else if(localHistory.kind==H::Continue)reply=QStringLiteral("请说明下一步剪辑目标。");
                else if(localHistory.kind==H::Ambiguous)reply=QStringLiteral("请明确要查看的历史。");
                else {
                    reply=LocalConversationHistory::answer(db,s,localHistory);
                    if(!reply.isEmpty())kind=localHistory.kind==H::Summary?QStringLiteral("summary"):QStringLiteral("search");
                }
                const bool answered=!kind.isEmpty();
                if(reply.isEmpty())reply=QStringLiteral("当前历史待核对。");
                QJsonObject job{{"id",jid},{"scope",s},{"projectId",s},{"messageId",id},{"prompt",submitted},
                    {"status",answered?"completed":"awaiting_input"},{"stage",answered?"dialogue_answer":"awaiting_input"},
                    {"phase",answered?"已答复":"待补充"},{"reply",reply},{"progress",1.},
                    {"outcomeNotVerified",!answered},{"outcomePartial",false},{"wantsExport",false},
                    {"commands",QJsonArray{}},{"createdAt",nowISO()},{"localConversationHistory",kind}};
                if(!answered)job["needsInputQuestion"]=reply;
                recordMessage(s,{{"id",id},{"role","user"},{"text",submitted},{"status","done"}});
                db.put("jobs",jid,job);db.put("jobHeads",jid,jobSummary(job));
                recordMessage(s,{{"id","dialogue/"+jid},{"role","assistant"},{"text",reply},{"status","done"},
                    {"replyTo",id},{"jobId",jid},{"terminalKind",answered?"answer":"question"}});
                db.markApplied("dialogue-terminal/"+jid);
                db.erase("draftText",s);
            });
            pendingDrafts.remove(s);accepted=true;emit conversationChanged();emit jobsChanged();return;
        }
        // Installed consultation owns a pure, fully consumed no-effect
        // owner turn before any dedicated writer or legacy planner can
        // interpret its editing-topic words as native commands.
        const auto consultation=StandardConsultation::available()?StandardConsultation::inspect(prompt):StandardConsultation::Kind::Unclaimed;
        if(!selectedRead&&!management&&consultation!=StandardConsultation::Kind::Unclaimed){
            if(switched||origin!=s||outstanding||!linked.isEmpty()||!credentials.isEmpty()||current.value("id")!=s){
                clarifyProject(QStringLiteral("请在当前草稿单独发起咨询。"));return;
            }
            const auto snapshot=db.get("documents",s);const auto connection=activeConnectionId(),jid=newId();
            auto config=db.get("connections",connection);config["model"]=chatModel(connection,false,s);
            QJsonObject owner{{"id",id},{"role","user"},{"text",prompt},{"status","running"},
                {"connectionId",connection},{"requestedModel",config.value("model")},{"createdAt",nowISO()},
                {"ownerProjectRoute",ProjectRoute::certificate(route,origin,id,prompt,snapshot)}};
            const auto claim=StandardConsultation::freeze(owner,snapshot,config);
            if(claim.isEmpty()){clarifyProject(QStringLiteral("当前咨询范围待核对。"));return;}
            owner[StandardConsultation::claimKey]=claim;
            QJsonObject job{{"id",jid},{"scope",s},{"projectId",s},{"messageId",id},{"prompt",prompt},
                {"ownerProjectRoute",owner.value("ownerProjectRoute")},{StandardConsultation::claimKey,claim},
                {"status","queued"},{"stage",StandardConsultation::stage},{"phase","等待答复"},{"connectionId",connection},
                {"requestedModel",config.value("model")},{"createdAt",nowISO()},{"commands",QJsonArray{}},{"index",0},
                {"requiresTimelineEdit",false},{"wantsExport",false},{"sourceStudy",false},{"sceneNarration",false},
                {"autoName",false},{"adviceOnly",true}};
            db.transaction([&]{
                require(db.get("documents",s)==snapshot&&db.get("jobs",jid).isEmpty()&&db.get("chat/"+s,id).isEmpty(),"咨询范围已变化");
                recordMessage(s,owner);db.put("jobs",jid,job);db.put("jobHeads",jid,jobSummary(job));db.erase("draftText",s);
            });
            pendingDrafts.remove(s);accepted=true;emit conversationChanged();emit jobsChanged();
            QTimer::singleShot(0,this,[this]{safe([&]{pump();});});return;
        }
        // Finite owner-confirmed mixed source route. It sees only this
        // literal unswitched turn and never guesses a role from attachments,
        // prior chats or model output. Ordinary picture-only and read turns
        // continue unchanged when it does not recognize this grammar.
        // While the explicit ordinary submission pilot is enabled, a
        // source-less ordinary positive root in Chat cannot silently
        // normalize to all imported media. The scoped Create Draft action
        // supplies the distinct consent; old explicit delegated/semantic/
        // fully scoped whole routes are unchanged.
        if(!selectedRead&&ProviderWholeScope::ordinarySubmitEnabled()&&!management&&!switched&&s!="home"&&
           submitted.size()<=1024&&ProviderWholeScope::recognizedWholeDraft(db.get("documents",s))){
            const auto ordinary=ProviderWholeScope::ordinaryWholePurpose(submitted);
            if(ordinary&&ordinary.exact.source==ProviderWholeScope::Source::Implicit){
                clarifyProject(QStringLiteral("请确认当前素材后生成草稿。"));
                ordinaryWholeChatScopeClarified=accepted;
                return;
            }
        }
        const bool delegatedPreclaim=ProviderWholeScope::delegatedRouteEnabled()&&bool(ProviderWholeScope::delegatedPurpose(submitted));
        const bool semanticPreclaim=delegatedPreclaim||(RecognizedCreativeOwner::enabled()&&ProviderWholeScope::recognizedSemanticAttempt(submitted));
        if(!selectedRead&&!semanticPreclaim&&!management&&!switched&&!earlyWriteBarrier&&handleRoleCompositionV2(id,submitted,
                !outstanding&&linked.isEmpty()&&credentials.isEmpty())){
            accepted=true;return;
        }
        if(!selectedRead&&!semanticPreclaim&&!management&&!switched&&!earlyWriteBarrier&&handleDirectMixedComposition(id,submitted,
                !outstanding&&linked.isEmpty()&&credentials.isEmpty())){
            accepted=true;return;
        }
        const auto connection=management?managerConnectionId():activeConnectionId();
        QJsonObject retryBinding;
        const auto rawText=prompt;
        QString selectedId=switched?QString{}:selection;auto selectedIds=switched?QStringList{}:clipSelection;
        auto selectedPlayhead=switched?0:media->positionMs();
        auto retryStyle=activeStyleId(),retrySkill=activeSkillId();
        const bool filmContinuation=s!="home"&&RetryBinding::filmContinuation(rawText);
        if(!selectedRead&&!management&&(RetryBinding::bare(rawText)||filmContinuation||(s!="home"&&continuesFilm(rawText)))){
            auto answerOnly=[&](QString answer){
                db.transaction([&]{
                    recordMessage(s,QJsonObject{{"id",id},{"role","user"},{"text",rawText},{"status","done"},{"createdAt",nowISO()}});
                    recordMessage(s,QJsonObject{{"role","assistant"},{"text",answer},{"status","done"},{"replyTo",id}});
                    db.erase("draftText",s);
                });
                pendingDrafts.remove(s);accepted=true;emit conversationChanged();emit jobsChanged();
            };
            if(!RetryBinding::bare(rawText)&&!filmContinuation){
                answerOnly(QStringLiteral("请明确要继续的剪辑目标。"));return;
            }
            if(outstanding||!linked.isEmpty()){
                answerOnly(QStringLiteral("请先结束当前任务，再重试。"));return;
            }
            QJsonObject previousOwner,previous;
            const auto chat=db.latestMessages(s,32);
            for(qsizetype i=chat.size();i>0;--i){
                const auto row=chat.at(i-1).toObject();
                if(row["role"]!="user")continue;
                const auto heads=db.jobsForMessages({row["id"].toString()});
                if(heads.size()!=1)break;
                previousOwner=row;previous=db.get("jobs",heads.first().toObject()["id"].toString());break;
            }
            const auto previousProject=previous["timelineRebuildTarget"].toString(previous["projectId"].toString());
            const auto original=previousOwner["text"].toString();
            if(previous.contains("singleVisionAtSend")||previousOwner.contains("singleVisionAtSend")){
                answerOnly(QStringLiteral("请重新发起本次画面剪辑。"));return;
            }
            if(previous.contains("recognizedCreativeOwner")||previousOwner.contains("recognizedCreativeOwner")||
               SelectionIntentProposal::marked(db,previous)||SelectionIntentProposal::ownerMarked(db,previousOwner)||
               SourceUnderstandingPlanProof::ordinaryMarked(db,previous)){
                answerOnly(QStringLiteral("请重新发起语义选材要求。"));return;
            }
            if(previous.isEmpty()||previousProject!=s||previous["scope"]!=s||previous["messageId"]!=previousOwner["id"]||
                previous["prompt"]!=original||original.isEmpty()||RetryBinding::bare(original)||previous["manager"].toBool()||
                previous["batch"].toBool()||previous["analysisOnly"].toBool()||previous["nameFromContent"].toBool()||
                !previous["sourcePaths"].toArray().isEmpty()||!previous["attachments"].toArray().isEmpty()||!previous["guides"].toArray().isEmpty()||
                !previous["acceptedGuides"].toArray().isEmpty()||!previousOwner["attachments"].toArray().isEmpty()||
                !QStringList{"failed","cancelled"}.contains(previous["status"].toString())||
                !(previous["requiresTimelineEdit"].toBool()||previous["sourceStudy"].toBool()||!EditOutcome::expected(original,true).isEmpty())){
                answerOnly(QStringLiteral("当前没有可直接重试的失败剪辑，请重新说明。"));return;
            }
            if(filmContinuation&&(previous["status"]!="failed"||!previous["sourceStudy"].toBool()||
                previousOwner["retryBinding"].isObject()||previousOwner["rawUserText"].isString()||
                previous["retryBinding"].isObject()||previous["continuedFrom"].isString())){
                answerOnly(QStringLiteral("请明确要继续的剪辑目标。"));return;
            }
            if(FiniteArtifact::requested(previous)){answerOnly(QStringLiteral("请重新指定文字及时间。"));return;}
            if(FiniteTiming::requested(previous)){answerOnly(QStringLiteral("请重新指定片段和时间。"));return;}
            if(previous["filmVersion"]==1 && previous["filmNoEdits"].toBool()){
                answerOnly(QStringLiteral("请调整保留镜头选项或补充文案后重新发起智能剪辑。"));return;
            }
            if(previous["filmVersion"]==1 && previous["stage"]=="filmCheck" && previous["status"]=="failed"){
                retryJob(previous["id"].toString());
                accepted=errorText.isEmpty();
                if(accepted && draft().trimmed()==rawText)setDraft({});
                return;
            }
            if(RetryBinding::possiblePublicWrite(db,s,previous)){
                answerOnly(QStringLiteral("已有修改或写入待核对，请明确剩余操作。"));return;
            }
            const auto snapshot=db.get("documents",s);
            // The film dialog supplies options outside the prompt. A generic
            // chat retry would lose both the bin scope and those options.
            if(previous["filmVersion"]==1 && previous["stage"]=="analyze" && previous["index"].toInt()==0 &&
               previous["commands"].toArray().isEmpty() && previous["filmGuides"].toArray().isEmpty()){
                require(previousOwner["filmJob"]==previous["id"] && previousOwner["connectionId"]==previous["connectionId"] &&
                    previousOwner["requestedModel"]==previous["requestedModel"] && ProjectRoute::jobValid(db,previous) &&
                    previous["filmRevision"]==snapshot["revision"] && previous["filmOptions"].isObject() &&
                    !db.hasRoundEdits(s,previous["id"].toString()) && scope()==s,"草稿或剪辑任务已变化，请重新发起剪辑");
                const auto styleId=previousOwner["styleId"].toString();
                require(!styleId.isEmpty() && (styleId=="none" || !db.get("styles",styleId).isEmpty()),"请重新选择剪辑风格");
                auto options=previous["filmOptions"].toObject().toVariantMap();
                if(previous["effectsOnly"].toBool())options["effectsOnly"]=true;
                accepted=startFilm(styleId,original,options);
                Diagnostics::record("film.retry",{{"projectId",Diagnostics::id(s)},{"jobId",Diagnostics::id(previous["id"])},{"result",accepted?"submitted":"rejected"}});
                if(accepted && draft().trimmed()==rawText)setDraft({});
                return;
            }
            const bool directFailedFilm=previous["status"]=="failed"&&previous["sourceStudy"].toBool()&&
                !previousOwner["retryBinding"].isObject()&&!previousOwner["rawUserText"].isString()&&
                !previous["retryBinding"].isObject()&&!previous["continuedFrom"].isString();
            const auto studied=directFailedFilm?RetryBinding::studiedSources(previous,snapshot,true):QJsonObject{};
            if(filmContinuation&&studied.isEmpty()){
                answerOnly(QStringLiteral("原素材范围已变化，请重新说明剪辑要求。"));return;
            }
            const auto requestedScope=ScopeEvidence::inspect(original,!snapshot["clips"].toArray().isEmpty());
            if(requestedScope.scoped){
                const auto oldScope=previous["scopeAtSend"].toObject();
                if(!oldScope.isEmpty()&&!ScopeEvidence::matches(oldScope,s,previousOwner["id"].toString(),original,snapshot)){
                    answerOnly(QStringLiteral("原目标已变化，请重新指定片段。"));return;
                }
                if(previous["typedIntentKey"].isString()){
                    const auto oldTyped=typedBasis(previous);
                    if(oldTyped["snapshotHash"]!=TypedIntent::fingerprint(snapshot)){
                        answerOnly(QStringLiteral("原目标已变化，请重新指定片段。"));return;
                    }
                }
            }
            if(requestedScope.currentObject||requestedScope.historical){
                selectedId=previousOwner["selectedClipId"].toString();selectedIds.clear();
                for(auto v:previousOwner["selectedClipIds"].toArray())selectedIds.append(v.toString());
                const auto clips=snapshot["clips"].toArray();
                if((!selectedId.isEmpty()&&indexOfId(clips,selectedId)<0)||
                    std::any_of(selectedIds.cbegin(),selectedIds.cend(),[&](const QString&id){return indexOfId(clips,id)<0;})){
                    answerOnly(QStringLiteral("原选中片段已变化，请重新选择。"));return;
                }
                selectedPlayhead=previousOwner["playheadMs"].toInteger();
            }
            const auto previousStyle=previous["style"].toObject();
            retryStyle=previousStyle["id"].toString(previousOwner["styleId"].toString());
            retrySkill=previousOwner["skillId"].toString("auto");
            if(!previousStyle.isEmpty()&&!retryStyle.isEmpty()&&retryStyle!="auto"&&
                db.get("styles",retryStyle).isEmpty()){
                answerOnly(QStringLiteral("原风格已不可用，请选择风格。"));return;
            }
            const auto snapshotHash=ScopeEvidence::snapshotHash(snapshot);
            require(snapshotHash.size()==64,"当前草稿无法核对");
            auto feedback=previous["lastValidatedPlanError"].toString();
            if(feedback.isEmpty()&&previous["error"].toString().startsWith("方案校验未通过"))
                feedback=previous["error"].toString();
            const auto priorFeedback=previous["planFeedback"].toString();
            if(feedback.isEmpty())feedback=priorFeedback;
            else if(!priorFeedback.isEmpty()&&!feedback.contains(priorFeedback))feedback+=QStringLiteral("。此前校验：")+priorFeedback.left(150);
            retryBinding={{"version",1},{"projectId",s},{"messageId",id},{"sourceJobId",previous["id"]},
                {"sourceMessageId",previousOwner["id"]},{"promptHash",ScopeEvidence::promptHash(original)},
                {"snapshotHash",snapshotHash},{"revision",snapshot["revision"]},{"styleHash",RetryBinding::styleHash(previousStyle)},
                {"feedback",ManagerContext::safeText(feedback,400)}};
            if(filmContinuation)retryBinding["relation"]="film_continue";
            if(!studied.isEmpty())retryBinding["studiedSources"]=studied;
            prompt=original; // effective owner-authorized retry; raw input is separately persisted
        }
        QJsonObject msg{{"id", id},
                        {"role", "user"},
                        {"text", prompt},
                        {"status", outstanding ? "queued" : "pending"},
                        {"attachments", linked},
                        {"styleId", retryStyle},
                        {"skillId", retrySkill},
                        {"connectionId", connection},
                        {"requestedModel", chatModel(connection, management)},
                        {"createdAt", nowISO()},
                        {"playheadMs", selectedPlayhead},
                        {"selectedClipId", selectedId},
                        {"selectedClipIds", QJsonArray::fromStringList(selectedIds)}};
        if(!retryBinding.isEmpty()){
            msg["rawUserText"]=rawText;msg["retryBinding"]=retryBinding;
        }
        if(!management){
            const auto bound=switched?route:ProjectRoute::resolve(prompt,s,db.list("projects"));
            if(bound.state==ProjectRoute::State::Clarify||bound.target!=s){clarifyProject();return;}
            msg["ownerProjectRoute"]=ProjectRoute::certificate(bound,origin,id,switched?submitted:prompt,db.get("documents",s));
            if(switched)msg["projectRouteRawText"]=submitted;
        }
        const auto projectIntent=LocalProjectIntent::parse(prompt);
        // A bare retry may establish a different effective owner text;
        // otherwise reuse the same current utterance stance from before
        // dedicated role claims.
        const auto locatorTurn=prompt==initialEffective?initialStance:TurnExecutionContract::inspect(prompt);
        // Freeze the shared turn disposition before choosing any generic
        // typed/legacy/creative path. Exact routes still independently
        // prove their operations but cannot consume an actual read/hold.
        const bool sharedTurn=!selectedRead&&ClauseCertificate::ownerArbitrationEnabled()&&!management&&s!="home"&&!projectIntent.matched&&
            linked.isEmpty()&&retryBinding.isEmpty()&&credentials.isEmpty()&&explicitPaths(prompt).isEmpty()&&
            !requestsOtherMedia(prompt)&&!projectStyleRequest(prompt)&&!ProviderRequest::privateText(prompt)&&
            !ProviderWholeScope::foreignActiveSource(prompt);
        if(sharedTurn){
            const auto turn=TurnExecutionContract::freeze(prompt,db.get("documents",s),id);
            if(!turn.isEmpty())msg["turnExecutionContract"]=turn;
        }
        const bool sharedWriteBarrier=sharedTurn&&OwnerTurnRouting::blocksTimelineClaim(prompt,locatorTurn);

        const bool delegatedClaim=delegatedPreclaim||(ProviderWholeScope::delegatedRouteEnabled()&&bool(ProviderWholeScope::delegatedPurpose(prompt)));
        const bool reservedSemantic=!selectedRead&&(delegatedClaim||semanticPreclaim||(RecognizedCreativeOwner::enabled()&&ProviderWholeScope::recognizedSemanticAttempt(prompt)));
        if(reservedSemantic&&(sharedWriteBarrier||management||projectIntent.matched||s=="home"||
           connection=="local"||db.get("connections",connection).value("kind")!="api"||
           !ProviderWholeScope::recognizedWholeDraft(db.get("documents",s)))){
            clarifyProject(QStringLiteral("请明确当前空草稿及素材范围。"));return;
        }
        const bool occurrenceClaim=!selectedRead&&!reservedSemantic&&!sharedWriteBarrier&&OccurrenceOwner::enabled()&&OccurrenceOwner::attempt(prompt);
        // A claimed current timeline-interval occurrence never falls back
        // to a generic or model planner if its owner/placement cannot bind.
        const bool occurrenceContext=!occurrenceClaim||(!management&&!projectIntent.matched&&s!="home"&&
            origin==s&&!switched&&!outstanding&&current.value("id")==s&&linked.isEmpty()&&credentials.isEmpty()&&
            retryBinding.isEmpty()&&explicitPaths(prompt).isEmpty()&&!requestsOtherMedia(prompt)&&
            !projectStyleRequest(prompt)&&!ProviderRequest::privateText(prompt)&&!ProviderWholeScope::foreignActiveSource(prompt));
        if(occurrenceClaim&&!occurrenceContext){
            clarifyProject(QStringLiteral("请在当前项目指定主轨片段。"));return;
        }
        const bool typedReadShape=RecognizedMaterialReadHost::parse(prompt).matched;
        const bool legacyReadShape=CurrentTimelineEvidence::parse(prompt).matched;
        const bool recognizedRead=!reservedSemantic&&RecognizedMaterialReadHost::enabled()&&typedReadShape;
        if((recognizedRead||selectedRead)&&(management||projectIntent.matched||occurrenceClaim||s=="home")){

            clarifyProject(QStringLiteral("请在当前项目指定素材。"));return;
        }
        if(!reservedSemantic&&!occurrenceClaim&&(recognizedRead||(CurrentTimelineEvidence::enabled()&&legacyReadShape))&&!management&&!projectIntent.matched){
            if(db.get("paused",s).value("value").toBool()){
                clarifyProject(QStringLiteral("队列已暂停，请先继续。"));return;
            }
            if(switched||outstanding||origin!=s||current.value("id")!=s||!linked.isEmpty()||!credentials.isEmpty()||!retryBinding.isEmpty()){
                clarifyProject(QStringLiteral("请在当前项目选择唯一片段。"));return;
            }
            const auto snapshot=db.get("documents",s);const auto jid=newId();
            auto ids=selectedIds;if(ids.isEmpty()&&!selectedId.isEmpty())ids.append(selectedId);
            const auto cert=recognizedRead?RecognizedMaterialReadHost::certificate(snapshot,id,prompt,ids):CurrentTimelineEvidence::certificate(snapshot,id,prompt,ids);
            auto dialogue=TurnExecutionContract::freeze(prompt,snapshot,id);
            if(selectedRead&&(cert.isEmpty()||!QStringList{"read","source_read"}.contains(dialogue.value("kind").toString()))){
                clarifyProject(QStringLiteral("请明确本批素材和时间。"));return;
            }
            msg["currentTimelineEvidenceAtSend"]=cert;msg["turnExecutionContract"]=dialogue;msg["status"]="running";
            QJsonObject job{{"id",jid},{"scope",s},{"projectId",s},{"messageId",id},{"prompt",prompt},
                {"ownerProjectRoute",msg.value("ownerProjectRoute")},{"currentTimelineEvidenceAtSend",cert},{"turnExecutionContract",dialogue},
                {"status","queued"},{"stage","current_timeline_evidence"},{"phase","核对原片"},{"connectionId",connection},
                {"requestedModel",msg.value("requestedModel")},{"name",snapshot.value("name")},{"createdAt",nowISO()},
                {"commands",QJsonArray{}},{"index",0},{"requiresTimelineEdit",false},{"wantsExport",false},{"sourceStudy",false}};
            if(recognizedRead){msg["recognizedMaterialReadAtSend"]=cert;job["recognizedMaterialReadAtSend"]=cert;}
            db.transaction([&]{recordMessage(s,msg);db.put("jobs",jid,job);db.put("jobHeads",jid,jobSummary(job));db.erase("draftText",s);});
            pendingDrafts.remove(s);accepted=true;emit conversationChanged();emit jobsChanged();
            QTimer::singleShot(0,this,[this]{safe([&]{pump();});});return;
        }
        // Fully consumed, disjoint existing-row owner clauses have an
        // independent local exact compiler. No model or opaque ID round
        // trip is required to exercise these deterministic native edits.
        const bool standardCompoundClaim=!reservedSemantic&&LegacyCompound::standardAvailable()&&!management&&!projectIntent.matched&&
            LegacyCompound::standardAttempt(prompt);
        if(!reservedSemantic&&!sharedWriteBarrier&&(LegacyCompound::enabled()||standardCompoundClaim)&&!management&&!projectIntent.matched&&s!="home"&&
           origin==s&&!switched&&!outstanding&&current.value("id")==s&&linked.isEmpty()&&credentials.isEmpty()&&
           retryBinding.isEmpty()&&explicitPaths(prompt).isEmpty()&&!requestsOtherMedia(prompt)&&
           !projectStyleRequest(prompt)&&!ProviderRequest::privateText(prompt)&&!ProviderWholeScope::foreignActiveSource(prompt)){
            const auto snapshot=db.get("documents",s);
            const auto clauses=ClauseCertificate::classify(prompt);
            QJsonObject compound;
            if(clauses.complete&&snapshot.value("clips").toArray().size()<=512&&
               QJsonDocument(snapshot).toJson(QJsonDocument::Compact).size()<=2*1024*1024){
                if(occurrenceClaim)compound=OccurrenceOwner::compile(snapshot,prompt,id);
                else if(clauses.spans.size()>=2&&(!standardCompoundClaim||LegacyCompound::standardSpeech(prompt)))
                    compound=LegacyCompound::compile(snapshot,prompt,id);
            }
            if(occurrenceClaim&&compound.isEmpty()){
                const auto syntax=OccurrenceOwner::parse(prompt);
                if(OccurrenceOwner::rippleEnabled()){
                    if(!syntax.valid){clarifyProject(QStringLiteral("请明确裁剪及主轨移动量。"));return;}
                    if(syntax.placement==OccurrenceEditPrep::Placement::RippleFollowingPrimary){
                        clarifyProject(QStringLiteral("请核对后续主轨及同步。"));return;
                    }
                }
                clarifyProject(syntax.valid?QStringLiteral("请指定完整且唯一的主轨时间区间。"):
                    QStringLiteral("请明确主轨区间、裁剪端、时长及固定起点。"));return;
            }
            if(standardCompoundClaim&&(occurrenceClaim||!QStringList{"","plain","none","auto"}.contains(retryStyle)||
               !mentionedStyleId(prompt).isEmpty()||compound.isEmpty())){
                clarifyProject(QStringLiteral("请明确各片段及修改范围。"));return;
            }
            if(!compound.isEmpty()){
                const auto jid=newId(),key=QStringLiteral("compound/")+jid;
                const auto marker=standardCompoundClaim?LegacyCompoundCommit::standardMarker(msg,compound,jid):QJsonObject{};
                if(standardCompoundClaim&&marker.isEmpty()){
                    clarifyProject(QStringLiteral("当前片段待核对。"));return;
                }
                if(standardCompoundClaim)msg[LegacyCompoundCommit::standardKey]=marker;
                msg[LegacyCompoundCommit::grantKey]=compound;msg["status"]="running";
                QJsonObject job{{"id",jid},{"scope",s},{"projectId",s},{"messageId",id},{"prompt",prompt},
                    {"ownerProjectRoute",msg.value("ownerProjectRoute")},{LegacyCompoundCommit::grantKey,compound},
                    {"status","queued"},{"stage","compound_prepare"},{"phase","等待处理"},{"connectionId",connection},
                    {"requestedModel",msg.value("requestedModel")},{"name",snapshot.value("name")},{"createdAt",nowISO()},
                    {"commands",QJsonArray{}},{"index",0},{"requiresTimelineEdit",true},{"wantsExport",false},
                    {"sourceStudy",false},{"sceneNarration",false},{"autoName",false},{"adviceOnly",false},
                    {"verifiedEditing",false},{"authorityMode",standardCompoundClaim?QStringLiteral("standard_local_exact_compound"):
                         occurrenceClaim?OccurrenceOwner::mode(compound):QStringLiteral("local_exact_compound")}};
                if(standardCompoundClaim)job[LegacyCompoundCommit::standardKey]=marker;
                const auto monitor=std::make_shared<ProposalSourceProof::Monitor>(standardCompoundClaim?ScopeEvidence::snapshotHash(marker):QString{});
                db.transaction([&]{
                    require(db.get("documents",s)==snapshot&&db.get("jobs",jid).isEmpty()&&
                        db.get("chat/"+s,id).isEmpty(),"草稿已变化。");
                    recordMessage(s,msg);db.put("jobs",jid,job);db.put("jobHeads",jid,jobSummary(job));db.erase("draftText",s);
                });
                pendingProposalProofs.insert(key,monitor);
                pendingDrafts.remove(s);accepted=true;emit conversationChanged();emit jobsChanged();
                QTimer::singleShot(0,this,[this]{safe([&]{pump();});});return;
            }
        }
        if(standardCompoundClaim){clarifyProject(QStringLiteral("请在当前项目明确各片段。"));return;}
        if(occurrenceClaim){clarifyProject(QStringLiteral("请重新指定当前主轨片段。"));return;}
        // Independently opted-in recognized-source whole visual creation.
        // A dedicated direct job avoids heuristic/typed routing entirely:
        // those routes may otherwise discard the fully parsed whole scope
        // or fall through to a generic provider request with private state.
        if(!sharedWriteBarrier&&!management&&!projectIntent.matched&&s!="home"&&
           connection!="local"&&db.get("connections",connection).value("kind")!="local"&&
           (ProviderWholeScope::recognizedWholeAttempt(prompt)||
            reservedSemantic)){
            const auto snapshot=db.get("documents",s);
            // Do not alter native finite edits, recuts or nonempty draft
            // semantics. This route starts a genuinely empty timeline only.
            if(snapshot.value("clips").isArray()&&snapshot.value("clips").toArray().isEmpty()){
                const auto question=[&](QString why){clarifyProject(why);};
                if(switched||outstanding||origin!=s||current.value("id")!=s||!linked.isEmpty()||
                   !credentials.isEmpty()||!retryBinding.isEmpty()||!selectedId.isEmpty()||!selectedIds.isEmpty()||
                   !explicitPaths(prompt).isEmpty()||requestsOtherMedia(prompt)||ProviderRequest::privateText(prompt)||
                   SourceUnderstandingPlanProof::privatePrompt(prompt,snapshot)||
                   !QStringList{"","plain","none","auto"}.contains(retryStyle)||!mentionedStyleId(prompt).isEmpty()){
                    question("请明确当前素材和画面目标。");return;
                }
                const bool semantic=reservedSemantic;
                if(semantic){
                    const auto route=SourceUnderstandingPlanProof::route(db.get("connections",connection),msg.value("requestedModel").toString());
                    const auto marker=delegatedClaim?RecognizedCreativeOwner::compileDelegated(msg,snapshot,SourceUnderstandingCatalog::hash(route)):
                        RecognizedCreativeOwner::compile(msg,snapshot,SourceUnderstandingCatalog::hash(route));
                    if(route.isEmpty()||marker.isEmpty()){question("请明确选材顺序及限制。");return;}
                    msg["recognizedCreativeOwner"]=marker;
                }else{
                    const auto marker=ProviderWholeScope::recognizedWholeMarker(msg,snapshot);
                    if(marker.isEmpty()){question("请明确整片画面及限制。");return;}
                    msg["recognizedWholeVisualAtSend"]=marker;
                }
                const auto whole=ProviderWholeScope::freeze(db,s,msg,snapshot);
                const auto planner=SourceUnderstandingPlanProof::ownerCertificate(msg,whole,db.get("connections",connection),
                    msg.value("requestedModel").toString());
                // All compatible current authorized sources must be valid.
                // Recognition/actual held bytes are rechecked asynchronously
                // by the existing sealed planner, never synthesized here.
                if(whole.isEmpty()||planner.isEmpty()){
                    question("请确认现有视频素材。");return;
                }
                const auto jid=newId();
                QJsonObject delegatedConfig;
                if(delegatedClaim){
                    try{delegatedConfig=connectionConfig(connection);}
                    catch(...){question("请重新核对当前模型连接。");return;}
                    if(delegatedConfig.isEmpty()){question("请重新核对当前模型连接。");return;}
                }
                msg["providerWholeScopeAtSend"]=whole;msg["sourceUnderstandingPlanAtSend"]=planner;
                msg["status"]="running";
                QJsonObject job{{"id",jid},{"scope",s},{"projectId",s},{"messageId",id},{"prompt",prompt},
                    {"ownerProjectRoute",msg.value("ownerProjectRoute")},{"providerWholeScopeAtSend",whole},
                    {"sourceUnderstandingPlanAtSend",planner},{"emptyCreativeV2Required",true},
                    {"status","queued"},{"stage","plan"},{"phase","等待处理"},{"connectionId",connection},
                    {"requestedModel",msg.value("requestedModel")},{"name",snapshot.value("name")},{"createdAt",nowISO()},
                    {"commands",QJsonArray{}},{"index",0},{"requiresTimelineEdit",true},{"wantsExport",false},
                    {"sourceStudy",false},{"sceneNarration",false},{"autoName",false},{"adviceOnly",false},{"verifiedEditing",false}};
                if(semantic)job["recognizedCreativeOwner"]=msg.value("recognizedCreativeOwner");
                db.transaction([&]{recordMessage(s,msg);db.put("jobs",jid,job);db.put("jobHeads",jid,jobSummary(job));db.erase("draftText",s);});
                if(delegatedClaim)pendingProposalProofs.insert("delegated-owner/"+jid,
                    std::make_shared<ProposalSourceProof::Monitor>(ScopeEvidence::snapshotHash(msg.value("recognizedCreativeOwner").toObject()),s,connection,msg.value("requestedModel").toString(),delegatedConfig));
                pendingDrafts.remove(s);accepted=true;emit conversationChanged();emit jobsChanged();
                QTimer::singleShot(0,this,[this]{safe([&]{pump();});});return;
            }
        }
        if(!sharedWriteBarrier&&FiniteTiming::enabled()&&!management&&!projectIntent.matched){
            const auto snapshot=db.get("documents",s);const auto parsed=FiniteTiming::parse(prompt,snapshot);
            if(parsed.status!=FiniteTiming::Status::NotHandled){
                if(connection!="local"||switched||outstanding||origin!=s||current.value("id")!=s||!linked.isEmpty()||!credentials.isEmpty()||!retryBinding.isEmpty()||!QStringList{"","none","auto"}.contains(retryStyle)||!mentionedStyleId(prompt).isEmpty()){
                    clarifyProject(QStringLiteral("请在当前项目本机指定片段。"));return;
                }
                const auto jid=newId();auto certificate=FiniteTiming::freeze(this,msg,snapshot,jid,epochs.value(jid));
                if(certificate.isEmpty())certificate={{"version",1},{"state","unbound"}};
                msg["finiteTimingAtSend"]=certificate;msg["status"]="running";
                QJsonObject job{{"id",jid},{"scope",s},{"projectId",s},{"messageId",id},{"prompt",prompt},
                    {"ownerProjectRoute",msg.value("ownerProjectRoute")},{"finiteTimingAtSend",certificate},
                    {"status","queued"},{"stage","finite_timing_prepare"},{"phase","等待处理"},{"connectionId","local"},
                    {"name",snapshot.value("name")},{"createdAt",nowISO()},{"commands",QJsonArray{}},{"index",0},
                    {"attachments",QJsonArray{}},{"sourcePaths",QJsonArray{}},{"guides",QJsonArray{}},{"handling",QJsonArray{}},
                    {"requiresTimelineEdit",true},{"sourceStudy",false},{"sceneNarration",false},{"wantsExport",false},
                    {"autoName",false},{"adviceOnly",false},{"verifiedEditing",false},{"singleTargetOutcome",1}};
                db.transaction([&]{recordMessage(s,msg);db.put("jobs",jid,job);db.put("jobHeads",jid,without(jobSummary(job),{"finiteTimingAtSend"}));db.erase("draftText",s);});
                pendingDrafts.remove(s);accepted=true;emit conversationChanged();emit jobsChanged();
                QTimer::singleShot(0,this,[this]{safe([&]{pump();});});return;
            }
        }
        if(!sharedWriteBarrier&&FiniteArtifact::enabled()&&!management&&!projectIntent.matched){
            const auto snapshot=db.get("documents",s);const auto parsed=FiniteArtifact::parse(prompt,snapshot);
            if(parsed.status!=FiniteArtifact::Status::NotHandled){
                if(connection!="local"||switched||outstanding||origin!=s||current.value("id")!=s||
                   !linked.isEmpty()||!credentials.isEmpty()||!retryBinding.isEmpty()||
                   !QStringList{"","none","auto"}.contains(retryStyle)||!mentionedStyleId(prompt).isEmpty()){
                    clarifyProject(QStringLiteral("请在当前项目本机添加。"));return;
                }
                const auto jid=newId();auto certificate=FiniteArtifact::freeze(this,msg,snapshot,jid,epochs.value(jid));
                if(certificate.isEmpty())certificate={{"version",1},{"state","unbound"}};
                msg["finiteArtifactAtSend"]=certificate;msg["status"]="running";
                QJsonObject job{{"id",jid},{"scope",s},{"projectId",s},{"messageId",id},{"prompt",prompt},
                    {"ownerProjectRoute",msg.value("ownerProjectRoute")},{"finiteArtifactAtSend",certificate},
                    {"status","queued"},{"stage","finite_artifact_prepare"},{"phase","等待处理"},{"connectionId","local"},
                    {"name",snapshot.value("name")},{"createdAt",nowISO()},{"commands",QJsonArray{}},{"index",0},
                    {"attachments",QJsonArray{}},{"sourcePaths",QJsonArray{}},{"guides",QJsonArray{}},{"handling",QJsonArray{}},
                    {"requiresTimelineEdit",true},{"sourceStudy",false},{"sceneNarration",false},{"wantsExport",false},
                    {"autoName",false},{"adviceOnly",false},{"verifiedEditing",false},{"singleTargetOutcome",1}};
                // Direct local job: bypass all generic planner/analysis,
                // derived additions, auto title and memory.
                db.transaction([&]{recordMessage(s,msg);db.put("jobs",jid,job);db.put("jobHeads",jid,jobSummary(job));db.erase("draftText",s);});
                pendingDrafts.remove(s);accepted=true;emit conversationChanged();emit jobsChanged();
                QTimer::singleShot(0,this,[this]{safe([&]{pump();});});return;
            }
        }
        if (!management && projectIntent.matched && db.get("connections",connection)["kind"]=="local") {
            require(linked.isEmpty(), QStringLiteral("项目操作请勿附加素材"));
            // Pin authority while accepting the *user message*, before the async dispatcher or any queuing.
            QJsonArray live,trash;
            for (const auto &r:db.list("projects")) {
                if (r.toObject()["trashedAt"].toString().isEmpty()) live.append(r); else trash.append(r);
            }
            const auto origin=db.get("documents",s);
            const auto expected=LocalProjectIntent::resolve(projectIntent,origin,live,trash);
            QJsonObject binding{{"version",1},{"messageId",id},{"scope",s},{"connectionId",connection},
                                {"originRevision",origin["revision"]},{"command",expected}};
            if (!expected.isEmpty())
                binding["targetRevision"]=expected["projectId"]==s ? origin.value("revision") :
                    db.get("documents",expected["projectId"].toString()).value("revision");
            msg["localProjectAtSend"]=binding; // An empty command is a durable abstention.
        }
        QJsonObject typedBasis,creativeBasis;
        // Owner locator authority is frozen only after project routing. A
        // numeral-like visible name cannot be guessed by a later planner.
        const auto ownerLocator=OwnerLocator::inspect(prompt);
        const bool readOwnsLocator=locatorTurn.kind==TurnExecutionContract::Kind::Read||
            locatorTurn.kind==TurnExecutionContract::Kind::SourceRead||locatorTurn.kind==TurnExecutionContract::Kind::Hold;
        // A proven no-write owner turn has its own scope certificate. Do not
        // let a writer-only suffix grammar reject or authorize that read.
        const bool writerLocator=!readOwnsLocator;
        const bool locatorScope=s!="home"&&!management&&!projectIntent.matched;
        bool locatorRefusal=false,literalFinite=false;
        QJsonObject locatorCertificate;
        if(locatorScope&&ownerLocator.hasLiteral){
            const auto snapshot=db.get("documents",s);
            locatorRefusal=!ownerLocator.complete||ownerLocator.literals.isEmpty();
            QJsonArray targets;
            for(const auto&l:ownerLocator.literals){
                const auto resolved=OwnerLocator::resolveVisible(snapshot,l);
                if(!resolved.valid()){locatorRefusal=true;continue;}
                targets.append(QJsonObject{{"targetId",resolved.id},{"assetId",resolved.assetId},{"role",l.role},
                    {"labelHash",ScopeEvidence::promptHash(l.label)},{"rowHash",ScopeEvidence::snapshotHash(resolved.row)},
                    {"labelSource",resolved.labelSource},{"protected",l.protectedTarget}});
            }
            const auto speech=ClauseCertificate::classify(OwnerLocator::mask(prompt,ownerLocator));
            bool query=false,edit=false;for(const auto&span:speech.spans){query|=span.act==ClauseCertificate::Act::QueryNow;edit|=span.act==ClauseCertificate::Act::EditNow;}
            literalFinite=writerLocator&&(locatorRefusal||(ownerLocator.hasLiteral&&!(speech.complete&&query&&!edit)));
            locatorCertificate=QJsonObject{{"version",1},{"projectId",s},{"revision",snapshot["revision"]},
                {"ownerHash",ScopeEvidence::promptHash(prompt)},{"state",locatorRefusal?"unresolved":"resolved"},{"targets",targets}};
            msg["ownerLocator"]=locatorCertificate;
        }
        const auto legacySyntax=LegacyGrammar::parse(prompt);
        const bool localVoiceGain=locatorScope&&!selectedRead&&!readOwnsLocator&&!sharedWriteBarrier&&
            SelectedVoiceGain::shape(legacySyntax)&&db.get("connections",connection).value("kind")=="api";
        const auto declineVoiceGain=[&](const QString &reason){
            Diagnostics::record("edit.selected_voice_gain",{{"messageId",Diagnostics::id(id)},{"status","refused"},
                                {"reason","selection_or_scope_unavailable"}},Diagnostics::Level::Warning);
            clarifyProject(reason,true);
        };
        if(localVoiceGain&&(switched||origin!=s||current.value("id")!=s||outstanding||!linked.isEmpty()||
           !credentials.isEmpty()||!retryBinding.isEmpty()||db.get("paused",s).value("value").toBool()||
           !SelectedVoiceGain::onlyVoice(db.get("documents",s),selectedId,selectedIds))){
            declineVoiceGain(QStringLiteral("请在当前项目选择一段配音。"));return;
        }
        const bool directionalIntent=locatorScope&&locatorTurn.directionalShorten;
        // Original-source unity has a distinct native proof. Do not let
        // an enabled generic typed multiplier reinterpret that base.
        if(writerLocator&&legacySyntax.valid&&legacySyntax.originalNominalGain)literalFinite=true;
        const bool neutralContextOnly=s!="home"&&!management&&!projectIntent.matched&&
            LegacyGrammar::contextOnly(prompt)!=LegacyGrammar::ContextAssertion::None;
        const bool priorDirection=directionalIntent&&ClauseCertificate::priorDirectionalShortenSpeech(prompt);
        const bool exactRequired=!sharedWriteBarrier&&!priorDirection&&(literalFinite||neutralContextOnly||legacySyntax.valid||LegacyGrammar::candidate(prompt));
        const auto finiteRoute=TypedIntent::finiteRoute(prompt);
        const bool ownerArbitration=TypedIntent::ownerRouteEnabled()&&s!="home"&&finiteRoute!=TypedIntent::FiniteRoute::Legacy;
        const bool readRoute=ownerArbitration&&finiteRoute==TypedIntent::FiniteRoute::ReadOnly;
        const bool wholeRoute=ownerArbitration&&finiteRoute==TypedIntent::FiniteRoute::WholeCandidate;
        const bool finiteOnly=s!="home"&&(finiteRoute==TypedIntent::FiniteRoute::Edit||finiteRoute==TypedIntent::FiniteRoute::NoWrite||
            finiteRoute==TypedIntent::FiniteRoute::Clarify);
        bool wholeCreative=false;
        const bool inlineBin=containsAny(prompt,{"素材库","从素材里","挑素材","选材"})&&
            !containsAny(prompt,{"文件夹","素材目录","本地目录"});
        if(!directionalIntent&&!literalFinite&&!neutralContextOnly&&!legacySyntax.valid&&!finiteOnly&&s!="home"&&!management&&!projectIntent.matched&&linked.isEmpty()&&credentials.isEmpty()&&
           explicitPaths(prompt).isEmpty()&&(!requestsOtherMedia(prompt)||inlineBin)&&!projectStyleRequest(prompt)&&ManagerContext::explicitMemory(prompt).isEmpty()&&
           (EditPlan::montage(prompt)||(CreativeAuthority::enabled()&&CreativeAuthority::potentialWholeFilm(prompt))||requestsTimelineRebuild(prompt)||(current.value("id")==s&&
                (requestsFilmStudy(prompt,current)||(CreativeAuthority::enabled()&&
                    CreativeAuthority::studyOnlyEligible(prompt,current,!selectedId.isEmpty()||!selectedIds.isEmpty())))))){
            const auto snapshot=db.get("documents",s);
            const bool clear=requestsTimelineRebuild(prompt);
            const bool oldFilm=requestsFilmStudy(prompt,snapshot)||clear;
            wholeCreative=(oldFilm||CreativeAuthority::enabled())&&(!ownerArbitration||wholeRoute)&&
                (!wholeRoute||(CreativeAuthority::enabled()&&CreativeAuthority::ownerWholeCertified(prompt,snapshot)))&&
                CreativeAuthority::qualifies(prompt,snapshot,oldFilm,clear);
            if(CreativeAuthority::enabled()){
                const bool studyOnly=!wholeCreative&&(!ownerArbitration||(readRoute&&ObservationNeed::strict()&&ObservationNeed::hasSource(prompt)))&&
                    CreativeAuthority::studyOnlyEligible(prompt,snapshot,!selectedId.isEmpty()||!selectedIds.isEmpty());
                if(wholeCreative||studyOnly){
                    QJsonObject readScope;
                    if(studyOnly&&ReadEvidence::enabled()&&TypedIntent::readOnlyRequest(prompt)){
                        auto selectedForRead=QJsonArray::fromStringList(selectedIds);
                        if(selectedForRead.isEmpty()&&!selectedId.isEmpty())selectedForRead.append(selectedId);
                        readScope=ReadEvidence::scope(prompt,snapshot,selectedForRead,selectedPlayhead);
                    }
                    creativeBasis=CreativeAuthority::freeze(prompt,snapshot,id,clear,studyOnly,readScope);
                }
            }
        }
        if(!creativeBasis.isEmpty())msg["creativeIntentKey"]=id;
        auto resolvePriorTyped=[&](const QJsonObject&prior,const QJsonObject&snapshot,QJsonObject*proof=nullptr){
            const auto bound=PriorReference::bind(db,prior,snapshot);
            if(proof)*proof=bound;
            return bound.value("targetId").toString();
        };
        const bool structured=!localVoiceGain&&TypedIntent::structuredEnabled()&&connectionConfig(connection)["kind"]=="api";
        const bool metadataQuery=requestsProjectMetadata(QJsonObject{{"prompt",prompt}});
        const bool needsLegacyRoute=(!finiteOnly&&!ownerArbitration&&metadataQuery)||!ManagerContext::explicitMemory(prompt).isEmpty()||projectStyleRequest(prompt).has_value()||!explicitPaths(prompt).isEmpty()||
            (requestsOtherMedia(prompt)&&!inlineBin);
        if(!localVoiceGain&&!directionalIntent&&!literalFinite&&!neutralContextOnly&&!wholeCreative&&creativeBasis.isEmpty()&&(!needsLegacyRoute||ownerArbitration)&&!management&&!projectIntent.matched&&linked.isEmpty()&&credentials.isEmpty()&&
           (finiteOnly||ownerArbitration||TypedIntent::mightHandle(prompt)||(structured&&TypedIntent::mightPropose(prompt)))){
            // The visible large-document cap can only produce a refusal, so
            // it does not need an additional full synchronous SQLite read.
            // Every write-capable basis still binds the real persisted doc.
            const auto snapshot=current.value("id")==s&&TypedIntent::exceedsClipCap(current)?current:db.get("documents",s);
            QString priorTarget;QJsonObject typedPriorProof;
            if(!outstanding&&!TypedIntent::exceedsClipCap(snapshot)&&TypedIntent::needsPriorTarget(prompt)){
                // A fresh request for an explicitly named *edited* object
                // can skip completed, zero-write, target-free answers only.
                // "It/that clip" and every failed, pending or target-changing
                // turn still stop at the immediately preceding owner turn.
                const auto recent=db.latestMessages(s,24);
                const bool edited=TypedIntent::explicitEditedReference(prompt);
                for(qsizetype i=recent.size();i>0;--i){
                    const auto owner=recent.at(i-1).toObject();if(owner["role"]!="user")continue;
                    const auto priorJobs=db.jobsForMessages({owner["id"].toString()});
                    if(priorJobs.size()!=1)break;
                    const auto job=db.get("jobs",priorJobs.first().toObject()["id"].toString());
                    if(job["scope"]!=s||job["projectId"]!=s||job["messageId"]!=owner["id"])break;
                    priorTarget=resolvePriorTyped(job,snapshot,&typedPriorProof);
                    if(!priorTarget.isEmpty())break;
                    if(edited&&LocalConversationHistory::targetFreeSummary(db,s,owner,job))continue;
                    const auto request=ScopeEvidence::inspect(job["prompt"].toString(),true);
                    if(!edited||job["status"]!="completed"||job["stage"]!="dialogue_answer"||!job["typedReadOnlyAnswer"].toBool()||
                       job["savedTimelineEdit"].toBool()||job["outcomePartial"].toBool()||!job["commands"].toArray().isEmpty()||
                       !job["analysis"].toArray().isEmpty()||request.scoped||request.currentObject||request.historical||request.existingCaption)break;
                }
            }
            auto selectedForIntent=QJsonArray::fromStringList(selectedIds);
            if(finiteOnly&&selectedForIntent.isEmpty()&&!selectedId.isEmpty())selectedForIntent.append(selectedId);
            typedBasis=TypedIntent::freeze(prompt,snapshot,id,selectedForIntent,selectedPlayhead,priorTarget,structured);
            if(!typedPriorProof.isEmpty()&&!typedBasis.isEmpty()){
                typedBasis["requiresTypedPriorProof"]=true;typedBasis["typedPriorProof"]=typedPriorProof;
            }
        }
        // A newly introduced experimental compiler must not hide a
        // complete independently provable native operation behind an
        // unbound proposal. Keep an actual typed bound proof first; only
        // an exact complete legacy edge/cut proof can take over an
        // unbound finite owner edit, never a genuine read/hold/whole.
        const auto currentSpeech=ownerArbitration?ClauseCertificate::classify(prompt):ClauseCertificate::Turn{};
        const bool mayExact=ownerArbitration&&
            (finiteRoute==TypedIntent::FiniteRoute::Edit||finiteRoute==TypedIntent::FiniteRoute::Clarify)&&
            QStringList{"clarify","proposal_unbound"}.contains(typedBasis.value("state").toString())&&
            typedBasis.value("ownerRouteMode")!="query_only"&&!needsLegacyRoute&&!metadataQuery&&linked.isEmpty()&&retryBinding.isEmpty()&&
            currentSpeech.complete&&std::none_of(currentSpeech.spans.cbegin(),currentSpeech.spans.cend(),[&](const auto &span){
                using A=ClauseCertificate::Act;
                return span.act==A::QueryNow||span.act==A::GlobalHold||span.act==A::Deferred||
                    OwnerRoute::wholeForm(ClauseCertificate::masked(prompt,span));
            })&&legacySyntax.valid;
        if(!management&&!projectIntent.matched&&(typedBasis.isEmpty()||mayExact)&&creativeBasis.isEmpty()&&credentials.isEmpty()){
            // The user message owns the precise existing-object scope, not a
            // later planner response or a newly reordered timeline.
            const auto request=ScopeEvidence::inspect(prompt,true);
            const bool finiteScope=s!="home"&&(literalFinite||neutralContextOnly||legacySyntax.valid||
                (exactRequired&&!request.readOnly&&!request.explicitNew));
            if(finiteScope||(request.scoped&&!request.explicitNew&&!request.readOnly)){
                const auto snapshot=db.get("documents",s);
                auto binding=ScopeEvidence::bind(s,id,prompt,snapshot);
                if(!locatorCertificate.isEmpty())binding["ownerLocator"]=locatorCertificate;
                if(locatorRefusal&&writerLocator)binding["ownerLocatorRefusal"]=true;
                QString referenced,referenceKind;
                const bool historical=priorDirection||(legacySyntax.valid?legacySyntax.reference==LegacyGrammar::Reference::History:request.historical);
                const bool selectedReference=legacySyntax.valid?legacySyntax.reference==LegacyGrammar::Reference::Selection:request.currentObject;
                // A prior receipt provides a locator, never operation
                // authority or an older gain value. Resolve it from the
                // actual previous owner and present stable row once.
                bool uncertainPrevious=false;
                QString verifiedPriorAction;QJsonObject verifiedPriorProof,verifiedTypedPriorProof;
                auto verifiedPrevious=[&]()->QString{
                    verifiedPriorAction.clear();verifiedPriorProof={};verifiedTypedPriorProof={};
                    if(outstanding)return {};
                    QJsonObject lastUser;
                    const auto recent=db.latestMessages(s,24);
                    for(qsizetype k=recent.size();k>0;--k){
                        const auto row=recent.at(k-1).toObject();
                        if(row["role"]!="user")continue;
                        if(legacySyntax.valid&&historical&&!legacySyntax.bareReference&&
                           legacySyntax.target.prior!=LegacyGrammar::PriorAction::None){
                            const auto h=db.jobsForMessages({row["id"].toString()});
                            if(h.size()==1&&LocalConversationHistory::targetFreeSummary(db,s,row,
                                db.get("jobs",h.first().toObject()["id"].toString())))continue;
                        }
                        lastUser=row;break;
                    }
                    const auto priorJobs=db.jobsForMessages({lastUser["id"].toString()});
                    if(lastUser.isEmpty()||priorJobs.size()!=1)return {};
                    const auto prior=db.get("jobs",priorJobs.first().toObject()["id"].toString());
                    if(prior["projectId"]!=s||prior["scope"]!=s||prior["messageId"]!=lastUser["id"])return {};
                    if(prior["status"]!="completed"){
                        uncertainPrevious=prior["outcomePartial"].toBool()||db.hasRoundEdits(s,prior["id"].toString());
                        return {};
                    }
                    QString target;
                    if(prior.contains("typedIntentKey"))target=resolvePriorTyped(prior,snapshot,&verifiedTypedPriorProof);
                    else {
                        const auto steps=prior["scopeBoundSteps"].toArray();
                        const auto jid=prior["id"].toString();
                        const auto sid=steps.size()==1?steps.first().toObject()["stepId"].toString():QString();
                        if(!jid.isEmpty()&&!sid.isEmpty()){
                            const auto receipt=db.get("scopedWriteReceipts",jid+"/"+sid);
                            if(db.hasSingleActiveAIRoundEdit(s,jid)&&db.applied(jid+"/"+sid))
                                target=LegacyScoped::verifyPrior(prior,lastUser,receipt,snapshot,
                                    db.applied("delta/"+s+"/"+jid+"/"+sid));
                            // Only v2 corroborates an asserted action class.
                            // Every admitted legacy receipt also freezes
                            // its identity for the new operation's CAS.
                            if(!target.isEmpty()){
                                if(receipt.value("version")==2)verifiedPriorAction=steps.first().toObject()["command"].toObject()["type"].toString();
                                verifiedPriorProof={{"jobId",jid},{"turnId",lastUser.value("id")},{"stepId",sid},
                                    {"receiptHash",ScopeEvidence::snapshotHash(receipt)}};
                            }
                        }
                    }
                    const auto row=ScopeEvidence::referenceRow(snapshot,target);
                    if(target.isEmpty()||ScopeEvidence::snapshotHash(row).size()!=64){
                        uncertainPrevious=prior["scopeReferenceAnchor"].isObject()||prior["savedTimelineEdit"].toBool()||
                            db.hasRoundEdits(s,prior["id"].toString());
                        return {};
                    }
                    return target;
                };
                const auto selectionNow=selectedIds.isEmpty()?QStringList{selectedId}:selectedIds;
                const bool hasLiveSelection=!selectedIds.isEmpty()||!selectedId.isEmpty();
                const bool bare=!priorDirection&&legacySyntax.valid&&legacySyntax.bareReference;
                if(historical&&!outstanding){
                    referenced=verifiedPrevious();
                    // "it"/implicit continuation cannot silently jump from
                    // the actual live selection to an earlier edited object.
                    // An explicit temporal prior locator may intentionally
                    // name a different object and still needs its receipt.
                    if(bare&&hasLiveSelection&&(selectionNow.size()!=1||selectionNow.first().isEmpty()||selectionNow.first()!=referenced))
                        referenced.clear();
                    if(!referenced.isEmpty())referenceKind="verified_prior";
                }else if(selectedReference&&!historical){
                    if(selectionNow.size()==1&&!selectionNow.first().isEmpty()){
                        const auto row=ScopeEvidence::referenceRow(snapshot,selectionNow.first());
                        if(!row.isEmpty()){
                            referenced=selectionNow.first();
                            if(bare){
                                const auto prior=verifiedPrevious();
                                if(outstanding||uncertainPrevious||(!prior.isEmpty()&&prior!=referenced))referenced.clear();
                            }
                            if(!referenced.isEmpty())referenceKind="explicit_selection";
                        }
                    }
                }
                if(!referenced.isEmpty()){
                    binding["referenceTarget"]=referenced;
                    binding["referenceRowHash"]=ScopeEvidence::snapshotHash(ScopeEvidence::referenceRow(snapshot,referenced));
                    binding["referenceAssetHash"]=ScopeEvidence::referenceAssetHash(snapshot,ScopeEvidence::referenceRow(snapshot,referenced));
                    binding["referenceKind"]=referenceKind;
                    if(referenceKind=="verified_prior"){
                        if(!verifiedPriorAction.isEmpty())binding["referencePriorAction"]=verifiedPriorAction;
                        if(!verifiedPriorProof.isEmpty())binding["referencePriorProof"]=verifiedPriorProof;
                        if(!verifiedTypedPriorProof.isEmpty())binding["typedPriorProof"]=verifiedTypedPriorProof;
                    }
                }
                // Do not reuse a later planner's guess for exact edge/cut
                // requests. A complete current owner sentence freezes one
                // native command and import metadata identity at send time.
                if(exactRequired){
                    binding["exactLegacyRequired"]=true;
                    if(neutralContextOnly)binding["neutralContextOnly"]=true;
                    const auto exact=LegacyScoped::compile(snapshot,prompt,referenced,binding["referencePriorAction"].toString());
                    const bool withinTypedCap=(!mayExact&&!localVoiceGain)||(!TypedIntent::exceedsClipCap(snapshot)&&
                        QJsonDocument(snapshot).toJson(QJsonDocument::Compact).size()<=2*1024*1024);
                    if(!locatorRefusal&&!exact.isEmpty()&&snapshot["id"]==s&&withinTypedCap&&linked.isEmpty()&&retryBinding.isEmpty()&&explicitPaths(prompt).isEmpty()&&
                        !requestsOtherMedia(prompt)&&!metadataQuery)
                        binding["exactLegacyPlan"]=exact;
                }
                if(!mayExact||binding.value("exactLegacyPlan").isObject()){
                    if(mayExact)typedBasis=QJsonObject{};
                    msg["scopeAtSend"]=binding;
                }
            }
        }
        if(!typedBasis.isEmpty())msg["typedIntentKey"]=id;
        // Certify the current owner's speech act independently of optional
        // writer pilots. A read-only source query uses the existing sealed
        // read path without enabling any isolated creative write permission.
        if(!management&&s!="home"&&!projectIntent.matched&&linked.isEmpty()&&retryBinding.isEmpty()&&credentials.isEmpty()&&
           explicitPaths(prompt).isEmpty()&&!requestsOtherMedia(prompt)&&!projectStyleRequest(prompt)&&
           !ProviderRequest::privateText(prompt)&&!ProviderWholeScope::foreignActiveSource(prompt)){
            const auto snapshot=db.get("documents",s);
            const auto turn=sharedTurn?msg.value("turnExecutionContract").toObject():
                TurnExecutionContract::freeze(prompt,snapshot,id);
            if(!turn.isEmpty())msg["turnExecutionContract"]=turn;
            if(TurnExecutionContract::selectedStyle(turn)){
                // This complete present style brief is not a guessed finite
                // clip or a general whole-library grant. Freeze the actual
                // selected style, including the already used project dimensions.
                typedBasis={};creativeBasis={};msg.remove("typedIntentKey");msg.remove("creativeIntentKey");msg.remove("scopeAtSend");
                if(!retryStyle.isEmpty()&&retryStyle!="none"&&!db.get("styles",retryStyle).isEmpty()){
                    auto frozen=styleConfig(retryStyle);
                    for(const QString &dim:{"writing","pace","voice"}){
                        const auto link=snapshot.value(dim+"StyleId").toString();
                        if(!frozen.isEmpty()&&!link.isEmpty())copyStyleDimension(frozen,styleConfig(link),dim);
                    }
                    if(frozen.value("id")==retryStyle){
                        const auto proof=SelectedStyleComposition::freeze(db,turn,snapshot,frozen);
                        if(!proof.isEmpty()){msg["selectedStyleProof"]=proof;msg["selectedStyleConfig"]=frozen;}
                        else if(ProviderWholeScope::emptyBinStarter(prompt)){
                            // A sole certified import can seed an empty primary timeline.
                            // Keep the selected provider and its model bound to this turn.
                            msg["wholeSelectedStyleConfig"]=frozen;
                            const auto whole=ProviderWholeScope::freeze(db,s,msg,snapshot);
                            Diagnostics::record("style.first_cut", {{"local",connection=="local"},
                                {"result",whole.isEmpty()?"blocked":"bound"},{"reason",whole.isEmpty()?"invalid_scope":"none"}});
                            if(!whole.isEmpty()){
                                msg["providerWholeScopeAtSend"]=whole;
                                msg["selectedStyleConfig"]=frozen;
                            }else msg.remove("wholeSelectedStyleConfig");
                        }
                    }
                }
            }else if(turn.value("kind")=="source_read"){
                auto selected=msg.value("selectedClipIds").toArray();
                if(selected.isEmpty()&&!selectedId.isEmpty())selected.append(selectedId);
                const auto source=SourceScope::freezeRead(turn,prompt,snapshot,selected,selectedPlayhead,connectionConfig(connection).value("kind")=="local");
                msg["sourceScopeCertificate"]=source;
                // Read authority cannot inherit a writer/typed proposal or
                // older broad creative study. All actual sources are scoped.
                typedBasis={};msg.remove("typedIntentKey");msg.remove("scopeAtSend");
                auto readScope=source.value("readScope").toObject();
                if(readScope.isEmpty())readScope={{"version",1},{"strict",true},{"projectId",snapshot.value("id")},
                    {"ranges",QJsonObject{}},{"reason","请明确原片范围。"}};
                creativeBasis=CreativeAuthority::freeze(prompt,snapshot,id,false,true,readScope);
                if(source.isEmpty()||!source.value("reason").toString().isEmpty()||source.value("ranges").toObject().isEmpty()){
                    creativeBasis["state"]="needs_input";
                    creativeBasis["reason"]=source.value("reason").toString("请明确原片范围。");
                }
                msg["creativeIntentKey"]=id;
            }else if(TurnExecutionContract::dialogue(turn)||turn.value("kind")=="clarify"){
                // No source scan for metadata/hypothetical/hold. Keep an
                // independently bound typed read contract when applicable.
                // The new shared speech route uses the existing minimal
                // dialogue projection; no unbound typed identity/plan view.
                if(sharedTurn&&TurnExecutionContract::dialogue(turn)&&
                   QStringList{"proposal_unbound","clarify","finite_no_write"}.contains(typedBasis.value("state").toString())){
                    typedBasis={};msg.remove("typedIntentKey");msg.remove("scopeAtSend");
                }
                if(!creativeBasis.isEmpty()&&creativeBasis.value("studyOnly").toBool()){
                    creativeBasis={};msg.remove("creativeIntentKey");
                }
            }
        }
        // A new explicit bare retry can acquire a new whole-purpose
        // certificate, never inherit the previous proof or native commands.
        // The normal durable RetryBinding is independently checked again
        // before any source observation, plan, execute or verification.
        const auto wholePurpose=ProviderWholeScope::purpose(prompt);
        const bool unsupportedEmptyCreative=ProviderWholeScope::emptyCreativeEnabled()&&s!="home"&&!management&&!projectIntent.matched&&
            linked.isEmpty()&&credentials.isEmpty()&&retryBinding.isEmpty()&&
            !msg.value("scopeAtSend").toObject().value("exactLegacyPlan").isObject()&&
            typedBasis.isEmpty()&&creativeBasis.isEmpty()&&
            db.get("documents",s).value("clips").toArray().isEmpty()&&EmptyCreativeConstraints::unsupported(prompt);
        if(unsupportedEmptyCreative)
            msg["providerWholeClarification"]=QJsonObject{{"version",1},{"projectId",s},{"turnId",id},
                {"ownerHash",ScopeEvidence::promptHash(prompt)},{"emptyCreativeUnsupported",true}};

        const bool explicitWholeStyle=wholePurpose.valid()&&wholePurpose.constraints.value("selectedStyle")==true;
        const bool freshWholeRetry=explicitWholeStyle&&!retryBinding.isEmpty()&&RetryBinding::bare(rawText)&&
            retryBinding.value("projectId")==s&&retryBinding.value("messageId")==id&&
            db.get("jobs",retryBinding.value("sourceJobId").toString()).value("providerWholeScopeAtSend").isObject();
        if(explicitWholeStyle&&(!retryBinding.isEmpty()?freshWholeRetry:true)&&!retryStyle.isEmpty()&&retryStyle!="none"&&retryStyle!="auto"){
            const auto snapshot=db.get("documents",s);
            QJsonObject style;
            if(freshWholeRetry)style=db.get("jobs",retryBinding.value("sourceJobId").toString()).value("style").toObject();
            else{
                style=styleConfig(retryStyle);
                for(const QString&dim:{"writing","pace","voice"}){
                    const auto link=snapshot.value(dim+"StyleId").toString();
                    if(!style.isEmpty()&&!link.isEmpty())copyStyleDimension(style,styleConfig(link),dim);
                }
            }
            if(style.value("id")==retryStyle&&(!freshWholeRetry||RetryBinding::styleHash(style)==retryBinding.value("styleHash")))
                msg["wholeSelectedStyleConfig"]=style;
            if(freshWholeRetry){
                // Previously the retry skipped the normal turn certificate
                // freezing branch. Freeze only today's effective owner and
                // current project; no previous turn/geometry certificate.
                const auto newTurn=TurnExecutionContract::freeze(prompt,snapshot,id);
                if(!newTurn.isEmpty())msg["turnExecutionContract"]=newTurn;
            }
        }
        // The coarse legacy wholeCreative classifier may infer a current
        // visual purpose from the goal without an authorized input set. In
        // a mixed empty draft that implicit inference must not mint a whole
        // visual certificate before the native read-only scope disclosure.
        // Explicit whole/semantic/selected-style and actual typed/creative
        // authorities stay on their existing paths. No persisted marker
        // is removed or replaced here.
        const auto normalMixedContext=[&]{
            if(!normalDraftIntentEnabled()||management||switched||origin!=s||s=="home"||
               current.value("id")!=s||!selectedId.isEmpty()||!selectedIds.isEmpty())return false;
            const auto doc=db.get("documents",s);
            if(doc.value("id")!=s||!SourceUnderstandingPlan::emptyDraft(doc))return false;
            bool picture=false,nonpicture=false;
            for(auto v:doc.value("assets").toArray()){
                const auto row=v.toObject();if(!Edit::isImportedAsset(row))continue;
                picture|=row.value("kind")=="video";
                nonpicture|=row.value("kind")=="audio"||row.value("kind")=="subtitle";
            }
            return picture&&nonpicture;
        };
        const auto normalDisposition=TurnExecutionContract::inspect(prompt).kind;
        // Only a fully parsed plain source-implicit whole goal may yield
        // the coarse inferred visual route. The AST's explicit protected
        // purposes are not converted to a different editing workflow.
        const bool implicitOrdinaryGoal=[&]{
            if(!wholePurpose.valid()||wholePurpose.source!=ProviderWholeScope::Source::Implicit||
               // The v1 accumulator adds noExport=true even for a plain
               // root; no other constraint is a harmless default.
               wholePurpose.constraints!=QJsonObject{{"noExport",true}})return false;
            int roots=0;
            for(auto v:wholePurpose.parts){
                const auto part=v.toObject(),value=part.value("value").toObject();
                const auto kind=part.value("kind").toString();
                if(kind=="root"){
                    const auto artifact=value.value("artifact").toString();
                    if(++roots!=1||value.size()!=2||!value.value("input").isString()||
                       !value.value("input").toString().isEmpty()||!value.value("artifact").isString()||
                       artifact.isEmpty()||ProviderWholeScope::visualArtifactDenied(artifact)||
                       ProviderWholeScope::visualArtifactHasHardQuantity(artifact))return false;
                }else if(kind=="brief"){
                    // Only the existing strict aesthetic modifier, not a
                    // loose descriptive or mechanical/root-constraint node.
                    if(value.size()!=1||!value.value("text").isString()||
                       !OwnerRoute::creativeBrief(value.value("text").toString()))return false;
                }else return false; // includes even explicit noExport/protection nodes
            }
            return roots==1;
        }();
        const auto normalCommon=[&]{
            const bool normalUnbound=typedBasis.isEmpty()||
                (wholeRoute&&QStringList{"clarify","proposal_unbound"}.contains(typedBasis.value("state").toString())&&
                 typedBasis.value("ownerRouteMode")!="query_only"&&typedBasis.value("ownerRouteMode")!="semantic_only");
            return normalMixedContext()&&!outstanding&&!projectIntent.matched&&!sharedWriteBarrier&&
               !reservedSemantic&&!occurrenceClaim&&!recognizedRead&&!standardCompoundClaim&&!directionalIntent&&!literalFinite&&!neutralContextOnly&&
               !exactRequired&&!finiteOnly&&!readRoute&&!needsLegacyRoute&&!metadataQuery&&creativeBasis.isEmpty()&&normalUnbound&&
               linked.isEmpty()&&retryBinding.isEmpty()&&credentials.isEmpty()&&explicitPaths(prompt).isEmpty()&&
               !requestsOtherMedia(prompt)&&!projectStyleRequest(prompt)&&!ProviderRequest::privateText(prompt)&&
               !msg.contains("scopeAtSend")&&!msg.contains("providerWholeScopeAtSend")&&!msg.contains("providerWholeClarification")&&!msg.contains("sourceScopeCertificate")&&
               !msg.contains(FiniteSourceFresh::standardKey)&&!msg.contains("finiteSourceFreshAtSend")&&!msg.contains("localProjectAtSend")&&
               // Studio initializes the built-in plain style on a new
               // library. As in ordinaryWholeDraftScope, this default is
               // admissible, but an explicit selected-style owner is not.
               QStringList{"","plain","none","auto"}.contains(retryStyle)&&mentionedStyleId(prompt).isEmpty()&&
               (normalDisposition==TurnExecutionContract::Kind::Edit||normalDisposition==TurnExecutionContract::Kind::Other);
        };
        if(implicitOrdinaryGoal&&!unsupportedEmptyCreative&&!TurnExecutionContract::selectedStyle(msg.value("turnExecutionContract").toObject())&&
           typedBasis.isEmpty()&&normalCommon()&&
           !(FiniteSourceFresh::standardAvailable()&&FiniteSourceFresh::standardSyntax(prompt))){
            // Scope/source/transport/text must independently pass the same
            // actual native disclosure preparation. Once this local owner
            // route is claimed, a failed preparation cannot fall through
            // to an inferred provider scope or generic planner.
            if(handleNormalDraftIntentScopePrompt(submitted)){accepted=true;return;}
            clarifyProject(QStringLiteral("请核对当前素材和本机连接。"));return;
        }

        // A complete native whole-purpose AST is stronger source scope
        // evidence than an unbound generic/typed interpretation. Only
        // unresolved routes may yield; an actual finite compiler or sealed
        // creative writer is never replaced here.
        if(!unsupportedEmptyCreative&&!directionalIntent&&!TurnExecutionContract::selectedStyle(msg.value("turnExecutionContract").toObject())&&!management&&s!="home"&&!projectIntent.matched&&linked.isEmpty()&&(retryBinding.isEmpty()||freshWholeRetry)&&credentials.isEmpty()&&
           explicitPaths(prompt).isEmpty()&&!requestsOtherMedia(prompt)&&!ProviderRequest::privateText(prompt)&&
           connection!="local"&&db.get("connections",connection).value("kind")!="local"&&
           ProviderWholeScope::purpose(prompt).valid()&&!msg.value("sourceScopeCertificate").isObject()&&
           !msg.value("scopeAtSend").toObject().value("exactLegacyPlan").isObject()&&
           (typedBasis.isEmpty()||(QStringList{"clarify","proposal_unbound"}.contains(typedBasis.value("state").toString())&&
               typedBasis.value("ownerRouteMode")!="query_only"&&typedBasis.value("ownerRouteMode")!="semantic_only"))&&
           (creativeBasis.isEmpty()||creativeBasis.value("studyOnly").toBool())){
            typedBasis={};creativeBasis={};msg.remove("typedIntentKey");msg.remove("creativeIntentKey");msg.remove("scopeAtSend");
        }
        // Separate privacy-only read latch for actual ordinary composition.
        // Never supersede finite/typed/creative routes or attach private
        // sources to a delegated, historical or asset-import instruction.
        if(!unsupportedEmptyCreative&&!directionalIntent&&!TurnExecutionContract::selectedStyle(msg.value("turnExecutionContract").toObject())&&!management&&s!="home"&&!projectIntent.matched&&typedBasis.isEmpty()&&creativeBasis.isEmpty()&&
           !msg.value("scopeAtSend").isObject()&&linked.isEmpty()&&(retryBinding.isEmpty()||freshWholeRetry)&&credentials.isEmpty()&&
           connection!="local"&&db.get("connections",connection).value("kind")!="local"&&!ProviderRequest::privateText(prompt)&&
           explicitPaths(prompt).isEmpty()&&!requestsOtherMedia(prompt)){
            const auto parsed=ProviderWholeScope::purpose(prompt);
            const auto whole=parsed.valid()?ProviderWholeScope::freeze(db,s,msg,db.get("documents",s)):QJsonObject{};
            if(((explicitWholeStyle||parsed.constraints.value("emptyCreativeV2")==true)&&whole.isEmpty())||parsed.malformed||(!whole.isEmpty()&&whole.value("constraints").toObject().value("version")!=1))
                msg["providerWholeClarification"]=QJsonObject{{"version",1},{"projectId",s},{"turnId",id},{"ownerHash",ScopeEvidence::promptHash(prompt)}};
            else if(!whole.isEmpty()){
                msg["providerWholeScopeAtSend"]=whole;
                if(retryBinding.isEmpty()){
                    const auto planner=SourceUnderstandingPlanProof::ownerCertificate(msg,whole,db.get("connections",connection),
                        msg.value("requestedModel").toString());
                    if(!planner.isEmpty())msg["sourceUnderstandingPlanAtSend"]=planner;
                }
                const auto turn=msg.value("turnExecutionContract").toObject();
                const auto positive=TurnExecutionContract::inspect(prompt).currentActions;
                const bool speech=ObservationNeed::matches(positive,"(?:原话|发言|口播内容|台词|对白|说话内容|原声内容|转录|听写|克隆|配音|旁白|解说|讲解)")&&
                    requestsFilmStudy(prompt,db.get("documents",s));
                const auto source=SourceScope::freezeWhole(turn,whole,speech);
                if(!source.isEmpty())msg["sourceScopeCertificate"]=source;
                const auto singleRow=db.get("connections",connection);
                if(singleRow.value("singleVisionModel")==true&&!outstanding&&!switched&&!speech&&!source.isEmpty()&&
                   whole.value("sourcePolicy")=="current_imported"&&
                   !whole.value("constraints").toObject().value("explicitExport").toBool()&&
                   db.get("documents",s).value("clips").isArray()&&
                   !whole.value("constraints").toObject().value("semanticReview").toBool()&&
                   !whole.value("constraints").toObject().value("selectedStyle").toBool()&&
                   !ProviderWholeScope::emptyCreative(msg)&&!msg.value("sourceUnderstandingPlanAtSend").isObject()&&
                   db.get("documents",s).value("clips").toArray().isEmpty()){
                    const auto model=msg.value("requestedModel").toString();
                    if(!model.isEmpty()&&singleRow.value("model")==model&&singleRow.value("visionModel")==model)
                        msg["singleVisionAtSend"]=QJsonObject{{"connectionId",connection},{"model",model}};
                }
            }
        }

        if(db.get("connections",connection).value("singleVisionModel")==true&&!msg.contains("singleVisionAtSend")){
            failure("单模型连接只用于当前空时间线的整片画面剪辑。");
            return;
        }
        if(!msg.value("providerWholeScopeAtSend").isObject())msg.remove("wholeSelectedStyleConfig");
        if(!msg.value("sourceScopeCertificate").isObject()&&!msg.contains("typedIntentKey")&&!msg.contains("creativeIntentKey")&&
            !msg.contains("providerWholeScopeAtSend")&&msg.value("turnExecutionContract").isObject()&&
            !TurnExecutionContract::selectedStyle(msg.value("turnExecutionContract").toObject())){
            auto selected=msg.value("selectedClipIds").toArray();
            if(selected.isEmpty()&&msg.value("selectedClipId").isString())selected.append(msg.value("selectedClipId"));
            const auto finite=SourceScope::freezeFinite(msg.value("turnExecutionContract").toObject(),prompt,db.get("documents",s),
                msg.value("scopeAtSend").toObject(),selected);
            if(!finite.isEmpty())msg["sourceScopeCertificate"]=finite;
        }
        if (management) {
            msg["editorConnectionId"] = activeConnectionId();
            msg["editorModel"] = chatModel(activeConnectionId(), false);
        }
        if (!credentials.isEmpty())
            msg["credentialSetup"] = true;
        if(localVoiceGain){
            auto binding=msg.value("scopeAtSend").toObject();
            const auto turn=msg.value("turnExecutionContract").toObject();
            if(!SelectedVoiceGain::exactTarget(binding,selectedId)||msg.contains("typedIntentKey")||
               msg.contains("creativeIntentKey")||msg.contains("providerWholeScopeAtSend")||
               msg.contains("sourceUnderstandingPlanAtSend")||TurnExecutionContract::dialogue(turn)||
               TurnExecutionContract::selectedStyle(turn)||turn.value("kind")=="source_read"||turn.value("kind")=="clarify"||
               !linked.isEmpty()||!explicitPaths(prompt).isEmpty()||requestsOtherMedia(prompt)||metadataQuery||
               ProviderRequest::privateText(prompt)){
                declineVoiceGain(QStringLiteral("配音或音量待核对，请重新发起。"));return;
            }
            // This process-only comparison value can only revoke the existing
            // exact proof. Selection changes and cold start cannot re-mint it.
            selectedVoiceGainSelectionLease=newId();
            binding[SelectedVoiceGain::selectionKey]=selectedVoiceGainSelectionLease;
            msg["scopeAtSend"]=binding;
            msg["localEvidenceOnly"]=true;
        }
        // Default Standard owns only a fully consumed single native gain/trim
        // class in the already active project. No provider proposal or raw
        // timeline is needed. Unresolved claimed targets cannot fall back.
        if(FiniteSourceFresh::standardAvailable()&&!management&&s!="home"&&!projectIntent.matched&&
           (localVoiceGain||connectionConfig(connection).value("kind")=="api")&&origin==s&&!switched&&!outstanding&&current.value("id")==s&&
           linked.isEmpty()&&credentials.isEmpty()&&retryBinding.isEmpty()&&explicitPaths(prompt).isEmpty()&&
           !requestsOtherMedia(prompt)&&!metadataQuery&&!projectStyleRequest(prompt)&&!ProviderRequest::privateText(prompt)&&
           !msg.contains("typedIntentKey")&&!msg.contains("creativeIntentKey")&&!msg.contains("providerWholeScopeAtSend")&&
           !msg.contains("localProjectAtSend")&&QStringList{"","none","auto"}.contains(retryStyle)&&
           mentionedStyleId(prompt).isEmpty()&&FiniteSourceFresh::standardSyntax(prompt)){
            msg[FiniteSourceFresh::standardKey]=FiniteSourceFresh::standardClaim(msg,db.get("documents",s));
        }
        if((FiniteSourceFresh::enabled()||msg.contains(FiniteSourceFresh::standardKey))&&!management&&s!="home"&&
           msg.value("scopeAtSend").toObject().value("exactLegacyPlan").isObject()){
            const auto frozen=FiniteSourceFresh::freeze(this,msg,db.get("documents",s),
                origin==s&&!switched&&!outstanding&&current.value("id")==s&&linked.isEmpty()&&credentials.isEmpty()&&retryBinding.isEmpty());
            if(!frozen.isEmpty())msg["finiteSourceFreshAtSend"]=frozen;
        }
        // Preserve the previous unresolved (including unparsed language)
        // local admission after all established native owner checks. A
        // valid explicit or malformed whole AST belongs to its own route.
        // The same exact local context gates it before a native disclosure.
        if(!wholePurpose.valid()&&!wholePurpose.malformed&&!wholeCreative&&
           !TurnExecutionContract::selectedStyle(msg.value("turnExecutionContract").toObject())&&normalCommon()){
            if(handleNormalDraftIntentScopePrompt(submitted)){accepted=true;return;}
            clarifyProject(QStringLiteral("请核对当前素材和本机连接。"));return;
        }
        std::shared_ptr<FlashOriginRun> flashOwner;
        if(flashOriginRequired(msg)){
            const auto ownerHash=ScopeEvidence::snapshotHash(without(msg,{"status"}));
            require(!ownerHash.isEmpty(),"在线首剪会话待核对，请重新发起。");
            flashOwner=std::make_shared<FlashOriginRun>();
            flashOwner->session=flashSendSession;flashOwner->sendGeneration=flashSendGeneration;
            flashOwner->project=s;flashOwner->owner=id;flashOwner->sendOwnerHash=ownerHash;
        }
        db.transaction([&] {
            if(flashOwner)require(!shuttingDown && !changingHistorySession && flashSendSession==selectedHistorySession &&
                flashSendGeneration==flashOriginSendGeneration && origin==s && s!="home" && current.value("id")==s &&
                scope()==s && activeConnectionId()==connection && db.get("chat/"+s,id).isEmpty(),
                "在线首剪会话已变化，请重新发起。");
            if(!typedBasis.isEmpty())db.put("typedIntentBases",id,typedBasis);
            if(!creativeBasis.isEmpty())db.put("creativeIntentBases",id,creativeBasis);
            recordMessage(s, msg);
            if(management){
                // Persist the local target/revision selection in the same
                // acceptance transaction as the actual owner message.
                auto homeScope=HomeScope::atSend(db,msg);
                const auto directoryBatch=HomeDirectoryBatch::atSend(db,msg,outputDirectory());
                if(!directoryBatch.isEmpty())homeScope["localDirectoryBatch"]=directoryBatch;
                const auto named=mentionedStyleId(msg.value("text").toString());
                const auto selected=named.isEmpty()?QJsonObject{}:styleConfig(named);
                if(HomeScope::selectedVideoBatch(msg.value("text").toString(),msg.value("attachments").toArray(),selected))
                    homeScope["selectedVideoBatchStyle"]=selected;
                msg["homeScopeAtSend"]=homeScope;
                recordMessage(s,msg);
            }
            for (auto v : linked)
                db.erase("attachment/" + s, v.toObject()["id"].toString());
            db.erase("draftText", switched?origin:s);
        });
        if(flashOwner && flashSendSession==selectedHistorySession && flashSendGeneration==flashOriginSendGeneration)
            flashOriginRun=flashOwner;
        pendingDrafts.remove(switched?origin:s);
        if (!credentials.isEmpty())
            pendingConnections.insert(id, credentials);
        accepted = true;
        Diagnostics::record("chat.accepted", {{"messageId", Diagnostics::id(id)}, {"scope", management ? "home" : "project"},
                             {"queued", outstanding}, {"attachmentCount", linked.size()}, {"elapsedMs", timer.elapsed()}});
        emit conversationChanged();
        QTimer::singleShot(0, this, [this, s] { safe([&] { dispatchNext(s); }); });
    });
    if (!accepted) Diagnostics::record("chat.rejected", {{"reason", Diagnostics::errorCode(errorText)}}, Diagnostics::Level::Warning);
    return accepted;
}
void Studio::dispatchNext(const QString &s) {
    if (shuttingDown || dispatching.contains(s) || db.get("paused", s)["value"].toBool())
        return;
    if (s != "home")
        for (auto v : db.activeJobHeads()) {
            auto j = v.toObject();
            if ((j["scope"] == s || j["projectId"] == s) && live(j))
                return;
        }
    const auto waiting = db.activeMessages(s, false, 1);
    if (!waiting.isEmpty()) dispatchMessage(s, waiting.first().toObject());
}
void Studio::mintSelectedRecognitionJob(const QString&s,const QJsonObject&m){
    namespace C=SourceUnderstandingCatalog;
    const auto mid=m.value("id").toString(),queue=m.value("sourceUnderstandingQueue").toString(),id=newId();
    QJsonObject job;
    try{
        db.transaction([&]{
            require(!db.get("paused",s).value("value").toBool()&&!busy()&&s==current.value("id")&&
                !normalRoleUiOwnsPending()&&sourceComposeContinuation.isEmpty()&&db.get("chat/"+s,mid)==m&&
                selectedRecognitionCurrent(mid,queue)&&selectedRecognitionPhysicalCurrent()&&db.jobsForMessages({mid}).isEmpty(),
                "素材识别授权已变化。");
            job={{"id",id},{"scope",s},{"projectId",s},{"messageId",mid},{"name","素材识别"},
                {"prompt",C::selectedText},{"status","queued"},{"stage","analyze"},{"phase","等待识别"},
                {"progress",0},{"createdAt",nowISO()},{"updatedAt",nowISO()},
                {"connectionId",m.value("connectionId")},{"requestedModel",m.value("requestedModel")},
                {"sourceRecognitionSelectedVersion",1},{"sourceUnderstandingQueue",queue},{"analysisRequest",m.value("analysisRequest")},
                {"analysisOnly",true},{"adviceOnly",true},{"requiresTimelineEdit",false},{"wantsExport",false},
                {"manager",false},{"batch",false},{"commands",QJsonArray{}},{"sourcePaths",QJsonArray{}},{"attachments",QJsonArray{}}};
            const auto seal=C::selectedJobSeal(job);
            require(!seal.isEmpty()&&db.get(C::selectedJobSpace,id).isEmpty()&&db.get("jobs",id).isEmpty(),
                "素材识别授权已变化。");
            db.put(C::selectedJobSpace,id,seal);db.put("jobs",id,job);db.put("jobHeads",id,jobSummary(job));
            // No generic dispatch is allowed to reinterpret or replay this
            // message. The only job and the running owner commit together.
            auto running=m;running["status"]="running";db.put("chat/"+s,mid,running);
            SourceRecognitionView::remember(db,s,queue);
        });
    }catch(...){
        stopSelectedRecognition(mid);return;
    }
    selectedRecognition.job=id;selectedRecognition.jobIdentity=selectedRecognitionJobIdentity(job);
    selectedRecognition.jobEpoch=epochs.value(id);
    if(selectedRecognition.context.ordinary&&!entryCycle.isEmpty()){
        startedEntryCycle=entryCycle;entryCycle.clear();sourceRecognitionPrepared={};
        entryReadCancel.reset();
        emit sourceRecognitionChanged();
    }
    Diagnostics::record("source_recognition.selected_job",{{"jobId",Diagnostics::id(id)},{"projectId",Diagnostics::id(s)},
        {"assetCount",selectedRecognition.sources.size()}});
    emit conversationChanged();emit jobsChanged();emit sourceRecognitionChanged();
    if(!selectedRecognitionCurrent(mid,queue,id)){observeSelectedRecognition();return;}
    pump();
}
bool Studio::stopUnstartedFlashOwner(const QString &project,QString mid,bool continueQueue) {
    if(project.isEmpty() || project=="home" || mid.isEmpty())return false;
    bool stopped=false;
    db.transaction([&]{
        const auto owner=db.get("chat/"+project,mid);
        if(owner.value("id")!=mid || owner.value("role")!="user" ||
           !QStringList{"pending","queued","running"}.contains(owner.value("status").toString()) ||
           (!flashOriginRequired(owner) && !(flashOriginRun && flashOriginRun->project==project && flashOriginRun->owner==mid)) ||
           !db.jobsForMessages({mid}).isEmpty())return;
        setMessageStatus(project,mid,"stopped");
        stopped=true;
    });
    if(!stopped)return false;
    if(dispatching.value(project)==mid)dispatching.remove(project);
    if(continueQueue){
        emit jobsChanged();emit conversationChanged();
        QTimer::singleShot(0,this,[this,project]{safe([&]{dispatchNext(project);});});
    }
    return true;
}

void Studio::dispatchMessage(const QString &s, QJsonObject m) {
    const auto selectedOwner=m.value("id").toString();
    // Only a checked job/owner pair can close an ordinary selected plan.
    if (selectedOwner.isEmpty() || m.contains("ordinarySelectedPlanVersion") || selectedPlanReserved(selectedOwner) ||
        m.value("sourceUnderstandingMultiRoleGrant").toObject().contains("ordinaryBatch") ||
        m.value("sourceUnderstandingMultiRoleSelection").toObject().contains("ordinaryBatch") ||
        db.get("chat/" + s, selectedOwner) != m) return;
    const bool flash=flashOriginRequired(m) || (flashOriginRun && flashOriginRun->project==s && flashOriginRun->owner==selectedOwner);
    const auto flashDispatchCurrent=[&](const QJsonObject &owner){
        if(!flash || (flashOriginOwnerCurrent(s,owner) && flashOriginRun->job.isEmpty()))return true;
        stopUnstartedFlashOwner(s,selectedOwner,true);
        return false;
    };
    if(!flashDispatchCurrent(m))return;
    if(!selectedOwner.isEmpty()&&SelectedVoiceGain::reserved(db,s,{},m)&&
       !SelectedVoiceGain::witnessed(m,selectedVoiceGainSelectionLease)){
        // Old queued owners and cold R9 owners have no process witness.
        // Refuse before attachments, helper creation or generic dispatch.
        m["localEvidenceOnly"]=true;
        db.transaction([&]{
            db.put("chat/"+s,selectedOwner,m);
            setMessageStatus(s,selectedOwner,"stopped");
            recordMessage(s,{{"id","voice-gain-stop/"+selectedOwner},{"role","assistant"},{"status","done"},
                {"localEvidenceOnly",true},{"replyTo",selectedOwner},{"text","请重新选择配音并发起。"}});
        });
        Diagnostics::record("edit.selected_voice_gain",{{"messageId",Diagnostics::id(selectedOwner)},
            {"status","refused"},{"reason","selection_witness_unavailable"}},Diagnostics::Level::Warning);
        emit conversationChanged();emit jobsChanged();
        QTimer::singleShot(0,this,[this,s]{safe([&]{dispatchNext(s);});});
        return;
    }
    if(m.contains(Read::ordinaryKey)||!db.get(Read::ordinarySpace,"owner/"+selectedOwner).isEmpty()||
       Read::ordinaryShapeReserved(db,s,m["text"].toString())){
        // A pending historical owner never recreates RAM admission, starts a
        // media read, or descends into generic path/attachment preparation.
        m["localEvidenceOnly"]=true;db.put("chat/"+s,selectedOwner,m);
        setMessageStatus(s,selectedOwner,"stopped");
        recordMessage(s,{{"role","assistant"},{"status","done"},{"replyTo",selectedOwner},
            {"localEvidenceOnly",true},{"text","请重新指定素材和时间。"}});
        emit jobsChanged();emit conversationChanged();
        QTimer::singleShot(0,this,[this,s]{safe([&]{dispatchNext(s);});});
        return;
    }
    if(SourceUnderstandingCatalog::selectedOwnerReserved(db,selectedOwner,m)){
        const auto active=selectedRecognition.job;
        if(selectedRecognition.owner==selectedOwner&&!active.isEmpty())return;
        if(selectedRecognitionCurrent(selectedOwner,m.value("sourceUnderstandingQueue").toString()))
            mintSelectedRecognitionJob(s,m);
        else {
            stopSelectedRecognition(selectedOwner,{},false);
            setMessageStatus(s,selectedOwner,"stopped");
            emit jobsChanged();emit conversationChanged();
            QTimer::singleShot(0,this,[this,s]{safe([&]{dispatchNext(s);});});
        }
        return;
    }
    dispatching.insert(s, m["id"].toString());
    setMessageStatus(s, m["id"].toString(), "running");
    emit conversationChanged();
    emit jobsChanged();
    if (dispatching.value(s) != m["id"].toString()) return;
    if(flash&&!flashDispatchCurrent(db.get("chat/"+s,selectedOwner)))return;
    const auto p = m["text"].toString();
    const auto normalChildOrigin=db.get("normalDraftRoleHandoff/v1/childOrigin",m.value("id").toString());
    if(!normalChildOrigin.isEmpty()){
        // This owner cannot fall through to manager/cloud/generic if markers
        // disappear. Original queue action is its ONLY allowed dispatch.
        dispatching.remove(s);
        const auto child=m.value("id").toString(),queue=m.value("sourceUnderstandingQueue").toString();
        if(normalChildOrigin.value("project")!=s||normalChildOrigin.value("parent")!=normalRoleJob||
           normalChildOrigin.value("child")!=child||m.value("analysisOnly")!=true||
           m.value("analysisRequest")!=QJsonObject{{"allImported",true}}||!normalRoleChildCurrent(child,queue)||
           !db.jobsForMessages({child}).isEmpty()){
            setMessageStatus(s,child,"stopped");if(!normalRoleJob.isEmpty())revokeNormalRole();
            emit conversationChanged();emit jobsChanged();return;
        }
        createJobs(s,m,{},false);return;
    }
    // A revoked source-clock native owner never reaches job creation or a
    // generic fallback, including a cold persisted marker.
    if(m.value("manualSourceUnderstanding").toObject().contains("sourceClock16RuntimeFingerprint")&&
       !sourceClock16OwnerCurrent(m.value("id").toString())){
        dispatching.remove(s);retireSourceClock16Owner(m.value("id").toString());setMessageStatus(s,m.value("id").toString(),"stopped");
        emit conversationChanged();emit jobsChanged();dispatchNext(s);return;
    }
    // A revoked native owner cannot create a new job or reach another route.
    if(m.contains("longSourceNativeVersion")&&!longSourceNativeAuthorityCurrent(longSourceNativeOwnerConfigs.value(m.value("id").toString()))){
        dispatching.remove(s);retireLongSourceNativeOwner(s,m);setMessageStatus(s,m.value("id").toString(),"stopped");
        emit conversationChanged();emit jobsChanged();dispatchNext(s);return;
    }
    // This explicit UI action is created atomically with its one-shot job.
    // A cold/orphaned chat marker must never reach generic planning.
    if(SelectionIntentProposal::ownerMarked(db,m)||m.contains("recognizedCreativeOwner")||m.contains("ordinaryWholeSubmissionConsent")||
       !db.get(SourceUnderstandingPlanProof::ordinarySubmitSpace,"owner/"+m.value("id").toString()).isEmpty()||
       OwnerAuthorityExclusive::family({},m)!=OwnerAuthorityExclusive::Family::None){
        dispatching.remove(s);retireLongSourceNativeOwner(s,m);setMessageStatus(s,m["id"].toString(),"stopped");
        emit conversationChanged();emit jobsChanged();dispatchNext(s);return;
    }
    if(s!="home"&&!ProjectRoute::messageValid(db,s,m,true)){
        dispatching.remove(s);retireLongSourceNativeOwner(s,m);setMessageStatus(s,m["id"].toString(),"done");
        say(s,QStringLiteral("请明确目标项目。"));emit conversationChanged();emit jobsChanged();
        dispatchNext(s);return;
    }
    if(m.contains("longSourceNativeVersion")){
        dispatching.remove(s);
        if(s=="home"||m.value("analysisOnly")!=true||m.value("analysisRequest")!=QJsonObject{{"allImported",true}}||
           !m.value("attachments").toArray().isEmpty()||!m.value("sourceUnderstandingQueue").isString()){
            retireLongSourceNativeOwner(s,m);setMessageStatus(s,m.value("id").toString(),"stopped");
            emit conversationChanged();emit jobsChanged();dispatchNext(s);return;
        }
        try{createJobs(s,m,{},false);}catch(const std::exception&){
            retireLongSourceNativeOwner(s,m);setMessageStatus(s,m.value("id").toString(),"stopped");
            emit conversationChanged();emit jobsChanged();
        }
        return;
    }
    if(s!="home"&&(SelectedVoiceGain::marked(m)||m.contains(FiniteSourceFresh::standardKey)||m["typedIntentKey"].isString()||m["creativeIntentKey"].isString()||m.value("scopeAtSend").toObject().value("exactLegacyRequired").toBool())){
        dispatching.remove(s);createJobs(s,m,{},false);return;
    }
    if(s=="home"&&m.value("homeScopeAtSend").toObject().contains("localDirectoryBatch")){
        const auto basis=m.value("homeScopeAtSend").toObject().value("localDirectoryBatch").toObject();
        const auto files=basis.value("files").toObject();
        const auto mid=m.value("id").toString();
        auto monitor=std::make_shared<ProposalSourceProof::Monitor>();
        auto token=std::shared_ptr<std::atomic_bool>(monitor,&monitor->cancelled);
        sourceAudioCancels.insert(mid,token);
        auto *watcher=new QFutureWatcher<QJsonObject>(this);
        connect(watcher,&QFutureWatcherBase::finished,this,[this,m,mid,files,token,watcher]() mutable{
            const auto result=watcher->result();watcher->deleteLater();
            if(sourceAudioCancels.value(mid)==token)sourceAudioCancels.remove(mid);
            if(dispatching.value("home")!=mid||db.get("chat/home",mid).value("status")!="running")return;
            dispatching.remove("home");
            if(result.value("ok").toBool()&&HomeDirectoryBatch::proofMatches(files,result.value("proof").toObject()))
                m["homeDirectoryProof"]=result.value("proof");
            safe([&]{createHomeJob(m,files.keys());});
        });
        watcher->setFuture(QtConcurrent::run([files,monitor]{
            return ProposalSourceProof::hash(files,monitor,2LL*1024*1024*1024,true);
        }));
        return;
    }
    auto att = m["attachments"].toArray();
    if (s != "home" && m["analysisOnly"].toBool()) {
        dispatching.remove(s);
        createJobs(s, m, {}, false);
        return;
    }
    if (s == "home" && m["credentialSetup"].toBool()) {
        dispatching.remove(s);
        createHomeJob(m, {});
        return;
    }
    if (const auto learning = projectStyleRequest(p); s != "home" && att.isEmpty() && learning) {
        const auto mid = m["id"].toString();
        const auto finish = [this, s, mid](const QString &error = {}) {
            if (db.get("chat/" + s, mid)["status"] != "stopped") {
                setMessageStatus(s, mid, error.isEmpty() ? "done" : "error");
                if (!error.isEmpty()) say(s, error);
            }
            if (dispatching.value(s) == mid) dispatching.remove(s);
            emit conversationChanged();
            emit jobsChanged();
            QTimer::singleShot(0, this, [this, s] { safe([&] { dispatchNext(s); }); });
        };
        try {
            auto style = learnProjectStyle(s, *learning, false);
            if(learning->trimmed().isEmpty())style["pendingStyleName"]=true;
            const auto ref = ChatStyleLearning::projectReference(db.get("documents", s), style);
            const auto route = ChatStyleLearning::cloudId(m);
            const auto conn = learningConnection(route, route.isEmpty() ? QString{} : m["requestedModel"].toString(), ref.needsVision);
            const QJsonObject request{{"op", "learn"}, {"path", ref.paths.first()}, {"paths", QJsonArray::fromStringList(ref.paths)},
                {"existingStyleNames", StyleNames::existing(db,style)}, {"style", style}, {"dimensions", ref.needsVision ? QJsonArray{"scene", "writing"} : QJsonArray{"writing"}},
                {"sourceRangesByPath", ref.ranges}, {"timelineStyleEvidence", ref.evidence}, {"cacheDir", directory + "/analysis"},
                {"connection", conn}, {"requireOnlineStudy", true}};
            const QJsonObject usageRoute{{"id", mid}, {"projectId", s}, {"connectionId", conn["id"]},
                                         {"connectionName", conn["name"]}, {"model", conn["model"]}};
            launchWorker("reference/" + mid, request,
                [this, s, mid, style, temp = ref.textDirectory, usageRoute, finish](QJsonObject result, QString error) {
                    if (db.get("chat/" + s, mid)["status"] == "stopped") { finish(); return; }
                    try {
                        logUsage(result, usageRoute, "reference");
                        require(error.isEmpty(), error);
                        auto learned = result["style"].toObject();
                        require(!learned["referenceStudy"].toObject().isEmpty(), "云端未返回可保存的项目风格");
                        learned["id"] = style["id"];
                        learned["name"] = style["name"];
                        learned["updatedAt"] = nowISO();
                        db.transaction([&]{
                            StyleNames::finish(db,style,learned);
                            db.put("styles", learned["id"].toString(), learned);
                        });
                        if (scope() == s) setActiveStyleId(learned["id"].toString());
                        emit settingsChanged();
                        say(s, QStringLiteral("已学习当前时间线并保存「%1」。").arg(learned["name"].toString()));
                        finish();
                    } catch (const std::exception &e) {
                        finish(QString::fromUtf8(e.what()));
                    }
                });
        } catch (const std::exception &e) {
            finish(QString::fromUtf8(e.what()));
        }
        return;
    }
    QStringList sources, roots;
    for (auto v : att) {
        auto a = v.toObject();
        if (a["role"] == "reference")
            continue;
        auto kind = a["kind"].toString();
        auto path = a["path"].toString();
        if ((kind == "directory" || kind == "video" || a["role"] == "source") && !path.isEmpty())
            sources << path;
    }
    for (auto path : explicitPaths(p)) {
        sources << path;
        bool added = false;
        for (auto v : att)
            if (v.toObject()["path"] == path)
                added = true;
        if (!added)
            att.append(QJsonObject{{"id", newId()}, {"path", path},
                                   {"name", QFileInfo(path).fileName()},
                                   {"kind", pathKind(path)},
                                   {"role", "source"}});
    }
    if (att.size() != m["attachments"].toArray().size()) {
        m["attachments"] = att;
        m["status"] = "running";
        recordMessage(s, m);
        emit conversationChanged();
    }
    const auto project = s == "home" ? QJsonObject{} : db.get("projects", s);
    const bool hasProjectMedia = !project.isEmpty() && (project.contains("assetCount") ? project["assetCount"].toInt() > 0
        : !db.get("documents", s)["assets"].toArray().isEmpty());
    const bool throughProjectBin = hasProjectMedia &&
        containsAny(p, {"素材库", "从素材里", "挑素材", "选材"}) && !p.contains("文件夹") &&
        !p.contains("素材目录") && !p.contains("本地目录");
    const bool search = sources.isEmpty() && att.isEmpty() && !throughProjectBin && (hasProjectMedia ? requestsOtherMedia(p) :
        containsAny(p, {"找", "搜索", "导入"}) && containsAny(p, {"录", "视频", "素材", "片段", "文件"}));
    if (search) {
        for (const auto &value : db.list("sources")) roots << value.toObject()["path"].toString();
    }
    const auto facts = search ? db.list(SourceAnalysis::factsSpace) : QJsonArray{};
    QStringList exportedPaths;
    if (!sources.isEmpty()) {
        for (const auto &value : db.list("jobHeads")) {
            const auto path = value.toObject()["outputPath"].toString();
            if (!path.isEmpty()) exportedPaths << path;
        }
    }
    auto w = new QFutureWatcher<QPair<QStringList, bool>>(this);
    connect(w, &QFutureWatcherBase::finished, this, [this, s, m, w] {
        auto [files, ambiguous] = w->result();
        w->deleteLater();
        if (dispatching.value(s) == m["id"].toString()) dispatching.remove(s);
        if (db.get("chat/" + s, m["id"].toString())["status"] == "stopped") {
            emit jobsChanged();
            safe([&] { dispatchNext(s); });
            return;
        }
        safe([&] {
            if (ambiguous) {
                QStringList names;
                for (auto &f : files)
                    names << f;
                say(s, files.isEmpty() ? "已添加的素材目录中没有匹配项。可以把目标目录拖进对话扩大查找范围。"
                                       : "找到几个同样可能的文件，请把要用的文件拖入，或给出更准确的名称。\n" +
                                             names.join('\n'));
                setMessageStatus(s, m["id"].toString(), "done");
                emit conversationChanged();
                emit jobsChanged();
                dispatchNext(s);
                return;
            }
            if (s == "home")
                createHomeJob(m, files);
            else
                learnAttachedReferences(s, m, files, batchRequest(m["text"].toString()));
        });
    });
    w->setFuture(QtConcurrent::run([sources, roots, p, search, facts, exportedPaths] {
        if (search) {
            auto found = findSource(p, roots, facts);
            return qMakePair(found, found.size() != 1);
        }
        QSet<QString> priorOutputs, directFiles;
        for (const auto &path : exportedPaths) priorOutputs.insert(QFileInfo(path).canonicalFilePath());
        for (const auto &path : sources) {
            const QFileInfo file(path);
            if (file.isFile()) directFiles.insert(file.canonicalFilePath());
        }
        auto paths = collectFiles(sources, true);
        paths.removeIf([&](const QString &p) { return priorOutputs.contains(p) && !directFiles.contains(p); });
        return qMakePair(paths, false);
    }));
}
void Studio::learnAttachedReferences(const QString &s, QJsonObject m, const QStringList &files, bool batch) {
    const QString mid = m["id"].toString(), prompt = m["text"].toString();
    if(s!="home"&&!ProjectRoute::messageValid(db,s,db.get("chat/"+s,mid),true)){
        dispatching.remove(s);setMessageStatus(s,mid,"done");say(s,QStringLiteral("请明确目标项目。"));
        emit jobsChanged();dispatchNext(s);return;
    }
    auto list = m["attachments"].toArray();
    QStringList references;
    for (auto v : list) {
        auto a = v.toObject();
        if (a["role"] == "reference" &&
            containsAny(a["kind"].toString(), {"audio", "video", "text", "subtitle"}) &&
            !a["path"].toString().isEmpty())
            references << a["path"].toString();
    }
    const int index = m["referenceIndex"].toInt();
    if (index >= references.size()) {
        createJobs(s, m, files, batch);
        return;
    }
    QJsonObject style = m["referenceStyle"].toObject();
    if (style.isEmpty()) {
        style = styleConfig(m["styleId"].toString());
        if (containsAny(prompt, {"追加", "继续学习", "补充学习"})) {
            for (auto v : db.list("styles")) {
                auto st = v.toObject();
                if (prompt.contains(st["name"].toString()) && !st["name"].toString().isEmpty())
                    style = st;
            }
        } else {
            style.remove("features");
            style.remove("referenceAudio");
            style.remove("builtIn");
            if (style["voicePreset"] == "reference") {
                style.remove("ttsConnectionId");
                const auto fallback = voiceOptions().value(0).toMap();
                style["voicePreset"] = fallback.value("id").toString();
                style["voice"] = fallback.value("name").toString();
            }
            style["id"] = "reference-" + mid;
            style["version"] = 0;
            style["name"] = "新学风格";
            style["pendingStyleName"] = true;
        }
    }
    QJsonArray dimensions;
    if (containsAny(prompt, {"写法", "文风", "措辞", "文案风格"}))
        dimensions << "writing";
    if (containsAny(prompt, {"节奏", "语速", "停顿"}))
        dimensions << "pace";
    if (containsAny(prompt, {"音色", "声音", "说话人"}))
        dimensions << "voice";
    if (containsAny(prompt, {"字幕样式", "字幕位置", "字幕字号", "字幕颜色"}))
        dimensions << "caption";
    const auto kind = pathKind(references[index]);
    if (kind == "video" && !dimensions.isEmpty() && containsAny(prompt, {"构图", "画面风格", "运镜", "剪辑风格"})) dimensions << "scene";
    if (dimensions.isEmpty()) {
        dimensions = kind == "video" ? QJsonArray{"writing", "pace", "voice", "caption"}
                   : kind == "audio" ? QJsonArray{"writing", "pace", "voice"}
                   : QJsonArray{"writing"};
    }
    if (ChatStyleLearning::voiceOnly(prompt)) dimensions = QJsonArray{"voice"};
    const bool voiceOnly = dimensions == QJsonArray{"voice"};
    if (kind == "video" && !voiceOnly && !dimensions.contains("scene")) dimensions << "scene";
    const auto styleId = style["id"].toString();
    const int previousVersion = style["version"].toInt();
    QJsonObject connection;
    if (!voiceOnly) {
        const auto route = ChatStyleLearning::cloudId(m);
        try {
            connection = learningConnection(route, route.isEmpty() ? QString{} : m["requestedModel"].toString(), kind == "video");
        } catch (const std::exception &e) {
            dispatching.remove(s);
            setMessageStatus(s, mid, "error");
            say(s, QString::fromUtf8(e.what()));
            emit conversationChanged();
            emit jobsChanged();
            dispatchNext(s);
            return;
        }
    }
    const QJsonObject usageRoute{{"id", mid}, {"projectId", s}, {"connectionId", connection["id"]},
                                 {"connectionName", connection["name"]}, {"model", connection["model"]}};
    dispatching.insert(s, mid);
    emit jobsChanged();
    launchWorker("reference/" + mid,
                 {{"op", "learn"},
                  {"path", references[index]}, {"existingStyleNames",StyleNames::existing(db,style)},
                  {"style", style},
                  {"dimensions", dimensions},
                  {"requireOnlineStudy", !voiceOnly},
                  {"cacheDir", directory + "/analysis"},
                  {"connection", connection}},
                 [this, s, m, files, batch, mid, index, styleId, style, previousVersion, usageRoute](QJsonObject result,
                                                                                  QString error) mutable {
                     if (dispatching.value(s) == mid) dispatching.remove(s);
                     const auto latest = db.get("chat/" + s, mid);
                     if (latest["status"] == "stopped") {
                         emit jobsChanged();
                         dispatchNext(s);
                         return;
                     }
                     auto learned = result["style"].toObject();
                     if (error.isEmpty() && db.get("styles", styleId)["version"].toInt() != previousVersion)
                         error = "学习期间风格已有修改，请重新追加参考";
                     if (!error.isEmpty() || learned.isEmpty()) {
                         say(s, error.isEmpty() ? "参考资料没有产生可用风格" : error);
                         setMessageStatus(s, mid, "error");
                         emit conversationChanged();
                         emit jobsChanged();
                         dispatchNext(s);
                         return;
                     }
                     learned["id"] = styleId;
                     learned["version"] = previousVersion + 1;
                     learned["updatedAt"] = nowISO();
                     m["referenceIndex"] = index + 1;
                     m["earlyGuides"] = latest["earlyGuides"];
                     try {
                         db.transaction([&] {
                             require(db.get("styles", styleId)["version"].toInt() == previousVersion,
                                     "学习期间风格已有修改，请重新追加参考");
                             if (result["learnedVoice"].toBool()) registerLearnedVoice(learned);
                             StyleNames::finish(db,style,learned);
                             m["referenceStyle"] = learned;
                             db.put("styles", styleId, learned);
                             db.put("chat/" + s, mid, m);
                         });
                     } catch (const std::exception &e) {
                         say(s, QStringLiteral("保存参考风格失败 · ") + QString::fromUtf8(e.what()));
                         setMessageStatus(s, mid, "error");
                         emit conversationChanged();
                         emit jobsChanged();
                         dispatchNext(s);
                         return;
                     }
                     if (usageRoute["connectionId"].isString()) logUsage(result, usageRoute, "reference");
                     emit settingsChanged();
                     if (!result["notice"].toString().isEmpty())
                         say(s, result["notice"].toString());
                     learnAttachedReferences(s, m, files, batch);
                 });
}
void Studio::createJobs(const QString &s, QJsonObject m, const QStringList &files, bool batch,
                        const QString &dispatchStep) {
    if (db.applied(dispatchStep))
        return;
    const auto flashMid=m.value("id").toString();
    const bool flash=flashOriginRequired(m) || (flashOriginRun && flashOriginRun->project==s && flashOriginRun->owner==flashMid);
    const auto flashOwner=flash?flashOriginRun:nullptr;
    if(flash){
        const auto live=db.get("chat/"+s,flashMid);
        if(!flashOwner || !flashOriginOwnerCurrent(s,live) || !flashOwner->job.isEmpty() || live.value("status")!="running" ||
           !files.isEmpty() || !dispatchStep.isEmpty()){
            stopUnstartedFlashOwner(s,flashMid,true);return;
        }
        m=live; // Do not use the pre-notification copy from dispatch.
    }
    require(!m.contains("ordinarySelectedPlanVersion")&&!selectedPlanReserved(m.value("id").toString()),"请重新发起本批编排");
    const auto pairedOrigin=db.get("normalDraftRoleHandoff/v1/childOrigin",m.value("id").toString());
    require(!SourceUnderstandingCatalog::selectedOwnerReserved(db,m.value("id").toString(),m),
        "素材识别授权已变化。");
    QString mintedPairChild;
    if(!pairedOrigin.isEmpty()){
        require(pairedOrigin.value("parent")==normalRoleJob&&pairedOrigin.value("project")==s&&s!="home"&&
            m.value("role")=="user"&&m.value("analysisOnly")==true&&m.value("analysisRequest")==QJsonObject{{"allImported",true}}&&
            m.value("text")=="识别全部素材"&&files.isEmpty()&&!batch&&dispatchStep.isEmpty()&&
            normalRoleChildJob.isEmpty()&&normalRoleChildCurrent(m.value("id").toString(),m.value("sourceUnderstandingQueue").toString()),
            "素材识别授权已变化。");
    }
    auto prompt = m["text"].toString();
    if(m.value("manualSourceUnderstanding").toObject().contains("sourceClock16RuntimeFingerprint")&&
       !sourceClock16OwnerCurrent(m.value("id").toString())){
        retireSourceClock16Owner(m.value("id").toString());setMessageStatus(s,m.value("id").toString(),"stopped");
        emit conversationChanged();emit jobsChanged();dispatchNext(s);return;
    }
    if(m.contains("longSourceNativeVersion")&&!longSourceNativeAuthorityCurrent(longSourceNativeOwnerConfigs.value(m.value("id").toString()))){
        retireLongSourceNativeOwner(s,m);setMessageStatus(s,m.value("id").toString(),"stopped");emit conversationChanged();emit jobsChanged();dispatchNext(s);return;
    }
    if(s!="home"&&!ProjectRoute::messageValid(db,s,m,true)){
        retireLongSourceNativeOwner(s,m);setMessageStatus(s,m["id"].toString(),"done");say(s,QStringLiteral("请明确目标项目。"));
        emit conversationChanged();emit jobsChanged();dispatchNext(s);return;
    }
    auto att = m["attachments"].toArray();
    // Explicit authorized retries were bound at current owner send. Never
    // derive a new effective prompt by scanning older job heads here.
    bool hasExternalDir = false;
    QStringList targets;
    for (auto v : att) {
        auto a = v.toObject();
        if (a["kind"] == "directory" && a["role"] != "reference")
            hasExternalDir = true;
        if (a["role"] == "reference")
            continue;
        if (a["kind"] == "project") {
            auto id = a["projectId"].toString();
            if (!id.isEmpty())
                targets << id;
        }
        if (a["kind"] == "folder") {
            for (auto p : db.list("projects")) {
                auto d = p.toObject();
                if (d["folderId"] == a["folderId"] && d["trashedAt"].toString().isEmpty())
                    targets << d["id"].toString();
            }
        }
    }
    targets.removeDuplicates();
    batch = !m["keepTogether"].toBool() &&
        (batch || (hasExternalDir && files.size() > 1 &&
                   containsAny(prompt, {"都", "全部", "整批", "整个文件夹", "每段"})));
    if (hasExternalDir && files.isEmpty() && targets.isEmpty()) {
        say(s, "这个目录里没有找到可剪辑的视频。");
        setMessageStatus(s, m["id"].toString(), "error");
        emit conversationChanged();
        emit jobsChanged();
        dispatchNext(s);
        return;
    }
    if (s != "home") {
        targets = {s};
        batch = false;
    }
    if (s == "home" && !files.isEmpty() &&
        (!containsAny(prompt, {"修改已有项目", "导入这个项目", "加入这个项目"}) || batch))
        targets.clear();
    if (s == "home" && targets.isEmpty() && files.isEmpty()) {
        for (auto p : db.list("projects")) {
            auto d = p.toObject();
            if (!d["trashedAt"].toString().isEmpty())
                continue;
            auto name = d["name"].toString();
            if (name.size() >= 2 && prompt.contains(name)) {
                targets << d["id"].toString();
                break;
            }
        }
    }
    const QString bid = (batch || targets.size() > 1) ? newId() : QString();
    const QString mid = m["id"].toString();
    const QString cid = m["connectionId"].toString("local");
    const QString matchedStyle = m["assignedStyleId"].toString(mentionedStyleId(prompt));
    auto style = styleConfig(matchedStyle.isEmpty() ? m["styleId"].toString() : matchedStyle);
    const auto retry=m.value("retryBinding").toObject();
    const bool selectedStyle=TurnExecutionContract::selectedStyle(m.value("turnExecutionContract").toObject());
    const bool requestedStyle = m.value("wholeSelectedStyleConfig").isObject() || selectedStyle || !matchedStyle.isEmpty() || m["referenceStyle"].isObject() || !retry.isEmpty();
    if (m["referenceStyle"].isObject())
        style = m["referenceStyle"].toObject();
    if(!retry.isEmpty()){
        // The previous job owns the actual composed style (including
        // per-project and inherited dimensions). A later edit of the same
        // style ID or active style must not silently replace it on retry.
        const auto previous=db.get("jobs",retry["sourceJobId"].toString());
        style=previous["style"].toObject();
        require(previous["scope"]==s&&RetryBinding::styleHash(style)==retry["styleHash"],
            "原剪辑风格无法核对，请重新选择风格");
    }
    if(m.value("wholeSelectedStyleConfig").isObject()&&m.value("providerWholeScopeAtSend").isObject())style=m.value("wholeSelectedStyleConfig").toObject();
    if(selectedStyle)style=m.value("selectedStyleConfig").toObject(); // missing proof fails before any worker
    QString looseName;
    for (auto v : att) {
        auto a = v.toObject();
        if (a["role"] != "reference" &&
            (a["kind"] == "audio" || a["kind"] == "image" || a["kind"] == "subtitle")) {
            looseName = QFileInfo(a["path"].toString()).completeBaseName();
            break;
        }
    }
    bool flashRefused=false;
    QString flashJob;
    db.transaction([&] {
        auto owner = db.get("chat/" + s, mid);
        if(flash && (flashOriginRun!=flashOwner || !flashOriginOwnerCurrent(s,owner) ||
           owner.value("status")!="running" || !flashOwner->job.isEmpty() ||
           targets!=QStringList{s} || batch || !db.jobsForMessages({mid}).isEmpty())){
            flashRefused=true;return;
        }
        const auto earlyGuides = owner.take("earlyGuides");
        if (earlyGuides.isArray()) recordMessage(s, owner);
        auto add = [&](QString pid, QStringList reads, QString name, bool automatic) {
            const bool createdHere=pid.isEmpty()&&(!reads.isEmpty()||!looseName.isEmpty());
            if (createdHere) {
                name = uniqueGeneratedTitle(reads.isEmpty() ? looseName : name, {});
                pid = createDocument(name);
            }
            QString id = newId();
            auto st = style;
            auto childAttachments=att;
            const auto homeParent=db.get("jobs",m.value("homeManagerId").toString());
            const auto frozenBatch=homeParent.value("homeScopeAtSend").toObject().value("selectedVideoBatchStyle").toObject();
            if(!frozenBatch.isEmpty()&&createdHere&&batch&&reads.size()==1){
                st=frozenBatch;
                childAttachments=QJsonArray{};
                const auto path=QFileInfo(reads.first()).canonicalFilePath();
                for(auto v:att){const auto a=v.toObject();
                    if(a.value("kind")=="video"&&QFileInfo(a.value("path").toString()).canonicalFilePath()==path)childAttachments.append(v);
                }
                require(childAttachments.size()==1,"批量委派素材范围未核对");
            }
            const auto directoryBatch=HomeDirectoryBatch::sent(homeParent);
            QJsonObject directoryInput;
            if(!directoryBatch.isEmpty()){
                require(createdHere&&batch&&reads.size()==1,"目录批量仅支持各自新建草稿。");
                directoryInput=HomeDirectoryBatch::childInput(homeParent,reads.first());
                require(!directoryInput.isEmpty(),"原片范围已变化。");
                st=HomeDirectoryBatch::style();childAttachments=QJsonArray{directoryBatch.value("attachment")};
            }
            auto doc = db.get("documents", pid);
            for (const QString &dim : {"writing", "pace", "voice"}) {
                const auto link = doc[dim + "StyleId"].toString();
                if (requestedStyle || st.isEmpty() || link.isEmpty())
                    continue;
                copyStyleDimension(st, styleConfig(link), dim);
            }
            const auto assignedRoute = m["assignedEditorConnectionId"].toString();
            const auto assignedConnection = s == "home" && assignedRoute.isEmpty() ? editorConnectionFor(pid, cid) : cid;
            const auto model = s == "home" && assignedRoute.isEmpty() &&
                (assignedConnection != cid || !prefs["editorProjectRoutes"].toObject().value(pid).isUndefined())
                ? chatModel(assignedConnection, false, pid)
                : m["requestedModel"].toString(chatModel(cid, false, pid));
            QJsonObject j{
                {"id", id},
                {"scope", s},
                {"projectId", pid},
                {"messageId", mid},
                {"name", name},
                {"batchId", bid},
                {"batch", !bid.isEmpty()},
                {"sourcePaths", QJsonArray::fromStringList(reads)},
                {"sourcePath", reads.value(0)},
                {"guides", earlyGuides},
                {"attachments", childAttachments},
                {"prompt", prompt},
                {"sourceStudy", !m["analysisOnly"].toBool() && !m["nameFromContent"].toBool() && requestsFilmStudy(prompt, doc)},
                {"sceneNarration", needsSceneDescriptions(prompt)},
                {"requestedSkillId", m["skillId"].toString("auto")},
                {"connectionId", assignedConnection},
                {"requestedModel", model},
                {"homeManagerId", m["homeManagerId"]},
                {"style", st},
                {"playheadMs", m["playheadMs"]},
                {"selectedClipId", m["selectedClipId"]},
                {"selectedClipIds", m["selectedClipIds"]},
                {"status", "queued"},
                {"phase", "等待处理"},
                {"stage", "prepare"},
                {"progress", 0.0},
                {"autoName", automatic},
                {"wantsExport", !m["nameFromContent"].toBool() && !m["analysisOnly"].toBool() && !suppressExport(prompt) &&
                    (batch || !m["exportOptions"].toObject().isEmpty() || containsAny(prompt, {"导出", "输出成品", "export"}))},
                {"createdAt", nowISO()}};
            if(m["typedIntentKey"].isString()){
                j["typedIntentKey"]=m["typedIntentKey"];
                j["stage"]="plan";j["sourceStudy"]=false;j["sceneNarration"]=false;
                j["requiresTimelineEdit"]=true;j["wantsExport"]=false;j["autoName"]=false;
            }
            if(m["creativeIntentKey"].isString()){
                const auto basis=db.get("creativeIntentBases",m["creativeIntentKey"].toString());
                j["creativeIntentKey"]=m["creativeIntentKey"];j["stage"]="creative_prepare_proof";
                if(basis["readEvidenceScope"].isObject())j["readEvidenceScope"]=basis["readEvidenceScope"];
                j["sourceStudy"]=true;j["requiresTimelineEdit"]=true;j["wantsExport"]=basis["exportAllowed"];j["autoName"]=false;
            }
            if(m["ownerProjectRoute"].isObject())j["ownerProjectRoute"]=m["ownerProjectRoute"];
            if(FiniteSourceFresh::required(m))j["finiteSourceFreshAtSend"]=m.value("finiteSourceFreshAtSend");
            if(m.contains(FiniteSourceFresh::standardKey))j[FiniteSourceFresh::standardKey]=m.value(FiniteSourceFresh::standardKey);
            if (m.value("localProjectAtSend").isObject()) j["localProjectAtSend"]=m.value("localProjectAtSend");
            if(m.value("providerWholeScopeAtSend").isObject()){
                j["providerWholeScopeAtSend"]=m.value("providerWholeScopeAtSend");
                if(m.contains("singleVisionAtSend"))j["singleVisionAtSend"]=m.value("singleVisionAtSend");
                if(m.contains("sourceUnderstandingPlanAtSend")){
                    j["sourceUnderstandingPlanAtSend"]=m.value("sourceUnderstandingPlanAtSend");
                    j["stage"]="plan";
                }
                if(ProviderWholeScope::emptyCreative(m)){
                    j["emptyCreativeV2Required"]=true;j["requiresTimelineEdit"]=true;j["adviceOnly"]=false;
                    j["autoName"]=false;j["sourceStudy"]=false;j["sceneNarration"]=false;j["wantsExport"]=false;
                    j["verifiedEditing"]=false;
                }
                if(m.value("providerWholeScopeAtSend").toObject().value("selectedStyleHash").isString()){
                    j["wholeSelectedStyleRequired"]=true;j["requiresTimelineEdit"]=true;j["adviceOnly"]=false;j["autoName"]=false;
                }
                // W7 whole visual selection consumes visual observations,
                // not every original audio track. The existing explicit
                // speech-coverage/narration obligations remain separate.
                const auto whole=TurnExecutionContract::inspect(prompt);
                const auto positive=whole.currentActions;
                if(!ObservationNeed::matches(positive,"(?:原话|发言|口播内容|台词|对白|说话内容|原声内容|转录|听写|克隆|配音|旁白|解说|讲解)")){
                    j["sourceStudy"]=false;j["sceneNarration"]=false;
                }
                if(m.value("providerWholeScopeAtSend").toObject().value("constraints").toObject().value("noExport").toBool())
                    j["wantsExport"]=false;
            }
            if(m.value("providerWholeClarification").isObject())j["providerWholeClarification"]=m.value("providerWholeClarification");
            if(m.value("ownerLocator").isObject())j["ownerLocator"]=m.value("ownerLocator");
            if(m.value("detachedGuidance").isObject())j["detachedGuidance"]=m.value("detachedGuidance");
            if (m.value("scopeAtSend").isObject()) {
                j["scopeAtSend"]=m.value("scopeAtSend");
                if(m["scopeAtSend"].toObject()["exactLegacyPlan"].isObject()&&!m.contains("typedIntentKey")&&!m.contains("creativeIntentKey")){
                    // The fully consumed owner grammar asks only geometry.
                    // Do not inherit a heuristic whole-film/ASR obligation.
                    // Actual exact plan/source/CAS are reverified at advance.
                    j["sourceStudy"]=false;j["sceneNarration"]=false;j["autoName"]=false;j["wantsExport"]=false;
                }
            }
            if(m["turnExecutionContract"].isObject()){
                const auto turn=m["turnExecutionContract"].toObject();
                j["turnExecutionContract"]=turn;
                if(TurnExecutionContract::selectedStyle(turn)&&
                   m.value("providerWholeScopeAtSend").toObject().value("constraints").toObject().value("emptyBinStarter")!=true){
                    j["selectedStyleProof"]=m.value("selectedStyleProof").toObject();
                    j["sourceStudy"]=false;j["sceneNarration"]=false;j["requiresTimelineEdit"]=true;
                    j["wantsExport"]=false;j["autoName"]=false;
                }
                if(TurnExecutionContract::presentEdit(turn)&&!j.contains("creativeIntentKey")&&!ProviderWholeScope::pending(j)){
                    const auto action=TurnExecutionContract::inspect(prompt).currentActions;
                    if(!action.isEmpty()&&!needsSceneDescriptions(action))j["sceneNarration"]=false;
                }
                if(TurnExecutionContract::noMedia(turn)&&!j.contains("creativeIntentKey")&&!ProviderWholeScope::pending(j)){
                    j["sourceStudy"]=false;j["sceneNarration"]=false;
                    if(TurnExecutionContract::dialogue(turn)||turn.value("kind")=="clarify"){
                        j["requiresTimelineEdit"]=false;j["autoName"]=false;j["wantsExport"]=false;
                        if(!j.contains("typedIntentKey"))j["stage"]="plan";
                    }
                }
                if(m["sourceScopeCertificate"].isObject()){
                    j["sourceScopeCertificate"]=m["sourceScopeCertificate"];
                    if(m["sourceScopeCertificate"].toObject().value("kind")=="read"){
                        j["sceneNarration"]=false;j["requiresTimelineEdit"]=false;j["wantsExport"]=false;j["autoName"]=false;
                    }else if(m["sourceScopeCertificate"].toObject().value("kind")=="finite_visual"){
                        j["sourceStudy"]=false;j["sceneNarration"]=false;
                        if(SourceScope::finiteDirectional(j.value("sourceScopeCertificate").toObject(),turn)){
                            j["requiresTimelineEdit"]=true;j["wantsExport"]=false;j["autoName"]=false;
                        }
                    }
                }
            }
            if(m.value("retryBinding").isObject()){
                j["retryBinding"]=m["retryBinding"];
                const auto feedback=m["retryBinding"].toObject()["feedback"].toString();
                if(!feedback.isEmpty())j["planFeedback"]=feedback;
                j["planValidationAttempts"]=0;
            }
            if (m["exportOptions"].isObject()) j["exportOptions"] = m["exportOptions"];
            if (m["nameFromContent"].toBool()) {
                j["nameFromContent"] = true;
                j["titleConnectionId"] = m["titleConnectionId"];
                j["titleModel"] = m["titleModel"];
            }
            if (m["analysisOnly"].toBool()) {
                j["analysisOnly"] = true;
                j["analysisRequest"] = m["analysisRequest"];
                j["stage"] = "analyze";
                if(m.contains("longSourceNativeVersion")){
                    j["longSourceNativeVersion"]=m.value("longSourceNativeVersion");
                    j["longSourceNativePreviewFingerprint"]=m.value("longSourceNativePreviewFingerprint");
                    // Native read-only work has no planner to generate an
                    // empty command list. Emit the strict job schema here.
                    j["commands"]=QJsonArray{};
                    j["manager"]=false;
                }
                if(m.contains("sourceUnderstandingQueue")){
                    j["sourceUnderstandingQueue"]=m.value("sourceUnderstandingQueue");
                    j["adviceOnly"]=true;j["autoName"]=false;j["requiresTimelineEdit"]=false;j["wantsExport"]=false;
                }
                if(m.contains("manualSourceUnderstanding")){
                    j["manualSourceUnderstanding"]=m.value("manualSourceUnderstanding");
                    j["adviceOnly"]=true;j["autoName"]=false;j["requiresTimelineEdit"]=false;j["wantsExport"]=false;
                }
            }
            if(!j.value("homeManagerId").toString().isEmpty()){
                // A Home editing dispatch is not an export authorization.
                // Standalone explicitly scoped exportProjects uses its own
                // native accepted step/saveExportTasks path. A future
                // compound edit+export needs its own full owner certificate.
                j["wantsExport"]=false;
                j["homeParentDispatchStep"]=dispatchStep;
                if(!directoryInput.isEmpty()){
                    j["homeDirectoryInput"]=directoryInput;
                    j["connectionId"]="local";j["requestedModel"]=chatModel("local",false);
                    j["autoName"]=false;j["wantsExport"]=directoryInput.value("intent").toObject().value("export");
                    j["sourceStudy"]=false;j["sceneNarration"]=false;j["verifiedEditing"]=false;
                    j["requiresTimelineEdit"]=true;j["adviceOnly"]=false;j["editGuardVersion"]=1;
                    j["expectedOutcomeEffects"]=QJsonArray{"voice"};
                    j["exportOptions"]=QJsonObject{{"directory",directoryInput.value("outputDirectory")}};
                }
                j["homeChildBasis"]=HomeScope::mintChild(db,j,dispatchStep,createdHere);
                if(!frozenBatch.isEmpty()&&createdHere&&batch&&reads.size()==1){j["autoName"]=false;j["wantsExport"]=false;}
                require(!j.value("homeChildBasis").toObject().isEmpty(),QStringLiteral("本轮委派目标或素材未核对。"));
            }
            if(!pairedOrigin.isEmpty()){
                require(mintedPairChild.isEmpty()&&normalRoleChildJob.isEmpty()&&j.value("stage")=="analyze"&&j.value("analysisOnly")==true&&
                    j.value("scope")==s&&j.value("projectId")==s&&j.value("requiresTimelineEdit")==false&&j.value("wantsExport")==false&&
                    j.value("messageId")==pairedOrigin.value("child")&&j.value("sourceUnderstandingQueue")==m.value("sourceUnderstandingQueue")&&
                    normalRoleChildCurrent(j.value("messageId").toString(),j.value("sourceUnderstandingQueue").toString())&&
                    db.get("normalDraftRoleHandoff/v1/childJob",id).isEmpty(),"素材识别授权已变化。");
                db.put("normalDraftRoleHandoff/v1/childJob",id,pairedOrigin);
                mintedPairChild=id;
            }
            db.put("jobs", id, j);
            db.put("jobHeads", id, jobSummary(j));
            if (!bid.isEmpty()) sessionBatchJobs.insert(id);
            if(flash)flashJob=id;
        };
        if (!targets.isEmpty())
            for (const auto &pid : targets)
                add(pid, files, db.get("projects", pid)["name"].toString(), false);
        else if (batch && !files.isEmpty()) {
            for (const auto &file : files)
                add({}, {file}, QFileInfo(file).completeBaseName(), true);
        } else
            add({}, files,
                files.isEmpty() ? QStringLiteral("项目助手") : QFileInfo(files.first()).completeBaseName(),
                !files.isEmpty());
        if (!m.contains("typedIntentKey")&&!m.contains("creativeIntentKey")&&autoMemory() && s != "home" && !containsAny(prompt, {"这批", "本批"})) {
            const auto preference = ManagerContext::preference(prompt);
            if (!preference.isEmpty() && ManagerContext::explicitMemory(prompt).isEmpty())
                remember(preference, containsAny(prompt, {"全局", "所有项目"}) ? "global" : s, "剪辑助手对话");
        }
        if (!dispatchStep.isEmpty())
            db.markApplied(dispatchStep);
    });
    if(flashRefused){stopUnstartedFlashOwner(s,mid,true);return;}
    if(flash && flashOriginRun==flashOwner && !flashJob.isEmpty()){
        flashOwner->job=flashJob;flashOwner->epoch=epochs.value(flashJob);
    }
    if(!pairedOrigin.isEmpty()){
        // Native ID is allocated by createJobs, never supplied by QML, old
        // history, a generated candidate or a later scan for any matching job.
        const auto minted=db.get("jobs",mintedPairChild);
        if(mintedPairChild.isEmpty()||minted.value("status")!="queued"||minted.value("stage")!="analyze"||
           !bindNormalRoleDispatched(minted)){
            revokeNormalRole();return;
        }
        normalRoleChildJob=mintedPairChild;
    }
    // A current-turn directory batch grants only the files in its own
    // durable certificate. It is not an Add Source preference.
    if(HomeDirectoryBatch::sent(db.get("jobs",m.value("homeManagerId").toString())).isEmpty())
        for (auto a : att) {
            auto path = a.toObject()["path"].toString();
            if (!path.isEmpty())
                saveSource(path);
        }
    emit libraryChanged();
    emit conversationChanged();
    emit jobsChanged();
    pump();
}
void Studio::updateJob(QJsonObject j,const QJsonArray&deferredGuidance) {
    const bool flashDone=j.value("status")=="completed" && j.value("stage")=="execute" && flashOriginRequired(j);
    if(flashOriginRun && !flashOriginRun->job.isEmpty() && flashOriginRun->job==j.value("id").toString() &&
       j.value("status")!="running" && !flashDone) flashOriginRun.reset();
    if(flashOriginRequired(j) && QStringList{"failed","paused","cancelled"}.contains(j.value("status").toString()) &&
       db.hasRoundEdits(j.value("projectId").toString(),j.value("id").toString())){
        j.remove("outcomeVerified");j["outcomeNotVerified"]=true;j["outcomePartial"]=true;
        j["wantsExport"]=false;j["phase"]="草稿已保存，待核对";
    }
    if(!selectedVoiceGainSelectionLease.isEmpty()&&
       j.value("scopeAtSend").toObject().value(SelectedVoiceGain::selectionKey)==selectedVoiceGainSelectionLease&&
       QStringList{"completed","failed","cancelled","paused","awaiting_input"}.contains(j.value("status").toString()))
        selectedVoiceGainSelectionLease.clear();
    if(j.contains("longSourceNativeVersion")&&QStringList{"completed","failed","cancelled","paused","awaiting_input"}.contains(j.value("status").toString()))
        longSourceNativeOwnerConfigs.remove(j.value("messageId").toString());
    if(QStringList{"completed","failed","cancelled","paused","awaiting_input"}.contains(j.value("status").toString()))
        cancelPendingProposalProof("delegated-owner/"+j.value("id").toString());

    if(FiniteSourceFresh::required(j)&&QStringList{"completed","failed","cancelled","paused","awaiting_input"}.contains(j.value("status").toString()))
        FiniteSourceFresh::revoke(j);
    if(FiniteTiming::requested(j)&&QStringList{"completed","failed","cancelled","paused","awaiting_input"}.contains(j.value("status").toString())){
        FiniteTiming::revoke(j);
        if(j.value("status")=="completed")require(FiniteTiming::committed(db,j),"片段保存待核对。");
        else if(db.hasRoundEdits(j.value("projectId").toString(),j.value("id").toString())){
            j["outcomePartial"]=true;j["outcomeNotVerified"]=true;j.remove("outcomeVerified");j["wantsExport"]=false;
            j["phase"]=FiniteTiming::committed(db,j)?QStringLiteral("已停止，草稿已保存"):QStringLiteral("已有写入，待核对");
        }
    }
    if(FiniteArtifact::requested(j)&&QStringList{"completed","failed","cancelled","paused","awaiting_input"}.contains(j.value("status").toString())){
        FiniteArtifact::revoke(j);
        if(j.value("status")=="completed")require(FiniteArtifact::committed(db,j),"文字标签保存待核对。");
        else if(db.hasRoundEdits(j.value("projectId").toString(),j.value("id").toString())){
            j["outcomePartial"]=true;j["outcomeNotVerified"]=true;j.remove("outcomeVerified");j["wantsExport"]=false;
            j["phase"]=FiniteArtifact::committed(db,j)?QStringLiteral("已停止，草稿已保存"):QStringLiteral("已有写入，待核对");
        }
    }
    j["updatedAt"] = nowISO();
    const QString id = j["id"].toString();
    const auto previous = db.get("jobHeads", id);
    db.transaction([&] {
        if(flashDone){
            const auto old=db.get("jobs",id);
            require(flashOriginCommitCurrent(j) && j.value("outcomeVerified")==true &&
                old.value("id")==id && old.value("commands")==j.value("commands") && old.value("guides").toArray().isEmpty() &&
                old.value("singleVisionAtSend")==j.value("singleVisionAtSend") &&
                !flashOriginStepReceipt(old,1).isEmpty(),"草稿已保存，待核对。");
        }
        if(SelectedVoiceGain::marked(j)&&
           (j.value("status")=="running"||j.value("status")=="completed"||j.value("status")=="failed")){
            const auto old=db.get("jobs",id);
            const bool running=j.value("status")=="running";
            require(((running&&activeJobs.contains(id)&&old.value("status")=="queued")||
                     ((!running||activeJobs.contains(id))&&old.value("status")=="running"))&&
                old.value("scopeAtSend")==j.value("scopeAtSend")&&old.value("messageId")==j.value("messageId")&&
                old.value("projectId")==j.value("projectId"),"配音任务已停止或变化。");
        }
        if(j.value("status")=="running"&&SourceUnderstandingCatalog::selectedJobReserved(db,id,j)){
            const auto old=db.get("jobs",id);
            require(deferredGuidance.isEmpty()&&selectedRecognitionCurrent(old.value("messageId").toString(),
                old.value("sourceUnderstandingQueue").toString(),id)&&selectedRecognitionJobIdentity(j)==selectedRecognition.jobIdentity&&
                (!j.contains("analysisAssetId")||selectedRecognition.sources.contains(j.value("analysisAssetId").toString())),
                "素材识别授权已变化。");
        }
        if(!deferredGuidance.isEmpty()){
            const auto durable=db.get("jobs",id),doc=db.get("documents",j.value("projectId").toString());
            const auto pid=j.value("scope").toString();
            require(GuidanceLifecycle::plainUnwritten(db,durable)&&GuidanceLifecycle::originalCurrent(db,durable,doc)&&
                durable.value("guides")==deferredGuidance&&j.value("guides").toArray().isEmpty()&&
                j.value("status")=="running"&&j.value("stage")=="execute"&&!j.value("commands").toArray().isEmpty(),
                "引导或有效原方案已变化");
            QSet<QString> seen;QJsonArray deferredIds;
            for(auto value:deferredGuidance){
                const auto gid=value.toObject().value("id").toString();
                const auto owner=db.get("chat/"+pid,gid);
                if(gid==j.value("messageId")||seen.contains(gid)||owner.value("role")!="user"||owner.value("status")!="steering")continue;
                seen.insert(gid);deferredIds.append(gid);
                setMessageStatus(pid,gid,"stopped");
                // Explicit local question, linked to the real guide. Never
                // claim it was carried out or reuse a changed draft.
                recordMessage(pid,{{"id","guidance-deferred/"+id+"/"+gid},{"role","assistant"},{"status","done"},
                    {"replyTo",gid},{"terminalKind","question"},{"text","原方案继续执行，引导需在完成后重新确认。"}});
            }
            j["deferredGuidanceIds"]=deferredIds;
        }
        if(j.contains("sourceClock16Receipt")&&
           (j.value("status")!="completed"||!sourceClock16TerminalAllowed(j)))
            j.remove("sourceClock16Receipt");
        db.put("jobs", id, j);
        db.put("jobHeads", id, FiniteTiming::requested(j)?without(jobSummary(j),{"finiteTimingAtSend"}):jobSummary(j));
    });
    if(j.value("manualSourceUnderstanding").toObject().contains("sourceClock16RuntimeFingerprint")&&
       QStringList{"completed","failed","cancelled","paused","awaiting_input"}.contains(j.value("status").toString()))
        retireSourceClock16Owner(j.value("messageId").toString());
    if(!deferredGuidance.isEmpty())emit conversationChanged();
    if (j["status"] != previous["status"] || j["stage"] != previous["stage"]) {
        Diagnostics::record("job.state", {{"jobId", Diagnostics::id(j["id"])}, {"projectId", Diagnostics::id(jobSummary(j)["projectId"])},
                            {"stage", j["stage"]}, {"status", j["status"]}, {"commandIndex", j["index"].toInt()},
                            {"commandCount", j["commands"].toArray().size()}});
    }
    // finishJob emits jobsChanged after the owner/reply writes. Do not expose
    // a synchronous re-entry point between this saved head and that pair.
    if(flashDone){flashOriginRun.reset();return;}
    // Missing and explicit null are the same for Flash progress. A false
    // step change must not reenter prepare/plan between two writes.
    if (j["status"] != previous["status"] || j["stage"] != previous["stage"] ||
        (flashOriginRequired(j)
            ? (j.value("index").toInteger(-1)!=previous.value("index").toInteger(-1) ||
               j.value("activityStepId").toString()!=previous.value("activityStepId").toString())
            : (j["index"] != previous["index"] || j["activityStepId"] != previous["activityStepId"]))) {
        emit jobsChanged();
    } else if (!jobProgressTimer.isActive()) {
        jobProgressTimer.start();
    }
}
void Studio::queueSelectedVoiceGainContinuation(std::function<void()> next) {
    if(pumping){selectedVoiceGainContinuations.append(std::move(next));return;}
    QTimer::singleShot(0,this,[this,next=std::move(next)]() mutable {
        // A synchronous UI signal can enter a nested event loop during
        // another pump. Defer to its exit, rather than polling or reentering.
        if(pumping){selectedVoiceGainContinuations.append(std::move(next));return;}
        next();
    });
}

void Studio::retireSelectedVoiceGainAndContinue(const QString &id) {
    // Only an internal authorization refusal may release the next turn.
    // Explicit Stop/pause and the cold retirement paths still use stopJob.
    const auto job=db.get("jobs",id);
    if(job.value("status")!="queued"&&job.value("status")!="running")return;
    const auto scopeId=job.value("scope").toString(),owner=job.value("messageId").toString();
    const auto epoch=epochs.value(id)+1;
    stopJob(id,false,true);
    if(scopeId.isEmpty()||scopeId=="home"||scopeId=="export"||shuttingDown||activeJobs.contains(id)||
       epochs.value(id)!=epoch)return;
    queueSelectedVoiceGainContinuation([this,id,scopeId,owner,epoch]{
        safe([&]{
            if(shuttingDown||activeJobs.contains(id)||epochs.value(id)!=epoch||
               db.get("paused",scopeId).value("value").toBool())return;
            const auto retired=db.get("jobs",id);
            if(retired.value("status")!="cancelled"||retired.value("scope")!=scopeId||
               retired.value("messageId")!=owner)return;
            pump();
            // Obtain the real next head only now; apply its normal owner
            // and admission checks, without carrying any retired witness.
            dispatchNext(scopeId);
        });
    });
}

void Studio::pump() {
    if (pumping || shuttingDown)
        return;
    pumping = true;
    const auto finishPumping=[&]{
        pumping=false;
        QList<std::function<void()>> deferred;
        deferred.swap(selectedVoiceGainContinuations);
        for(auto &next:deferred)queueSelectedVoiceGainContinuation(std::move(next));
    };
    try {
        const auto heads = db.list("jobHeads");
        int editing = 0;
        bool managing = false;
        QHash<QString, int> runningByMessage;
        QSet<QString> busyProjects;
        QList<QJsonObject> waiting;
        for (const auto &v : heads) {
            auto j = v.toObject();
            if (activeJobs.contains(j["id"].toString())) {
                if (j["manager"].toBool())
                    managing = managing || j["stage"] != "awaitAnalysis";
                else {
                    ++editing;
                    ++runningByMessage[j["messageId"].toString()];
                    const auto project = j["projectId"].toString();
                    if (!project.isEmpty()) busyProjects.insert(project);
                }
            } else if (j["status"] == "queued" && !db.get("paused", j["scope"].toString())["value"].toBool())
                waiting.append(j);
        }
        auto start = [&](const QJsonObject &head) -> bool {
            const auto id = head["id"].toString();
            auto job = db.get("jobs", id);
            const auto startScope=job.value("scope").toString();
            if(shuttingDown||activeJobs.contains(id)||job.value("status")!="queued"||
               db.get("paused",startScope).value("value").toBool())return false;
            // Cold recovery already handled intact plans. A remaining
            // queued marker is a veto, not a request to stop or replay.
            if (id.isEmpty() || job.value("id") != id || db.get("jobHeads", id) != head ||
                head.contains("ordinarySelectedPlanVersion") || selectedPlanReserved(id)) return false;
            const auto startOwner=db.get("chat/"+startScope,job.value("messageId").toString());
            if(SelectedVoiceGain::reserved(db,startScope,job,startOwner)&&
               !SelectedVoiceGain::witnessed(job,selectedVoiceGainSelectionLease)){
                retireSelectedVoiceGainAndContinue(id);return false;
            }
            if(SourceUnderstandingCatalog::selectedJobReserved(db,id,job)||SourceUnderstandingCatalog::selectedJobReserved(db,id,head)){
                const auto mid=job.value("messageId").toString(),queue=job.value("sourceUnderstandingQueue").toString();
                if(job.value("status")!="queued"||!selectedRecognitionCurrent(mid,queue,id)||!selectedRecognitionPhysicalCurrent()){
                    stopSelectedRecognition(mid,id);return false;
                }
            }
            const auto epoch=epochs.value(id);
            activeJobs.insert(id);
            job["status"] = "running";
            const bool home = job["manager"].toBool();
            auto connection = job["connectionId"].toString();
            if (connection.isEmpty()) {
                connection = home ? managerConnectionId() : activeConnectionId();
                job["connectionId"] = connection;
            }
            if (!job.contains("requestedModel"))
                job["requestedModel"] = chatModel(connection, home);
            updateJob(job);
            // jobsChanged can synchronously stop this job before start()
            // returns. It no longer owns an editing or manager slot.
            if(shuttingDown||!activeJobs.contains(id)||epochs.value(id)!=epoch||
               db.get("jobs",id).value("status")!="running")return false;
            queueAdvance(id);
            return true;
        };
        for (const auto &j : std::as_const(waiting)) {
            if (!j["manager"].toBool() || (managing && j["stage"] != "awaitAnalysis"))
                continue;
            if(start(j))managing = managing || j["stage"] != "awaitAnalysis";
        }
        const int capacity = editCapacity(QThread::idealThreadCount(), physicalMemoryBytes());
        while (editing < qMin(capacity,filmParallel())) {
            auto next = waiting.end();
            for (auto it = waiting.begin(); it != waiting.end(); ++it) {
                if (it->value("manager").toBool() || busyProjects.contains(it->value("projectId").toString()))
                    continue;
                if (next == waiting.end() || runningByMessage.value(it->value("messageId").toString()) <
                                             runningByMessage.value(next->value("messageId").toString()))
                    next = it;
            }
            if (next == waiting.end())
                break;
            if(start(*next)){
                ++editing;
                ++runningByMessage[next->value("messageId").toString()];
                const auto project = next->value("projectId").toString();
                if (!project.isEmpty()) busyProjects.insert(project);
            }
            waiting.erase(next);
        }
    } catch (...) {
        finishPumping();
        throw;
    }
    finishPumping();
}
void Studio::queueAdvance(const QString &id, int ms) {
    const auto epoch = epochs.value(id);
    QTimer::singleShot(ms, this, [this, id, epoch] {
        if (epochs.value(id) != epoch || !activeJobs.contains(id))
            return;
        try {
            advance(id);
        } catch (const std::exception &e) {
            // A synchronous slot inside advance() may have stopped this
            // epoch. Its exception is not authority to overwrite Stop.
            if(!shuttingDown&&activeJobs.contains(id)&&epochs.value(id)==epoch)
                failJob(id, QString::fromUtf8(e.what()));
        }
    });
}
void Studio::beginTimelineRebuild(QJsonObject &job) {
    const auto target = job["projectId"].toString(), id = job["id"].toString();
    const auto original = db.get("documents", target);
    require(!original.isEmpty(), "找不到要重剪的草稿");
    auto draft = without(original, {"markers", "workRange", "exportSegments"});
    QJsonArray imports;
    for (const auto &value : original["assets"].toArray())
        if (Edit::isImportedAsset(value.toObject())) imports.append(value);
    draft["id"] = id;
    draft["internalTimelineDraft"] = true;
    draft["revision"] = 0;
    draft["clips"] = QJsonArray{};
    draft["assets"] = imports;
    job["projectId"] = id;
    job["timelineRebuild"] = true;
    job["timelineRebuildTarget"] = target;
    job["timelineRebuildBaseRevision"] = original["revision"];
    job["sourceStudy"] = true;
    job["sceneNarration"] = true;
    job["playheadMs"] = 0;
    job.remove("selectedClipId");
    job.remove("selectedClipIds");
    // The privacy receipt is created atomically alongside the actual
    // legacy native scratch. Do not use editIntent's prior-chat expansion
    // as the current owner source authorization.
    const auto ownerPrompt=job.value("prompt").toString();
    const auto outboundProof=ProviderRebuild::freeze(job,draft,ProviderRebuild::inputs(db,job),
        requestsTimelineRebuild(ownerPrompt)&&!ProviderRequest::privateText(ownerPrompt));
    if(!outboundProof.isEmpty())job["providerRebuildScope"]=outboundProof;
    else job.remove("providerRebuildScope");
    Edit::updateFrameRate(draft);
    db.transaction([&] {
        // Seal the actual current public document, source/import identities
        // and scratch initial state with the scratch creation, not a later
        // model plan or an already-modified public project.
        const auto basis=LegacyPublication::freeze(db,job,draft);
        require(!basis.isEmpty(),"原片或重剪范围待核对，原草稿未改动");
        job["legacyPublicationBasisHash"]=LegacyPublication::hash(basis);
        db.put(LegacyPublication::basisSpace,id,basis);
        db.saveDocument(draft);
        db.put("jobs", id, job);
        db.put("jobHeads", id, jobSummary(job));
    });
    Diagnostics::record("timeline_rebuild.started", {{"jobId", Diagnostics::id(id)},
        {"projectId", Diagnostics::id(target)}, {"assetCount", imports.size()}, {"oldClipCount", original["clips"].toArray().size()}});
}

void Studio::advance(const QString &id) {
    if(selectedPlanReserved(id))return;
    if (shuttingDown || !activeJobs.contains(id) || workers.contains(id) || cliWorkers.contains(id) || videoTasks.contains(id))
        return;
    auto j = db.get("jobs", id);
    if (j["status"] != "running")
        return;
    const QString stage = j["stage"].toString();
    if(j.value("filmVersion")==1 && stage!="export") { filmStep(j); return; }
    if(flashOriginRequired(j) && QStringList{"prepare","analyze","plan"}.contains(stage) &&
       !flashOriginJobOwnerCurrent(j)){
        failJob(id,QStringLiteral("在线首剪会话已变化，请重新发起。"));return;
    }
    const auto roleSemanticOwner=db.get("chat/"+j.value("scope").toString(),j.value("messageId").toString());
    const bool localVoiceGain=SelectedVoiceGain::marked(j)||SelectedVoiceGain::marked(roleSemanticOwner);
    if(SelectedVoiceGain::reserved(db,j.value("scope").toString(),j,roleSemanticOwner)&&!localVoiceGain){
        // Even an older, already staged command cannot be re-executed or
        // request a model. Stop preserves any existing native receipt.
        retireSelectedVoiceGainAndContinue(id);return;
    }
    if(localVoiceGain){
        const auto pid=j.value("projectId").toString(),connection=j.value("connectionId").toString();
        const auto commands=j.value("commands").toArray();
        const auto sid=commands.size()==1?commands.first().toObject().value("stepId").toString():QString{};
        const bool saved=stage=="execute"&&SelectedVoiceGain::writeEvidence(db,j)==SelectedVoiceGain::WriteEvidence::Receipt;
        const bool preplan=(stage=="prepare"||stage=="plan")&&commands.isEmpty()&&!j.contains("scopeBoundSteps");
        const bool nativeStep=(stage=="execute"||stage=="finite_source_fresh_proof")&&
            !sid.isEmpty()&&commands.size()==1&&j.value("scopeBoundSteps").toArray().size()==1&&
            without(commands.first().toObject(),{"stepId"})==
                j.value("scopeAtSend").toObject().value("exactLegacyPlan").toObject().value("command").toObject();
        const bool conflicting=OwnerAuthorityExclusive::family(j,roleSemanticOwner)!=OwnerAuthorityExclusive::Family::None||
            OwnerAuthorityExclusive::any(j,roleSemanticOwner,{"typedIntentKey","creativeIntentKey","providerWholeScopeAtSend",
                "currentTimelineEvidenceAtSend","recognizedMaterialReadAtSend","sourceUnderstandingPlanAtSend",
                "sourceUnderstandingQueue","manualSourceUnderstanding","localProjectAtSend","retryBinding"})||
            StandardConsultation::marked(j,roleSemanticOwner)||j.value("manager").toBool()||j.value("batch").toBool()||
            j.value("analysisOnly").toBool()||j.value("wantsExport").toBool();
        if(conflicting||!SelectedVoiceGain::noGuides(j)||!SelectedVoiceGain::noGuides(roleSemanticOwner)||
           !(preplan||nativeStep)||(!saved&&
           (current.value("id")!=pid||!SelectedVoiceGain::current(j,roleSemanticOwner,db.get("documents",pid),
               scope(),selection,clipSelection,selectedVoiceGainSelectionLease)||connection!=activeConnectionId()||
            db.get("connections",connection).value("kind")!="api"||db.get("paused",pid).value("value").toBool()||
            !ProjectRoute::jobValid(db,j)))){
            Diagnostics::record("edit.selected_voice_gain",{{"jobId",Diagnostics::id(id)},{"status","refused"},
                                {"reason","selection_or_scope_changed"}},Diagnostics::Level::Warning);
            retireSelectedVoiceGainAndContinue(id);return;
        }
    }
    const auto readMonitor=currentTimelineEvidenceMonitors.value(id);
    if(RecognizedMaterialReadHost::ordinaryMarked(db,j,roleSemanticOwner)||(readMonitor&&!readMonitor->ownerAdmissionHash.isEmpty())){
        // Durable deny markers may route a cold or altered job here, but
        // only the RAM seal created by fresh send() allows a file read.
        beginRecognizedMaterialRead(j);return;
    }
    if(j.value("localEvidenceOnly")==true||Read::ordinaryShapeReserved(db,j["scope"].toString(),j["prompt"].toString())){
        // Pre-existing or retried generic jobs cannot use this exact
        // local syntax to send a provider request. No RAM read was minted.
        j["localEvidenceOnly"]=true;
        auto owner=roleSemanticOwner;
        if(!owner.isEmpty()){
            owner["localEvidenceOnly"]=true;
            db.put("chat/"+j["scope"].toString(),owner["id"].toString(),owner);
        }
        db.put("jobs",id,j);
        completeDialogue(j,"请重新指定素材和时间。",true);return;
    }
    if(SourceUnderstandingCatalog::selectedJobReserved(db,id,j)||(normalRoleWorkerReservation(id)&8)){
        if(!selectedRecognitionCurrent(j.value("messageId").toString(),j.value("sourceUnderstandingQueue").toString(),id)){
            stopSelectedRecognition(j.value("messageId").toString(),id);return;
        }
        beginSourceUnderstandingQueue(j);return;
    }
    const auto normalChild=db.get("normalDraftRoleHandoff/v1/childOrigin",j.value("messageId").toString());
    const auto mint=db.get("normalDraftRoleHandoff/v1/childJob",id);
    if(!normalChild.isEmpty()||!mint.isEmpty()){
        if(normalRoleChildJob!=id||mint.isEmpty()||mint!=normalChild||stage!="analyze"||normalChild.value("parent")!=normalRoleJob||j.value("analysisOnly")!=true||
           j.value("requiresTimelineEdit")!=false||j.value("wantsExport")!=false||
           !normalRoleChildCurrent(j.value("messageId").toString(),j.value("sourceUnderstandingQueue").toString())){
            failJob(id,"素材识别授权已变化。");return;
        }
        // Veto only: all existing family/route/queue dispatch guards still run.
    }
    // No public marker can request this exception. With no process-local
    // role lease, including cold restart, the original blanket veto wins.
    if(id==normalRoleJob&&advanceNormalRoleOnly(j))return;
    if(SelectionIntentProposal::marked(db,j)||!db.get(SelectionIntentProposal::space,"job/"+id).isEmpty()){
        if(stage==SelectionIntentProposal::stage){beginReadOnlyIntentProposal(j);return;}
        failJob(id,"素材规划授权已变化。");return;
    }
    // Long-source native owner marker claims exclusively even if tampered
    // stage or another authority marker is present. Never generic fallback.
    const auto longQueue=j.value("sourceUnderstandingQueue").toString(roleSemanticOwner.value("sourceUnderstandingQueue").toString());
    const auto priorSemanticRun=SourceUnderstandingPlanProof::get(this,id);
    if(j.contains("longSourceNativeVersion")||roleSemanticOwner.contains("longSourceNativeVersion")||
       (!longQueue.isEmpty()&&!db.get("longSourceRecognition/v1/original",longQueue).isEmpty())){
        if(stage!="analyze"||!j.contains("sourceUnderstandingQueue")||StandardConsultation::marked(j,roleSemanticOwner)||
           j.contains(FiniteSourceFresh::standardKey)||roleSemanticOwner.contains(FiniteSourceFresh::standardKey)||
           OwnerAuthorityExclusive::family(j,roleSemanticOwner)!=OwnerAuthorityExclusive::Family::None||
           SourceUnderstandingPlanProof::marked(db,j)||j.contains("recognizedCreativeOwner")||roleSemanticOwner.contains("recognizedCreativeOwner")||
           pendingProposalProofs.contains("delegated-owner/"+id)||
           (priorSemanticRun&&priorSemanticRun->monitor&&!priorSemanticRun->monitor->ownerAdmissionHash.isEmpty())||
           j.contains("currentTimelineEvidenceAtSend")||roleSemanticOwner.contains("currentTimelineEvidenceAtSend")){
            failJob(id,"长视频识别授权待核对。");return;
        }
        beginLongSourceNativeQueue(j);return;
    }
    const auto delegatedPending=pendingProposalProofs.value("delegated-owner/"+id);
    const auto delegatedRun=SourceUnderstandingPlanProof::get(this,id);
    const auto delegatedMonitor=delegatedPending?delegatedPending:delegatedRun?delegatedRun->monitor:nullptr;
    // The ordinary action owns exactly one marked native job. Its durable
    // latch reserves the route even if either chat/job marker is removed.
    // Cold recovery never creates a replacement process-local permit.
    if(SourceUnderstandingPlanProof::ordinaryMarked(db,j)){
        const auto claim=j.value("recognizedCreativeOwner").toObject();
        const auto fail=[&]{j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
            j["wantsExport"]=false;updateJob(j);failJob(id,"草稿授权待核对，请重新发起。");};
        if(!ProviderWholeScope::ordinaryMode(claim)||!ProviderWholeScope::ordinarySubmitEnabled()||
           !ProviderWholeScope::ordinaryConsentValid(roleSemanticOwner,claim)||
           !SourceUnderstandingPlanProof::ordinaryCurrent(db,j,roleSemanticOwner)||
           !delegatedMonitor||delegatedMonitor->ownerAdmissionHash!=ScopeEvidence::snapshotHash(claim)||
           !delegatedCreativeAuthorityCurrent(delegatedMonitor)||
           OwnerAuthorityExclusive::family(j,roleSemanticOwner)!=OwnerAuthorityExclusive::Family::None||
           StandardConsultation::marked(j,roleSemanticOwner)||j.contains(FiniteSourceFresh::standardKey)||roleSemanticOwner.contains(FiniteSourceFresh::standardKey)||
           OwnerAuthorityExclusive::any(j,roleSemanticOwner,{"currentTimelineEvidenceAtSend","recognizedMaterialReadAtSend",
                "sourceUnderstandingQueue","manualSourceUnderstanding","longSourceNativeVersion","scopeAtSend",
                "typedIntentKey","creativeIntentKey","finiteTimingAtSend","finiteArtifactAtSend","sourceComposeContinuationVersion"})||
           !QStringList{"plan","execute"}.contains(stage)){fail();return;}
        if(stage=="plan"){beginSourceUnderstandingPlan(j);return;}
        advanceSourceUnderstandingExecution(j);return;
    }
    if(delegatedMonitor&&!delegatedMonitor->ownerAdmissionHash.isEmpty()){
        const auto claim=j.value("recognizedCreativeOwner").toObject();
        if(claim.value("mode")!="delegated_v1"||roleSemanticOwner.value("recognizedCreativeOwner")!=claim||
           ScopeEvidence::snapshotHash(claim)!=delegatedMonitor->ownerAdmissionHash||delegatedMonitor->cancelled.load()){
            j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
            j["wantsExport"]=false;updateJob(j);failJob(id,"委托选材授权待核对。");return;
        }
    }

    if(StandardConsultation::marked(j,roleSemanticOwner)){
        if(stage==StandardConsultation::stage){beginStandardConsultation(j);return;}
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
        j["wantsExport"]=false;updateJob(j);failJob(id,QStringLiteral("咨询依据待核对，请重新发起。"));return;
    }
    if(stage==StandardConsultation::stage){failJob(id,QStringLiteral("咨询依据缺失，请重新发起。"));return;}
    const auto routeLocalGain=[&]{
        if(localVoiceGain)
            Diagnostics::record("edit.selected_voice_gain",{{"jobId",Diagnostics::id(id)},{"status","native_candidate"}});
    };
    const bool standardSingle=j.contains(FiniteSourceFresh::standardKey)||roleSemanticOwner.contains(FiniteSourceFresh::standardKey);
    if(standardSingle){
        const auto pid=j.value("projectId").toString();const auto doc=db.get("documents",pid);
        auto reject=[&]{j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);
            j["wantsExport"]=false;updateJob(j);failJob(id,QStringLiteral("片段授权待核对，请重新发起。"));};
        if(!FiniteSourceFresh::standardCurrent(db,j,roleSemanticOwner)||
           OwnerAuthorityExclusive::family(j,roleSemanticOwner)!=OwnerAuthorityExclusive::Family::None||
           !QStringList{"prepare","plan","execute","finite_source_fresh_proof"}.contains(stage)){reject();return;}
        if(stage=="prepare"||stage=="plan"){
            // The claim is exclusive even on cold recovery or malformed
            // imported state. Never cross into the generic planner.
            if(scope()!=pid||current.value("id")!=pid||!j.value("commands").toArray().isEmpty()||
               j.contains("scopeBoundSteps")||!FiniteSourceFresh::ownerCurrent(this,db,j,doc)){reject();return;}
            const auto cmd=j.value("scopeAtSend").toObject().value("exactLegacyPlan").toObject().value("command").toObject();
            routeLocalGain();
            acceptCommands(j,QJsonObject{{"commands",QJsonArray{cmd}}},false);return;
        }
    }
    const auto family=OwnerAuthorityExclusive::family(j,roleSemanticOwner);
    using Family=OwnerAuthorityExclusive::Family;
    if(family==Family::Conflict){
        j.remove("outcomeVerified");j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
        j["wantsExport"]=false;updateJob(j);failJob(id,"本轮授权冲突，请重新发起。");return;
    }
    if(family==Family::Compound){
        if(stage=="compound_prepare"){beginLegacyCompound(j);return;}
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
        j["wantsExport"]=false;updateJob(j);failJob(id,"请重新核对多片段修改。");return;
    }
    const bool roleSemanticMarked=OwnerAuthorityExclusive::semanticMarked(j,roleSemanticOwner);
    if(roleSemanticMarked){
        const bool same=j.value("roleSkeletonAuthority").isObject()&&
            j.value("roleSkeletonAuthority")==roleSemanticOwner.value("roleSkeletonAuthority")&&
            j.value("roleSkeletonDestination")==roleSemanticOwner.value("roleSkeletonDestination")&&
            j.value("roleSkeletonAccepted")==roleSemanticOwner.value("roleSkeletonAccepted")&&
            j.value("roleCompositionV2OwnerGrant")==roleSemanticOwner.value("roleCompositionV2OwnerGrant");
        if(same&&stage=="role_skeleton_prepare"&&!j.contains("roleCompositionV2OwnerGrant")&&!j.contains("roleSkeletonAccepted")){
            beginRoleCompositionSemantic(j);return;
        }
        if(!same||stage!="role_composition_prepare"||!j.contains("roleCompositionV2OwnerGrant")||!j.contains("roleSkeletonAccepted")){
            j.remove("outcomeVerified");j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
            j["wantsExport"]=false;updateJob(j);failJob(id,"请重新发起素材编排。");return;
        }
    }
    if(family==Family::RoleComposition){
        if(stage=="role_composition_prepare"){beginRoleCompositionV2(j);return;}
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
        j["wantsExport"]=false;updateJob(j);failJob(id,"请重新发起素材编排。");return;
    }
    if(family==Family::MixedComposition){
        if(stage=="plan"&&j.value("mixedCompositionVersion")==1&&roleSemanticOwner.value("mixedCompositionVersion")==1){beginMixedComposition(j);return;}
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
        j["wantsExport"]=false;updateJob(j);failJob(id,"请重新发起素材编排。");return;
    }
    if(j.contains("currentTimelineEvidenceAtSend")||db.get("chat/"+j.value("scope").toString(),j.value("messageId").toString()).contains("currentTimelineEvidenceAtSend")){
        beginCurrentTimelineEvidence(j);return;
    }
    if(SourceUnderstandingPlanProof::marked(db,j)){
        if(stage=="plan"){beginSourceUnderstandingPlan(j);return;}
        if(stage=="execute"){advanceSourceUnderstandingExecution(j);return;}
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
        j["wantsExport"]=false;updateJob(j);failJob(id,"本轮规划授权已变化。");return;
    }
    if(j.contains("sourceUnderstandingQueue")){
        if(stage!="analyze"){failJob(id,"识别范围待核对。");return;}
        beginSourceUnderstandingQueue(j);return;
    }
    if(j.contains("manualSourceUnderstanding")){
        if(stage!="analyze"){failJob(id,"素材识别范围待核对，请重新发起。");return;}
        beginManualSourceUnderstanding(j);return;
    }
    if(FiniteSourceFresh::required(j)&&(!j.value("scopeAtSend").toObject().value("exactLegacyRequired").toBool()||
       !j.value("scopeAtSend").toObject().value("exactLegacyPlan").isObject())){
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);j["wantsExport"]=false;
        updateJob(j);failJob(id,"原片授权范围待核对。");return;

    }
    if(FiniteTiming::requested(j)){
        const auto pid=j.value("projectId").toString(),key=FiniteTiming::step(j);const auto doc=db.get("documents",pid);const auto epoch=epochs.value(id);
        auto reject=[&](QString why){FiniteTiming::revoke(j);auto live=db.get("jobs",id);if(live.value("status")!="running")return;live.remove("outcomeVerified");live["outcomeNotVerified"]=true;live["outcomePartial"]=db.hasRoundEdits(pid,id);live["wantsExport"]=false;updateJob(live);if(activeJobs.contains(id))failJob(id,why);};
        if(!key.isEmpty()&&db.applied(key)){
            if(!FiniteTiming::committed(db,j)){reject("片段保存待核对。");return;}j["index"]=1;j["reply"]="已保存指定片段修改。";j["wantsExport"]=false;finishJob(j);return;
        }
        if(scope()!=pid||current.value("id")!=pid||!FiniteTiming::current(this,db,j,doc,epoch)){reject("请明确片段、倍速或转场时长。");return;}
        if(stage=="finite_timing_prepare"){
            j["commands"]=QJsonArray{FiniteTiming::command(j)};j["stage"]="finite_timing_hash";j["phase"]="核对原片";j["progress"]=0.25;updateJob(j);
            if(!activeJobs.contains(id)||epochs.value(id)!=epoch)return;
            const auto live=db.get("jobs",id);const auto input=FiniteTiming::beginHash(this,db,live,db.get("documents",pid),epoch);
            if(!input.monitor){reject("原片核对授权已变化。");return;}
            Diagnostics::record("source.finite_timing",{{"jobId",Diagnostics::id(id)},{"state","started"},{"sourceCount",input.descriptors.size()}});
            auto watch=new QFutureWatcher<FiniteTiming::HeldSet>(this);
            connect(watch,&QFutureWatcherBase::finished,this,[this,watch,id,pid,epoch,monitor=input.monitor,sourceCount=input.descriptors.size()]{
                watch->deleteLater();if(shuttingDown||!activeJobs.contains(id)||epochs.value(id)!=epoch)return;
                try{
                    const auto live=db.get("jobs",id);if(live.value("status")!="running")return;
                    const auto held=watch->result();const bool valid=scope()==pid&&current.value("id")==pid&&FiniteTiming::acceptHash(this,db,live,db.get("documents",pid),epoch,held,monitor);
                    Diagnostics::record("source.finite_timing",{{"jobId",Diagnostics::id(id)},{"state",valid?"verified":"rejected"},{"sourceCount",sourceCount},{"bytesRead",monitor->bytesRead.load(std::memory_order_relaxed)}});
                    if(!valid){FiniteTiming::revoke(live);auto failed=live;failed["outcomeNotVerified"]=true;failed["wantsExport"]=false;updateJob(failed);if(activeJobs.contains(id))failJob(id,"原片完整字节待重新核对。");return;}
                    auto next=live;next["stage"]="finite_timing_execute";next["phase"]="准备修改";next["progress"]=0.65;updateJob(next);
                    if(activeJobs.contains(id)&&epochs.value(id)==epoch)queueAdvance(id,60);
                }catch(const std::exception&e){const auto live=db.get("jobs",id);FiniteTiming::revoke(live);if(activeJobs.contains(id))failJob(id,QString::fromUtf8(e.what()));}
            });
            watch->setFuture(QtConcurrent::run([input]{return FiniteTiming::hash(input);}));return;
        }
        if(stage=="finite_timing_hash") {if(FiniteTiming::inFlight(this,j))return;reject("原片核对已中断，请重新发起。");return;}
        if(stage!="finite_timing_execute"){reject("片段授权已失效。");return;}
        require(edit(pid,"finiteTimingNative",FiniteTiming::command(j),"AI",id,key,{},j),"未保存指定片段修改。");
        if(!activeJobs.contains(id)||epochs.value(id)!=epoch)return;
        auto live=db.get("jobs",id);if(live.value("status")!="running")return;
        if(!FiniteTiming::committed(db,live)){reject("片段保存记录待核对。");return;}
        live["index"]=1;live["reply"]="已保存指定片段修改。";live["wantsExport"]=false;finishJob(live);return;
    }
    if(FiniteArtifact::requested(j)){
        const auto pid=j.value("projectId").toString(),key=FiniteArtifact::step(j);
        const auto doc=db.get("documents",pid),certificate=j.value("finiteArtifactAtSend").toObject();
        const auto roundEpoch=epochs.value(id);
        auto reject=[&](QString reason){
            auto live=db.get("jobs",id);if(live.value("status")!="running")return;
            live.remove("outcomeVerified");live["outcomeNotVerified"]=true;live["outcomePartial"]=db.hasRoundEdits(pid,id);
            live["wantsExport"]=false;updateJob(live);if(activeJobs.contains(id))failJob(id,reason);
        };
        // Existing committed receipt can be read on recovery. No lost live
        // permit is ever re-created and no second native operation is run.
        if(!key.isEmpty()&&db.applied(key)){
            if(!FiniteArtifact::committed(db,j)){reject("标签保存记录待核对。");return;}
            j["index"]=1;j["reply"]="已添加文字标签。";j["wantsExport"]=false;finishJob(j);return;
        }
        if(scope()!=pid||current.value("id")!=pid||!FiniteArtifact::current(this,db,j,doc,roundEpoch)){
            reject("请确认标签文字和时段。");return;
        }
        if(stage=="finite_artifact_prepare"){
            auto command=certificate.value("command").toObject();command["stepId"]=certificate.value("stepId");
            j["commands"]=QJsonArray{command};j["index"]=0;j["stage"]="finite_artifact_execute";
            j["phase"]="准备添加标签";j["progress"]=0.42;updateJob(j);
            if(activeJobs.contains(id)&&epochs.value(id)==roundEpoch)queueAdvance(id,60);
            return;
        }
        if(stage!="finite_artifact_execute"){reject("标签授权已失效。");return;}
        const auto cmd=j.value("commands").toArray().first().toObject();
        require(edit(pid,"createGraphic",cmd,"AI",id,key,{},j),"未保存文字标签。");
        // Native edit refresh/feedback may synchronously stop or switch.
        // A real committed receipt persists; never fake a second success.
        if(!activeJobs.contains(id)||epochs.value(id)!=roundEpoch)return;
        auto live=db.get("jobs",id);if(live.value("status")!="running")return;
        if(!FiniteArtifact::committed(db,live)){reject("标签保存记录待核对。");return;}
        live["index"]=1;live["reply"]="已添加文字标签。";live["wantsExport"]=false;finishJob(live);return;
    }
    if(!HomeScope::childCurrent(db,j)){
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
        j["wantsExport"]=false;updateJob(j);failJob(id,QStringLiteral("旧项目委派范围待核对，请重新发起。"));return;
    }
    if(ProviderWholeScope::guardedVisual(db,j)&&
       ProviderWholeScope::current(db,j,db.get("documents",j.value("projectId").toString())).isEmpty()){
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
        j["wantsExport"]=false;updateJob(j);failJob(id,"整片主画面授权待核对，未继续修改。");return;
    }
    if(stage=="geometry_source_proof"){
        const auto pid=j.value("projectId").toString();
        if(BinGeometryProof::requested(j)&&scope()==pid&&current.value("id")==pid&&
           pendingProposalProofs.contains("geometry/"+id))return;
        cancelPendingProposalProof("geometry/"+id);BinGeometryProof::live(this).remove(id);
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(pid,id);j["wantsExport"]=false;
        updateJob(j);failJob(id,"画布核对已中断，请重新发起。");return;
    }
    if(stage=="directional_fresh_proof"||stage=="finite_source_fresh_proof"){
        const auto run=directionalFreshRuns.value(id);
        const auto commands=j.value("commands").toArray();
        const auto cmd=commands.size()==1?commands.first().toObject():QJsonObject{};
        if(run&&run->monitor&&!run->ready&&
           directionalFreshCurrent(id,run,j,db.get("documents",j.value("projectId").toString()),cmd))return;
        // Cold recovery/pause/scope change never automatically rehashes
        // and writes a step whose process-local permit was destroyed.
        cancelDirectionalFreshProof(id);
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("projectId").toString(),id);
        j["wantsExport"]=false;updateJob(j);failJob(id,"原片核对已中断，请重新发起。");return;
    }
    if(!ProjectRoute::jobValid(db,j)){
        if(ProjectRoute::terminalOwnRename(db,j)){finishJob(j);return;}
        updateJob(ProjectRoute::invalidated(db,j));failJob(id,QStringLiteral("目标项目已变化，请重新发起。"));return;
    }
    // Old persisted remote-history jobs have no local terminal stamp.
    // Reopening them is not permission to resume remote history access
    // or replay an old candidate. Ask for a fresh explicit local read.
    if(j.value("scope")!="home"&&!j.value("manager").toBool()&&
       LocalConversationHistory::parse(j.value("prompt").toString()).kind!=LocalConversationHistory::Kind::None){
        const auto pid=j.value("projectId").toString();
        const bool saved=db.hasRoundEdits(pid,id);
        if(pid==j.value("scope").toString()&&!saved&&j.value("commands").toArray().isEmpty()&&
           !j.contains("typedIntentKey")&&!j.contains("creativeIntentKey")){
            completeDialogue(j,QStringLiteral("请重新查看当前项目历史。"),true);return;
        }
        j["outcomeNotVerified"]=true;j["outcomePartial"]=saved;j["wantsExport"]=false;
        updateJob(j);failJob(id,QStringLiteral("旧会话操作待核对。"));return;
    }
    // A cold/queued retry after actual planner validation failure may
    // hand off zero-write steering; never detach before the first result.
    if(stage=="plan"&&j.value("planFeedback").isString()&&finishUnwrittenGuidance(j))return;
    if(j.contains("detachedGuidance")&&!db.hasRoundEdits(j.value("projectId").toString(),id)){
        const auto current=db.get("documents",j.value("projectId").toString());
        if(!GuidanceLifecycle::detachedCurrent(db,j,current)){
            completeDialogue(j,QStringLiteral("引导范围已变化，请重新发起。"),true);return;
        }
        if(GuidanceLifecycle::emptyMaterial(current)){
            completeDialogue(j,QStringLiteral("请先导入素材，再说明节奏或修改要求。"),true);return;
        }
    }
    const auto target = j.value("timelineRebuildTarget").toString(j.value("projectId").toString());
    const auto turnCert=j.value("turnExecutionContract").toObject();
    const auto sourceCert=j.value("sourceScopeCertificate").toObject();
    if(SelectedStyleComposition::requested(j)){
        const auto pid=j.value("projectId").toString();
        const auto styleDoc=db.get("documents",pid);
        if(SelectedStyleComposition::current(db,j,styleDoc).isEmpty()){
            const bool saved=db.hasRoundEdits(pid,id);
            if(!saved){
                const bool emptyCurrent=!pid.isEmpty()&&styleDoc.value("id")==pid&&GuidanceLifecycle::emptyMaterial(styleDoc);
                completeDialogue(j,emptyCurrent?QStringLiteral("请先导入素材。"):QStringLiteral("请重新选择风格和主画面。"),true);return;
            }
            j["outcomeNotVerified"]=true;j["outcomePartial"]=true;j["wantsExport"]=false;
            updateJob(j);failJob(id,"已保存的主画面待核对。");return;
        }
    }
    if((stage=="prepare"||stage=="analyze"||stage=="plan")&&
       PriorReference::scopedRequired(j)&&!ClauseCertificate::priorDirectionalShortenSpeech(j.value("prompt").toString())&&
       !db.hasRoundEdits(j.value("projectId").toString(),id)&&
       !PriorReference::scopedCurrent(db,j,db.get("documents",j.value("projectId").toString()))){
        completeDialogue(j,QStringLiteral("请重新指定当前要修改的片段。"),true);return;
    }
    if((stage=="prepare"||stage=="analyze"||stage=="plan")&&!j.value("manager").toBool()&&j.value("scope")!="home"&&
       TurnExecutionContract::inspect(j.value("prompt").toString()).directionalShorten){
        const auto owner=db.get("chat/"+j.value("scope").toString(),j.value("messageId").toString());
        const auto actual=db.get("documents",j.value("projectId").toString());
        if(!SourceScope::finiteDirectional(sourceCert,turnCert)||sourceCert.value("ranges").toObject().isEmpty()||
           !SourceScope::finiteCurrent(sourceCert,turnCert,j,owner,actual)||!LegacyScoped::priorDirectionalCurrent(db,j,actual)||
           j.value("retryBinding").isObject()||
           !j.value("guides").toArray().isEmpty()||!j.value("handling").toArray().isEmpty()||
           !j.value("acceptedGuides").toArray().isEmpty()){
            if(!db.hasRoundEdits(actual.value("id").toString(),id)){
                completeDialogue(j,"请重新指定唯一可读取的现有视频片段。",true);return;
            }
            j["outcomeNotVerified"]=true;j["outcomePartial"]=true;j["wantsExport"]=false;
            updateJob(j);failJob(id,"片段修改记录待核对，请重新发起。");return;
        }
    }
    const bool certifiedRead=sourceCert.value("kind")=="read"||TurnExecutionContract::dialogue(turnCert)||
        turnCert.value("kind")=="source_read";
    const bool writeStage=stage=="execute"||stage=="export"||stage=="creative_publish_proof"||stage=="creative_published"||stage=="legacy_published";
    if(certifiedRead&&writeStage){
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j.value("scope").toString(),id);
        j["wantsExport"]=false;updateJob(j);failJob(id,QStringLiteral("只读任务不得执行修改，请重新发起。"));return;
    }
    // A published legacy rebuild can only finish or export the verified
    // public save. Never replay its commands under the public project ID,
    // including a cold pre-receipt job or a cancelled/late callback.
    if(LegacyPublication::published(j)){
        if(stage=="legacy_published"){
            if(j["wantsExport"].toBool()){
                if(verifyRequestedOutcome(j))prepareExportJob(j);
            }else finishJob(j);
            return;
        }
        if(!verifyRequestedOutcome(j))return;
        if(stage!="export"){
            j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j["scope"].toString(),id);
            j["wantsExport"]=false;updateJob(j);failJob(id,QStringLiteral("已保存重剪待核对，不重复应用。"));return;
        }
    }
    // A pre-receipt legacy scratch cannot be resumed or re-sealed from
    // its current modified state. Stop before analysis, planning or step
    // execution; the public project and historical private scratch remain.
    if(ProviderRebuild::pending(j)&&!LegacyPublication::basisIdentity(j,db.get(LegacyPublication::basisSpace,id))){
        j.remove("outcomeVerified");j["outcomeNotVerified"]=true;
        j["outcomePartial"]=db.hasRoundEdits(j.value("scope").toString(),id);j["wantsExport"]=false;
        updateJob(j);failJob(id,QStringLiteral("旧重剪记录待核对，请重新发起。"));return;
    }
    // A cold legacy read without its original owner/snapshot certificate
    // cannot be retroactively widened to current media. Existing typed
    // queries and truly sealed creative evidence retain their own proof.
    if(turnCert.isEmpty()&&sourceCert.isEmpty()&&j.value("scope")!="home"&&j.value("scope")==target&&
       !j.value("manager").toBool()&&!j.value("batch").toBool()&&!j.value("analysisOnly").toBool()&&
       !j.value("manualTechnical").toBool()&&!j.value("nameFromContent").toBool()&&
       !j.value("typedIntentKey").isString()&&!j.value("localProjectAtSend").isObject()&&!ProviderWholeScope::pending(j)&&
       !j.value("scopeAtSend").toObject().value("exactLegacyPlan").isObject()&&!j.value("retryBinding").isObject()){
        const auto parsed=TurnExecutionContract::inspect(j.value("prompt").toString());
        const bool read=parsed.kind==TurnExecutionContract::Kind::Read||parsed.kind==TurnExecutionContract::Kind::SourceRead||
            parsed.kind==TurnExecutionContract::Kind::Hold;
        const bool existingRead=j.value("creativeIntentKey").isString()&&j.value("readEvidenceScope").isObject()&&
            !creativeBasis(j).value("readEvidenceScope").toObject().value("ranges").toObject().isEmpty()&&
            (stage=="creative_prepare_proof"||creativeStillCurrent(j));
        if(read&&!existingRead){
            const auto owner=db.get("chat/"+j.value("scope").toString(),j.value("messageId").toString());
            const auto actual=db.get("documents",target);
            const bool safe=owner.value("role")=="user"&&owner.value("id")==j.value("messageId")&&owner.value("text")==j.value("prompt")&&
                actual.value("id")==target&&!db.hasRoundEdits(target,id)&&j.value("commands").toArray().isEmpty()&&!writeStage;
            if(safe){completeDialogue(j,QStringLiteral("旧咨询范围待核对，请重新发起。"),true);return;}
            j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(target,id);j["wantsExport"]=false;
            updateJob(j);failJob(id,QStringLiteral("旧咨询范围待核对，未执行。"));return;
        }
    }
    if(j.value("continuedFrom").isString()&&!j.value("retryBinding").isObject()){
        failJob(id,QStringLiteral("旧续剪缺少当前授权，请重新说明剪辑目标。"));return;
    }
    if(j.value("retryBinding").isObject()&&!RetryBinding::valid(db,j)){
        j["outcomeNotVerified"]=true;j["outcomePartial"]=db.hasRoundEdits(j["scope"].toString(),id);
        updateJob(j);failJob(id,QStringLiteral("重试任务的原目标或草稿已变化，请重新发起。"));return;
    }
    if (j.contains("typedIntentKey") && (j.contains("localProjectAtSend") || j.contains("localProjectCommand"))) {
        failJob(id, QStringLiteral("任务范围冲突，未操作。"));
        return;
    }
    // A legacy local plan may predate host-owned target snapshots and per-step deltas.
    // Do not infer completion from an ordinary ACK or replay an unprovable stored mutation.
    if (stage=="execute" && !j.contains("localProjectCommand") && !target.isEmpty() &&
        j["scope"]==target && !j["manager"].toBool() && !j["batch"].toBool()) {
        const auto commands=j.value("commands").toArray();
        const auto cmd=commands.size()==1 ? commands.first().toObject() : QJsonObject{};
        const auto type=cmd["type"].toString();
        if ((type=="trashProject" || type=="restoreProject") &&
            LocalProjectIntent::parse(j["prompt"].toString()).matched &&
            connectionConfig(j["connectionId"].toString())["kind"]=="local") {
            const auto writeTarget=cmd["projectId"].toString(target), part=cmd["stepId"].toString();
            const auto step=id+"/"+part;
            if (part.isEmpty() || (!db.applied("delta/"+writeTarget+"/"+step) &&
                (j.value("editGuardVersion").toInt()==0 || db.applied(step) || j["index"].toInt()>0))) {
                j["legacyUnconfirmedStep"]=true;
                updateJob(j);
                failJob(id,QStringLiteral("旧项目操作无法核验，未重放。"));
                return;
            }
        }
    }
    if (j.contains("localProjectCommand") && stage=="execute") {
        // Never replay a committed recycle command, even if its saved index is still zero.
        // In particular this can finalize a self-trash but cannot edit a trashed project.
        const auto proof=LocalProjectReceipt::inspect(db,j);
        if (proof==LocalProjectReceipt::State::Saved) {
            if (!j["guides"].toArray().isEmpty() || !j["handling"].toArray().isEmpty()) {
                failJob(id,QStringLiteral("项目操作已保存，后续引导未执行。"));
            } else {
                j["index"]=1;
                j["reply"]=j.value("localProjectCommand").toObject().value("type")=="restoreProject" ?
                    "已恢复指定项目。" : "已移入最近删除。";
                finishJob(j);
            }
            return;
        }
        if (proof==LocalProjectReceipt::State::Changed || proof==LocalProjectReceipt::State::Unverified) {
            failJob(id,proof==LocalProjectReceipt::State::Changed ?
                QStringLiteral("本次操作已保存，项目随后发生变更。") : QStringLiteral("无法核验项目操作，已停止。"));
            return;
        }
    }
    if (!target.isEmpty() && stage != "export")
        require(db.get("projects", target)["trashedAt"].toString().isEmpty(), "项目已移到最近删除，恢复后可重试");
    if(j.value("scopeAtSend").isObject()&&!j.contains("typedIntentKey")&&
        (stage=="prepare"||stage=="plan")&&!j.contains("scopeBoundSteps")){
        const auto pid=j["projectId"].toString();
        if(!ScopeEvidence::matches(j["scopeAtSend"].toObject(),pid,j["messageId"].toString(),
                j["prompt"].toString(),db.get("documents",pid))){
            j["outcomeNotVerified"]=true;j["outcomePartial"]=false;
            updateJob(j);failJob(id,QStringLiteral("原目标或草稿已变化，未修改。"));return;
        }
    }
    if((stage=="prepare"||stage=="plan")&&!j.contains("scopeBoundSteps")&&
        j["scopeAtSend"].toObject()["exactLegacyRequired"].toBool()){
        const auto binding=j["scopeAtSend"].toObject();
        const auto doc=db.get("documents",j["projectId"].toString());
        if((FiniteSourceFresh::required(j)||(FiniteSourceFresh::enabled()&&FiniteSourceFresh::candidate(binding,doc)))&&
           (scope()!=doc.value("id")||!FiniteSourceFresh::ownerCurrent(this,db,j,doc))){
            j["outcomeNotVerified"]=true;j["outcomePartial"]=false;j["wantsExport"]=false;
            updateJob(j);failJob(id,"原片核对授权已变化，请重新发起。");return;
        }
        const bool uncontested=!j.contains("typedIntentKey")&&!j.contains("creativeIntentKey")&&!j.value("retryBinding").isObject()&&
            j["sourcePaths"].toArray().isEmpty()&&j["attachments"].toArray().isEmpty()&&j["guides"].toArray().isEmpty()&&
            j["handling"].toArray().isEmpty()&&j["acceptedGuides"].toArray().isEmpty()&&!j["manager"].toBool()&&!j["batch"].toBool();
        if(binding["ownerLocatorRefusal"].toBool()&&uncontested&&
            binding["ownerLocator"].toObject()["state"]=="unresolved"&&binding["exactLegacyPlan"].toObject().isEmpty()&&
            j["commands"].toArray().isEmpty()&&j["analysis"].toArray().isEmpty()&&j["projectId"]==j["scope"]&&doc["id"]==j["scope"]&&
            !db.hasRoundEdits(j["scope"].toString(),id)){
            completeDialogue(j,QStringLiteral("请确认唯一片段名称。"),true);return;
        }
        if(binding["neutralContextOnly"].toBool()&&uncontested&&
            LegacyGrammar::contextOnly(j["prompt"].toString())!=LegacyGrammar::ContextAssertion::None&&
            binding["exactLegacyPlan"].toObject().isEmpty()&&j["commands"].toArray().isEmpty()&&
            j["analysis"].toArray().isEmpty()&&j["projectId"]==j["scope"]&&doc["id"]==j["scope"]&&
            !db.hasRoundEdits(j["scope"].toString(),id)){
            // A neutral project declaration has no action authority. Use
            // the already-bound current project, never a provider guess or
            // an unproved assertion about a prior project's identity.
            completeDialogue(j,QStringLiteral("请指定本项目操作。"),true);return;
        }
        if(!uncontested||!PriorReference::scopedCurrent(db,j,doc)||!LegacyScoped::beforeMatches(binding,doc,j["prompt"].toString())){
            j["outcomeNotVerified"]=true;j["outcomePartial"]=false;
            updateJob(j);failJob(id,QStringLiteral("请明确片段、时间与修改范围。"));return;
        }
        if(localVoiceGain||connectionConfig(j["connectionId"].toString())["kind"]=="local"){
            const auto cmd=binding["exactLegacyPlan"].toObject()["command"].toObject();
            routeLocalGain();
            acceptCommands(j,QJsonObject{{"commands",QJsonArray{cmd}}},false);return;
        }
    }
    if((stage=="prepare"||stage=="analyze"||stage=="plan")&&!j.contains("typedIntentKey")&&!j.contains("creativeIntentKey")&&
       !ProviderWholeScope::pending(j)&&!j.contains("scopeBoundSteps")&&j.value("turnExecutionContract").isObject()&&
       j["guides"].toArray().isEmpty()&&j["handling"].toArray().isEmpty()&&j["acceptedGuides"].toArray().isEmpty()){
        const auto cert=j.value("turnExecutionContract").toObject();
        const auto owner=db.get("chat/"+j.value("scope").toString(),j.value("messageId").toString());
        const auto actual=db.get("documents",j.value("projectId").toString());
        const auto kind=cert.value("kind").toString();
        // A confirmed same-round native repair legitimately has a newer
        // revision. It can only reuse the exact reconstructable current
        // receipt; this does not relax read-only or original owner identity
        // and does not authorize any new repair step.
        const bool reviewContinuation=(kind=="other"||kind=="edit")&&stage=="plan"&&confirmedReviewCurrent(j,actual);
        if(TurnExecutionContract::noMedia(cert)&&(!TurnExecutionContract::identity(cert,j,owner)||
           (!TurnExecutionContract::documentCurrent(cert,actual)&&!reviewContinuation))){
            completeDialogue(j,QStringLiteral("草稿已变化，请重新发起。"),true);return;
        }
        if(cert.value("kind")=="clarify"){
            const auto prompt=j.value("prompt").toString();
            const auto scope=ScopeEvidence::inspect(prompt,true);
            const auto pictureScope=!scope.scoped&&(scope.shortenDirection||
                TurnExecutionContract::unboundLengthSpeech(prompt,ClauseCertificate::classify(prompt)));
            completeDialogue(j,pictureScope?QStringLiteral("请指定片段或整片。"):
                QStringLiteral("请明确当前要咨询或修改的内容。"),true);return;
        }
    }
    if(j.contains("creativeIntentKey")){
        if(stage=="creative_prepare_proof"){prepareCreativeDraft(j);return;}
        if(stage=="creative_publish_proof"){hashCreativePublication(j);return;}
        if(stage=="creative_published"){finishCreativePublished(j);return;}
        if(stage=="read_evidence_proof"){
            if(!pendingProposalProofs.contains("creative/read/"+id))stopCreativeDraft(j,"原片证据需重新核对，未修改草稿。");
            return;
        }
        if(!j["timelineRebuildPublished"].toBool()&&!creativeStillCurrent(j)){
            stopCreativeDraft(j,QStringLiteral("原片或原草稿已变，原草稿未改动。"));return;
        }
    }
    if(j.contains("typedIntentKey")){
        if(stage=="plan"){planJob(j);return;}
        if(stage=="execute"){advanceTypedPlan(j);return;}
        failJob(id,QStringLiteral("剪辑任务待重新核对。"));return;
    }
    if (stage == "prepare" && !j.contains("creativeIntentKey") && !j["timelineRebuild"].toBool() && !target.isEmpty() && j["scope"] == target &&
        !j["analysisOnly"].toBool() && requestsTimelineRebuild(editIntent(j)))
        beginTimelineRebuild(j);
    const auto pid = j["projectId"].toString();
    if (stage == "manage") {
        if(!j["manager"].toBool()||j["scope"]!="home"){
            failJob(id,QStringLiteral("本轮未授权项目管理。"));return;
        }
        planHomeJob(j);
        return;
    }
    if (stage == "awaitAnalysis") {
        continueHomeAnalysis(j);
        return;
    }
    if(HomeDirectoryBatch::requested(j)&&(!QStringList{"prepare","execute","export"}.contains(stage)||
        !j.value("guides").toArray().isEmpty()||!j.value("handling").toArray().isEmpty())){
        failJob(id,"目录批量仅允许本轮已核对操作。");return;
    }
    if (stage == "execute" && !j["manager"].toBool() && !j["guides"].toArray().isEmpty() && !j["handlingGuides"].toBool()) {
        if(flashOriginRequired(j) && db.hasRoundEdits(pid,id)){
            failJob(id,QStringLiteral("草稿已保存，追加引导未执行。"));return;
        }
        applyGuides(j);
        return;
    }
    if(HomeDirectoryBatch::requested(j)&&stage=="prepare"&&db.applied(HomeDirectoryBatch::sourceStep(j))){
        const auto doc=db.get("documents",pid);
        const auto command=HomeDirectoryBatch::planned(j,doc);
        require(!command.isEmpty()&&HomeDirectoryBatch::receiptCurrent(db,j,doc,HomeDirectoryBatch::sourceStep(j)),
            "目录批量原片保存待核对。");
        j["commands"]=QJsonArray{command};j["index"]=0;j["stage"]="execute";j["phase"]="准备执行";
        updateJob(j);queueAdvance(id);return;
    }
    if (stage == "prepare") {
        j["phase"] = "读取素材";
        j["progress"] = 0.04;
        updateJob(j);
        auto paths = j["sourcePaths"].toArray().toVariantList();
        QStringList mediaPaths;
        for (auto v : paths)
            mediaPaths << v.toString();
        const auto prompt = j["prompt"].toString();
        bool reuse = j.value("homeManagerId").toString().isEmpty() &&
            containsAny(prompt, {"已有字幕", "原字幕", "配套字幕", "原有字幕", "同名字幕", "现有字幕"});
        // A Home child may only materialize its captured inputs. Mentioning
        // protected existing subtitles is not permission to discover an
        // unselected sibling file. Explicit attachment remains supported.
        if (reuse) {
            for (const auto &p : std::as_const(paths)) {
                auto f = QFileInfo(p.toString());
                for (auto ext : {"srt", "vtt"}) {
                    auto candidate = f.dir().filePath(f.completeBaseName() + "." + ext);
                    if (QFileInfo(candidate).isFile() && !mediaPaths.contains(candidate))
                        mediaPaths << candidate;
                }
            }
        }
        auto attached = j["attachments"].toArray();
        for (auto v : attached) {
            auto a = v.toObject();
            auto kind = a["kind"].toString(), path = a["path"].toString();
            if (a["role"] == "reference" || kind == "directory" || kind == "video" || path.isEmpty())
                continue;
            if (kind == "subtitle" && j["batch"].toBool() && reuse && !paths.isEmpty() &&
                QFileInfo(path).completeBaseName() != QFileInfo(paths.first().toString()).completeBaseName())
                continue;
            if (kind == "audio" || kind == "subtitle" || kind == "image" || kind == "text")
                if (!mediaPaths.contains(path))
                    mediaPaths << path;
        }
        if (mediaPaths.isEmpty()) {
            j["stage"] = "analyze";
            updateJob(j);
            queueAdvance(id);
            return;
        }
        const auto epoch = epochs.value(id);
        auto w = new QFutureWatcher<QPair<QJsonArray, QStringList>>(this);
        auto dir = directory;
        connect(w, &QFutureWatcherBase::finished, this, [this, id, w, epoch, pid] {
            auto [assets, errors] = w->result();
            w->deleteLater();
            if (epochs.value(id) != epoch || !activeJobs.contains(id))
                return;
            try {
                auto job = db.get("jobs", id);
                if(!HomeScope::childCurrent(db,job)){failJob(id,QStringLiteral("委派素材授权已变化，未导入。"));return;}
                if(!ProjectRoute::jobValid(db,job)){updateJob(ProjectRoute::invalidated(db,job));failJob(id,QStringLiteral("目标项目已变化，未导入。"));return;}
                if (!errors.isEmpty())
                    say(job["scope"].toString(), errors.join("、"));
                require(!assets.isEmpty(), "没有可读取的素材");
                if (!pid.isEmpty()) {
                    QJsonArray prim, extra;
                    auto paths = job["sourcePaths"].toArray();
                    for (auto a : assets) {
                        if (paths.contains(a.toObject()["path"]) || a.toObject()["kind"] == "video")
                            prim.append(a);
                        else
                            extra.append(a);
                    }
                    if (!prim.isEmpty())
                        edit(pid, "importAssets", {{"assets", prim}, {"append", !job["timelineRebuild"].toBool()}}, "AI", id,
                             id + "/source");
                    if (!extra.isEmpty())
                        edit(pid, "importAssets", {{"assets", extra}, {"append", false}}, "AI", id,
                             id + "/extras");
                    auto doc = db.get("documents", pid);
                    auto inputs = doc["assets"].toArray();
                    auto prompt = job["prompt"].toString();
                    for (auto v : job["timelineRebuild"].toBool() ? QJsonArray{} : extra) {
                        auto a = v.toObject();
                        const QString path = a["path"].toString();
                        QString role;
                        for (auto av : job["attachments"].toArray())
                            if (av.toObject()["path"] == path)
                                role = av.toObject()["role"].toString();
                        QString assetId;
                        for (auto iv : inputs)
                            if (iv.toObject()["path"] == path)
                                assetId = iv.toObject()["id"].toString();
                        if ((a["kind"] == "image" && paths.isEmpty()) ||
                            (a["kind"] == "audio" &&
                             (paths.isEmpty() || role == "music" ||
                              containsAny(prompt, {"音乐", "配乐", "背景音", "片尾", "加上音频"})))) {
                            const auto total = endOf(doc["clips"].toArray(), "video");
                            const auto dur = qMin(a["durationMs"].toInteger(),
                                                  total > 0 ? total : a["durationMs"].toInteger());
                            const qint64 start = prompt.contains("片尾") ? qMax<qint64>(0, total - dur) : 0;
                            edit(pid, "addClip",
                                 {{"assetId", assetId},
                                  {"track", a["kind"] == "image" ? "video" : "audio"},
                                  {"startMs", start},
                                  {"durationMs", a["kind"] == "image" ? 3000 : dur}},
                                 "AI", id, id + "/music/" + assetId);
                        } else if (a["kind"] == "subtitle" &&
                                   (role == "subtitles" || containsAny(prompt, {"字幕", "导入"}))) {
                            int i = 0;
                            for (auto line : readSubtitles(path))
                                edit(pid, "subtitle", line.toObject(), "AI", id,
                                     id + "/srt/" + assetId + QString::number(i++));
                        }
                    }
                }
                if(HomeDirectoryBatch::requested(job)){
                    if(!activeJobs.contains(id)||epochs.value(id)!=epoch)return;
                    const auto doc=db.get("documents",pid);
                    const auto command=HomeDirectoryBatch::planned(job,doc);
                    require(!command.isEmpty()&&HomeDirectoryBatch::receiptCurrent(db,job,doc,HomeDirectoryBatch::sourceStep(job)),
                        "目录批量原片保存待核对。");
                    job["commands"]=QJsonArray{command};job["index"]=0;job["stage"]="execute";job["phase"]="准备执行";
                    updateJob(job);queueAdvance(id);return;
                }
                if(HomeBatchStyle::requested(job)){
                    const auto base=HomeBatchStyle::freeze(db,job,db.get("documents",pid));
                    require(!base.isEmpty(),"本轮批量剪辑原片未核对");
                    job["homeBatchStyleProof"]=base;
                    job["autoName"]=false;job["wantsExport"]=false;
                    job["sourceStudy"]=false;job["requiresTimelineEdit"]=true;job["adviceOnly"]=false;
                }
                job["stage"] = "analyze";
                updateJob(job);
                queueAdvance(id);
            } catch (const std::exception &e) {
                failJob(id, QString::fromUtf8(e.what()));
            }
        });
        w->setFuture(QtConcurrent::run([mediaPaths, dir] {
            QStringList errors;
            auto arr = probeFiles(mediaPaths, dir, errors);
            return qMakePair(arr, errors);
        }));
        return;
    }
    if (stage == "analyze") {
        if (prepareRequestedEditReview(j)) return;
        beginAnalysis(j);
        return;
    }
    if (stage == "plan") {
        planJob(j);
        return;
    }
    if (stage == "execute") {
        const auto index = j["index"].toInt();
        const auto cmds = j["commands"].toArray();
        if(flashOriginRequired(j) && index>=cmds.size()){
            // The genuine single native step must terminate locally. Never
            // enter generic review, completion replanning or export.
            finishJob(j);return;
        }
        if (!pid.isEmpty() && j["editGuardVersion"].toInt() == 0 && !j["manualTechnical"].toBool() &&
            !j["manager"].toBool() && !j["analysisOnly"].toBool() && !j["nameFromContent"].toBool() && j["scope"]!="export") {
            const auto intent = editIntent(j);
            const auto kind = EditRequest::classify(intent, !db.get("documents",pid)["clips"].toArray().isEmpty());
            j["editGuardVersion"] = 1;
            j["exportOnlyIntent"] = EditRequest::exportOnly(intent);
            if (kind == EditRequest::Kind::Advice || j["exportOnlyIntent"].toBool()) {
                j["adviceOnly"] = true;
                j["requiresTimelineEdit"] = false;
                j["wantsExport"] = j["exportOnlyIntent"];
            }
            else if (kind == EditRequest::Kind::Edit && EditRequest::splitExportCount(intent) < 2) j["requiresTimelineEdit"] = true;
            // v0.8.x can have committed an AI action immediately before a crash.
            // The old marker acknowledges a step, not whether it wrote a delta.
            // Never issue a replacement plan or replay an unproved old action.
            for (qsizetype n = 0; n < qMin<qsizetype>(cmds.size(), qint64(index)+1); ++n) {
                const auto c = cmds.at(n).toObject();
                const auto step = id + "/" + c["stepId"].toString();
                if (EditPlan::timelineCommand(c["type"].toString()) && db.applied(step) &&
                    !db.applied("delta/" + pid + "/" + step)) {
                    j["legacyUnconfirmedStep"] = true;
                    updateJob(j);
                    failJob(id, QStringLiteral("旧任务已有提交记录，无法核实改动。已保留草稿，请查看后再操作。"));
                    return;
                }
            }
            updateJob(j);
        }
        const auto review = j["editReview"].toObject();
        const bool finalReview = index >= cmds.size();
        const bool beforeSpeech = index == review["preflightIndex"].toInt(-1) && !review["beforeDone"].toBool();
        if (!review.isEmpty() && ((finalReview && !review["done"].toBool()) || (!finalReview && beforeSpeech))) {
            j["stage"] = "review";
            j["reviewPass"] = finalReview ? "final" : "picture";
            j["phase"] = finalReview ? "正在复检成片" : "配音前检查画面";
            updateJob(j);
            queueAdvance(id, 35);
            return;
        }
        if (index >= cmds.size()) {
            if (j["requiresTimelineEdit"].toBool() && !j["savedTimelineEdit"].toBool() &&
                !j["verifiedEditing"].toBool()) {
                // An acknowledged command can be idempotent: only a durable delta
                // in this round may justify "completed" or writing an output.
                j["stage"] = "plan"; // manual retry gets a fresh plan
                j["planFeedback"] = QStringLiteral("本轮命令没有改变草稿，请依据现有状态给出有效操作。");
                updateJob(j);
                failJob(id, QStringLiteral("草稿未发生修改，未导出"));
                return;
            }
            if (j["verifiedEditing"].toBool() &&
                j["verifiedRevision"].toInteger(-1) != db.get("documents", pid)["revision"].toInteger()) {
                j["checkingCompletion"] = true;
                j["stage"] = "plan";
                j["phase"] = "正在按原要求核对已保存的草稿";
                updateJob(j);
                queueAdvance(id);
                return;
            }
            // Re-evaluate the existing scratch terminal guard now; a
            // persisted optimistic outcome bit is not prepublication proof.
            if(ProviderRebuild::pending(j))j.remove("outcomeVerified");
            if(!verifyRequestedOutcome(j))return;
            if(j.contains("creativeIntentKey")&&!j["timelineRebuildPublished"].toBool()){
                stageCreativePublication(j);return;
            }
            if (j.value("timelineRebuildTarget").isString()){
                publishTimelineRebuild(j);queueAdvance(id);return;
            }
            if (j["wantsExport"].toBool() && !pid.isEmpty()) {
                prepareExportJob(j);
            } else
                finishJob(j);
            return;
        }
        executeCommand(j, cmds.at(index).toObject());
        return;
    }
    if (stage == "review") {
        reviewEdit(j);
        return;
    }
    if (stage == "expertReview") {
        expertReview(j);
        return;
    }
    if (stage == "export") {
        sessionJobExports.insert(id);
        exportJob(j);
        return;
    }
    failJob(id, "无法识别任务进度");
}
void Studio::reidentifyAsset(const QString &assetId) {
    safe([&] {
        const auto pid = current["id"].toString();
        const auto assets = current["assets"].toArray();
        const auto index = indexOfId(assets, assetId);
        require(!pid.isEmpty() && index >= 0, "找不到所选素材");
        const auto asset = assets.at(index).toObject();
        require(asset["kind"] == "video" || asset["kind"] == "image", "请选择视频或图片");
        require(QFileInfo(asset["path"].toString()).isReadable(), "原素材不可读，请重新关联");
        const auto mid = newId(), cid = activeConnectionId();
        QJsonObject message{{"id", mid}, {"role", "user"}, {"createdAt", nowISO()}, {"status", "pending"},
            {"text", QStringLiteral("重新识别素材 · ") + asset["name"].toString()}, {"analysisOnly", true},
            {"analysisRequest", QJsonObject{{"assetId", assetId}, {"refresh", true}}},
            {"connectionId", cid}, {"requestedModel", chatModel(cid, false)}};
        const auto understanding=manualUnderstandingBasis(asset,pid,mid,cid,message.value("requestedModel").toString());
        if(!understanding.isEmpty())message["manualSourceUnderstanding"]=understanding;
        recordMessage(pid, message);
        if(understanding.contains("sourceClock16RuntimeFingerprint"))admitSourceClock16(pid,mid);
        emit conversationChanged();
        dispatchNext(pid);
    });
}

void Studio::releaseSourceAnalysis(const QString &jobId) {
    // Native asset-to-asset advance also releases source analysis while the
    // same owner/job remains active. Keep its config until terminal release.
    if(!activeJobs.contains(jobId)&&!longSourceNativeOwnerConfigs.isEmpty())
        longSourceNativeOwnerConfigs.remove(db.get("jobs",jobId).value("messageId").toString());
    if (auto cancel = videoTasks.take(jobId)) cancel();
    filmRetryAudio.remove(jobId);
    dropReadOnlyIntentProposal(jobId);
    dropRoleCompositionV2(jobId);
    dropMixedComposition(jobId);
    SourceUnderstandingPlanProof::drop(this,jobId);
    if(auto monitor=currentTimelineEvidenceMonitors.take(jobId))monitor->cancelled.store(true);
    if (const auto token = sourceAudioCancels.take(jobId)) token->store(true);
    if(selectedRecognition.job==jobId){
        if(!activeJobs.contains(jobId))retireSelectedRecognition(selectedRecognition.owner);
        else selectedRecognition.phase.reset();
    }
    for (auto it = analysisWaiters.begin(); it != analysisWaiters.end();) {
        if (it.value() == jobId) it = analysisWaiters.erase(it);
        else ++it;
    }
    const auto key = analysisOwners.key(jobId);
    if (key.isEmpty()) return;
    analysisOwners.remove(key);
    const auto waiting = analysisWaiters.values(key);
    analysisWaiters.remove(key);
    for (const auto &other : waiting)
        if (activeJobs.contains(other)) queueAdvance(other);
}

void Studio::beginAnalysis(QJsonObject j, const QJsonObject &identified) {
    const auto id = j["id"].toString(), pid = j["projectId"].toString();
    const bool singleVision = j.contains("singleVisionAtSend");
    if(SourceUnderstandingCatalog::selectedJobReserved(db,id,j)){
        stopSelectedRecognition(j.value("messageId").toString(),id);return;
    }
    if(!HomeScope::childCurrent(db,j)){failJob(id,QStringLiteral("项目画面委派授权已变化，请重新发起。"));return;}
    if(!ProjectRoute::jobValid(db,j)){updateJob(ProjectRoute::invalidated(db,j));failJob(id,QStringLiteral("目标项目已变化，请重新发起。"));return;}
    const auto doc = db.get("documents", pid);
    if(j.contains("manualSourceUnderstanding")){beginManualSourceUnderstanding(j);return;}
    if(j.value("providerWholeClarification").isObject()){
        completeDialogue(j,EmptyCreativeConstraints::clarification(j),true);return;
    }
    if(j.value("scope")!="home"&&!j.value("manager").toBool()&&ProviderWholeScope::foreignActiveSource(j.value("prompt").toString())){
        completeDialogue(j,QStringLiteral("请切换到目标项目后再发起。"),true);return;
    }
    const bool legacyRebuild=ProviderRebuild::pending(j);
    const auto rebuildProof=legacyRebuild?ProviderRebuild::current(db,j,doc):QJsonObject{};
    auto selectedConnection=db.get("connections",j.value("connectionId").toString());
    const auto configuredKind=selectedConnection.value("kind").toString();
    if(j.contains("requestedModel"))selectedConnection["model"]=j.value("requestedModel");
    const auto videoRoute=VideoChannel::route(selectedConnection);
    if(legacyRebuild&&!configuredKind.isEmpty()&&configuredKind!="local"&&rebuildProof.isEmpty()){
        failJob(id,"重剪原片范围已变化，请重新发起。");return;
    }
    const bool ordinaryWhole=ProviderWholeScope::pending(j);
    const auto wholeProof=ordinaryWhole?ProviderWholeScope::current(db,j,doc):QJsonObject{};
    if(ordinaryWhole&&(wholeProof.isEmpty()||(j.value("sourceScopeCertificate").isObject()&&
        !SourceScope::wholeCurrent(j.value("sourceScopeCertificate").toObject(),j,
            db.get("chat/"+j.value("scope").toString(),j.value("messageId").toString()),wholeProof)))){
        failJob(id,"整片原片范围已变化，请重新发起。");return;
    }
    const auto sourceCert=j.value("sourceScopeCertificate").toObject();
    const bool finiteVisual=sourceCert.value("kind")=="finite_visual";
    const bool directional=SourceScope::finiteDirectional(sourceCert,j.value("turnExecutionContract").toObject());
    const bool selectedStyle=SelectedStyleComposition::requested(j);
    const auto styleProof=selectedStyle?SelectedStyleComposition::current(db,j,doc):QJsonObject{};
    if(selectedStyle&&(styleProof.isEmpty()||!sourceCert.isEmpty()||legacyRebuild||ordinaryWhole)){
        failJob(id,"所选风格或主画面已变化。");return;
    }
    if(directional&&sourceCert.value("ranges").toObject().isEmpty()){
        completeDialogue(j,"请重新指定唯一可读取的现有视频片段。",true);return;
    }
    if(finiteVisual&&!SourceScope::finiteCurrent(sourceCert,j.value("turnExecutionContract").toObject(),j,
        db.get("chat/"+j.value("scope").toString(),j.value("messageId").toString()),doc)){
        failJob(id,"片段观察范围已变化，请重新发起。");return;
    }
    const auto required = ordinaryWhole?ProviderWholeScope::nativeRequired(wholeProof,j,doc):requiredVideoRanges(j, doc);
    if(ordinaryWhole&&required.isEmpty()){failJob(id,"没有可核对的整片原片。");return;}
    if(singleVision){
        // Admit only a bounded short first draft before any sampling or upload:
        // one complete 1s bucket list per video, groups of four, one plan.
        const auto sources=wholeProof.value("sources").toObject();
        bool bounded=ordinaryWhole&&!sources.isEmpty()&&sources.size()==required.size()
            &&wholeProof.value("sourcePolicy")=="current_imported";
        qint64 requests=1;
        for(auto it=sources.constBegin();it!=sources.constEnd()&&bounded;++it){
            const auto row=it.value().toObject();
            const auto duration=row.value("durationMs").toInteger(-1);
            bounded=row.value("available")==true&&row.value("kind")=="video"
                &&duration>0&&duration<=2048000&&row.value("id")==it.key()
                &&required.value(it.key()).isArray()&&required.value(it.key())==row.value("ranges");
            if(bounded)requests+=(duration+3999)/4000;
        }
        if(!bounded||requests>16){failJob(id,"仅支持少量短视频，未发送。");return;}
    }
    bool sourceStudy = j["sourceStudy"].toBool();
    const bool onlineFilm=j["filmVersion"]==1&&configuredKind!="local";
    const auto brief=onlineFilm?FilmBoard::briefFor(j):FilmBoard::Brief{};
    const bool visualBrief=onlineFilm&&j["filmFromBin"].toBool()&&!brief.copy.isEmpty()&&
        !containsAny(brief.instruction,{"原声","原音","原话","口播","对白","克隆","台词","转录","人声","对话","同期声","采访"})&&
        !j.value("filmSeparateFrames").toBool()&&required.size()<=80;
    const auto readScope=j["readEvidenceScope"].toObject();
    const bool readScoped=!readScope.isEmpty(),strictRead=readScope["strict"].toBool();
    const auto sealedRead=strictRead?creativeBasis(j):QJsonObject{};
    if(strictRead&&(sealedRead["readEvidenceScope"]!=readScope||!creativeStillCurrent(j))){
        stopCreativeDraft(j,"原片观察范围已变化，请重新核对。");return;
    }
    const auto sealedSources=sealedRead["sourceProof"].toObject();
    const bool legacyVisualTextStudy=sourceStudy&&j.contains("creativeIntentKey")&&
        TypedIntent::readNeedsVisualText(j["prompt"].toString());
    const auto wantsSpeech=[&](const QJsonObject&a){return sourceStudy&&(!readScoped||ReadEvidence::assetMode(readScope,a["id"].toString())["speech"].toBool());};
    // Whole-film facts and strictly scoped scene reads need current native
    // frame measurements; a local semantic classifier can confuse a solid
    // color with an object. This does not extend the owner's frame ranges.
    // Keep visual-only measurement independent of original speech.
    const auto wantsNativeVisual=[&](const QJsonObject&a){
        if(!QStringList{"video","image"}.contains(a.value("kind").toString()))return false;
        const auto aid=a.value("id").toString();
        if(directional)return required.value(aid).isArray()&&sourceCert.value("ranges").toObject().value(aid)==required.value(aid);
        if(selectedStyle)return required.value(aid).isArray()&&styleProof.value("ranges").toObject().value(aid)==required.value(aid);
        const auto scopedMode=ReadEvidence::assetMode(readScope,aid);
        const bool scopedScene=strictRead&&(scopedMode.value("visualScene").toBool()||scopedMode.value("visualTone").toBool());
        if(scopedScene)return required.value(aid).isArray()&&(sourceCert.isEmpty()||
            (sourceCert.value("kind")=="read"&&sourceCert.value("readScope")==readScope&&
             sourceCert.value("ranges").toObject().value(aid)==required.value(aid)));
        return ordinaryWhole&&required.value(aid).isArray()&&(sourceCert.isEmpty()||sourceCert.value("assetModes").toObject().value(aid).toObject().value("visual").toBool());
    };
    const auto receiptNeeded=[&](const QJsonObject&a){return AudioTiming::sourceEvidenceCacheEnabled()&&wantsSpeech(a)&&assetHasOriginalAudio(a);};
    const auto wantsVisualText=[&](const QJsonObject&a){return strictRead?ReadEvidence::strictVisual(readScope,a["id"].toString()):legacyVisualTextStudy;};
    const auto speechOnly=[&](const QJsonObject&a){const auto m=ReadEvidence::assetMode(readScope,a["id"].toString());return readScoped&&m["speech"].toBool()&&
        (!m["visual"].toBool()||a["kind"]=="audio");};
    const auto placed = placedAssets(doc);
    if (j["analysisOnly"].toBool() && required.isEmpty()) {
        failJob(id, "找不到可读取的视频原片，请先重新关联素材");
        return;
    }
    const auto assets = doc["assets"].toArray();
    QJsonArray records;
    for (const auto &value : j["analysis"].toArray()) {
        const auto record = value.toObject();
        const auto aid = record["assetId"].toString();
        const auto ranges = required[aid];
        if (!ranges.isArray() || record["sourceRanges"] != ranges)
            continue;
        for (const auto &entry : assets) {
            const auto asset = entry.toObject();
            if (asset["id"] == aid && asset["path"] == record["path"] && record["signature"].isString() &&
                record["signature"] == analysisFileSignature(asset["path"].toString())) {
                if(visualBrief&&record.value("sheetSource").toBool()&&
                   j.value("filmSheetSources").toObject().value(aid)==record["signature"]){
                    records.append(record);break;
                }
                const auto saved=db.get(SourceAnalysis::dataSpace,record["ref"].toString());
                const bool audioOnly=speechOnly(asset)&&saved["readSpeechOnly"].toBool();
                const auto audio=saved["audio"].toObject();
                const auto sealed=sealedSources.value(aid).toObject();
                const bool receiptCurrent=!receiptNeeded(asset)||AudioTiming::sourceEvidenceReceiptCurrent(record["audioReceipt"].toObject(),audio,
                    record["path"].toString(),ranges.toArray(),record["contentId"].toString(),record["signature"].toString());
                if(!saved.isEmpty()&&receiptCurrent&&(!directional||SourceScope::directionalRecordCurrent(sourceCert,doc,record,saved))&&
                   (!ProviderWholeScope::emptyCreative(j)||ProviderWholeScope::emptyCreativeObservation(saved,ranges.toArray()))&&
                   (!selectedStyle||SelectedStyleComposition::observation(styleProof,aid,saved))&&(!strictRead||(sealed["sha256"]==record["contentId"]&&sealed["signature"]==record["signature"]))&&(!wantsSpeech(asset)||SpeechEvidence::current(audio)||(audioOnly&&audio["status"]=="unavailable"))&&
                   (!wantsVisualText(asset)||audioOnly||VisualTextEvidence::current(saved))&&(!speechOnly(asset)||audioOnly)&&
                   (!wantsNativeVisual(asset)||(NativeVisualEvidence::current(saved,ranges.toArray())&&
                       (wantsSpeech(asset)||!saved.value("audio").isObject())))&&
                   (!strictRead||((speechOnly(asset)||saved["readScopedLocalVisual"].toBool())&&
                       (wantsSpeech(asset)||!saved["audio"].isObject()))))
                    records.append(record);
            }
        }
    }
    j["analysis"] = records;
    if (!pid.isEmpty()) {
        for (const auto &v : assets) {
            const auto a = v.toObject();
            const auto aid = a["id"].toString();
            const auto ranges = required[aid].toArray();
            const bool needSpeech=wantsSpeech(a),visualTextStudy=wantsVisualText(a),needReceipt=receiptNeeded(a),
                nativeVisual=wantsNativeVisual(a);
            const bool libraryOnly = !j["analysisOnly"].toBool() && !placed.contains(aid);
            // A sole required source cannot be skipped. Retrying an unreadable
            // file as an optional library item would schedule it indefinitely.
            const bool canSkipAsset = libraryOnly && !sourceStudy && !ordinaryWhole;
            if (ranges.isEmpty())
                continue;
            bool has = false;
            for (const auto &r : records)
                if (r.toObject()["assetId"] == aid)
                    has = true;
            if (has)
                continue;
            QJsonArray loggedRanges;
            for (const auto &entry : ranges) {
                const auto range = entry.toObject();
                loggedRanges.append(QJsonObject{{"startMs", range["startMs"].toInteger()},
                                               {"endMs", range["endMs"].toInteger()}});
                if (loggedRanges.size() == 12) break;
            }
            const QJsonObject logScope{{"jobId", Diagnostics::id(id)}, {"projectId", Diagnostics::id(pid)},
                {"assetId", Diagnostics::id(aid)}, {"knowledgeVersion", SourceAnalysis::knowledgeVersion},
                {"sourceDurationMs", a["durationMs"].toInteger()}, {"ranges", ranges.size()}, {"sourceRanges", loggedRanges}};
            QFileInfo original(a["path"].toString());
            if (!original.isFile()) {
                auto fields = logScope;
                fields["reason"] = "source_unavailable";
                Diagnostics::record("analysis.identity_failed", fields, Diagnostics::Level::Warning);
            }
            require(original.isFile(), "原素材已移动，请重新关联后继续");
            const auto signature = analysisFileSignature(original.filePath());
            const auto path = original.filePath();
            if (identified["path"] != path || identified["signature"] != signature || identified["ranges"] != ranges) {
                auto *watch = new QFutureWatcher<QJsonObject>(this);
                j["phase"] = QStringLiteral("核对原片内容 · ") + a["name"].toString();
                updateJob(j);
                connect(watch, &QFutureWatcherBase::finished, this, [this, watch, id, logScope, epoch = epochs.value(id)] {
                    watch->deleteLater();
                    if (!activeJobs.contains(id) || epochs.value(id) != epoch) return;
                    try {
                        const auto result = watch->result();
                        if (result["digest"].toString().isEmpty()) {
                            auto fields = logScope;
                            fields["reason"] = "source_fingerprint_unavailable";
                            Diagnostics::record("analysis.identity_failed", fields, Diagnostics::Level::Warning);
                            failJob(id, QStringLiteral("无法核对原片内容，文件可能已移动或正在修改"));
                            return;
                        }
                        beginAnalysis(db.get("jobs", id), result);
                    } catch (const std::exception &error) {
                        auto fields = logScope;
                        fields["reason"] = Diagnostics::errorCode(QString::fromUtf8(error.what()));
                        Diagnostics::record("analysis.setup_failed", fields, Diagnostics::Level::Warning);
                        failJob(id, QString::fromUtf8(error.what()));
                    }
                });
                watch->setFuture(QtConcurrent::run(SourceAnalysis::identify, path, signature, ranges));
                return;
            }
            const auto digest = identified["digest"].toString();
            if(ordinaryWhole&&wholeProof.value("constraints").toObject().value("emptyBinStarter")==true){
                const bool match=!digest.isEmpty()&&a.value("contentId")==digest;
                Diagnostics::record("style.source_checked",{{"result",match?"matched":"blocked"},
                    {"reason",match?"none":"source_changed"},{"metadataChanged",a.value("contentSignature")!=signature}});
                if(!match){failJob(id,"原视频内容已变化，请重新导入后再剪辑。");return;}
            }
            if(ordinaryWhole&&wholeProof.value("retryDigests").isObject()&&
               wholeProof.value("retryDigests").toObject().value(aid)!=digest){
                failJob(id,QStringLiteral("原片内容已变化，请重新说明剪辑要求。"));return;
            }
            if(selectedStyle&&styleProof.value("preserveOriginalSpan")==true&&
               styleProof.value("sources").toObject().value(aid).toObject().value("importedContentId")!=digest){
                failJob(id,QStringLiteral("原片内容已变化，无法核对原声保留要求。"));return;
            }
            if(strictRead){
                const auto sealed=sealedSources.value(aid).toObject();
                if(sealed["sha256"]!=digest||sealed["signature"]!=signature){
                    stopCreativeDraft(j,"原片证据已变化，请重新核对。");return;
                }
            }
            if (analysisOwners.contains(digest)) {
                if (analysisOwners.value(digest) != id && !analysisWaiters.contains(digest, id))
                    analysisWaiters.insert(digest, id);
                return;
            }
            analysisOwners.insert(digest, id);
            const auto rangeKey=QString::fromUtf8(QJsonDocument(ranges).toJson(QJsonDocument::Compact));
            const auto scopedSpeechKey=original.canonicalFilePath()+(strictRead?"|read-speech-v2/":"|read-speech-v1/")+digest+"/"+rangeKey;
            const auto scopedFrameKey=original.canonicalFilePath()+"|read-local-frame-v2/"+digest+"/"+rangeKey;
            const bool refresh = j["analysisRequest"].toObject()["refresh"].toBool();
            const auto audioOptionsFor=[&](const std::shared_ptr<std::atomic_bool>&token){
                AudioTiming::SourceEvidenceOptions options;
                options.digest=digest;options.signature=signature;options.cacheDirectory=directory+"/analysis/source-audio-v1";
                options.refresh=refresh;options.diagnosticId=id;options.diagnosticAssetId=aid;
                options.cancelled=[token,shutdown=appShutdown]{return token->load()||shutdown->load();};
                return options;
            };
            if(speechOnly(a)){
                // Speech-only observations do not launch a visual worker or
                // replace the shared visual knowledge index. Bind full
                // original content digest + exact retained source ranges.
                const auto key=scopedSpeechKey;
                const auto epoch=epochs.value(id);
                const auto finish=[this,id,epoch,a,aid,pid,key,path,signature,digest,ranges,needReceipt](QJsonObject audio,bool reused,
                    const QJsonObject&candidate=QJsonObject{},const AudioTiming::SourceEvidenceOptions&options=AudioTiming::SourceEvidenceOptions{}){
                    if(epochs.value(id)!=epoch||!activeJobs.contains(id))return;
                    releaseSourceAnalysis(id);
                    if(analysisFileSignature(path)!=signature){failJob(id,"识别期间原素材已改变，请重新识别");return;}
                    auto job=db.get("jobs",id);
                    if(job.value("sourceScopeCertificate").toObject().value("kind")=="read"&&!creativeStillCurrent(job)){
                        stopCreativeDraft(job,"原片观察范围已变化，请重新核对。");return;
                    }
                    if(audio["status"]=="cancelled")return;
                    auto receipt=candidate["receipt"].toObject();
                    if(audio["status"]=="source_changed"||(needReceipt&&!AudioTiming::sourceEvidenceReceiptCurrent(receipt,audio,path,ranges,digest,signature))){
                        failJob(id,"识别期间原片证据已改变，请重新识别");return;
                    }
                    if(audio.isEmpty()||(!SpeechEvidence::current(audio)&&audio["status"]!="unavailable")){
                        audio={{"status","unavailable"},{"speech",QJsonArray{}}};
                    }
                    const QJsonObject data{{"readSpeechOnly",true},{"audio",audio},{"segments",QJsonArray{}},
                        {"fileName",QFileInfo(path).fileName()},{"title",a["name"]}};
                    QString ref;
                    try{ref=SourceAnalysis::save(db,digest,ranges,data,key,signature,false,false);}
                    catch(const std::exception&){failJob(id,"无法保存原声核对结果");return;}
                    QJsonArray records;for(auto value:job["analysis"].toArray())if(value.toObject()["assetId"]!=aid)records.append(value);
                    QJsonObject record{{"assetId",aid},{"ref",ref},{"contentId",digest},{"cached",reused},
                        {"sourceRanges",ranges},{"path",path},{"signature",signature},{"activityName",a["name"]},{"activityFrames",0},
                        {"activityDetail",audio["status"]=="unavailable"?QStringLiteral("原声转录未完成"):QStringLiteral("已核对原声")}};
                    if(needReceipt){
                        record["audioReceipt"]=receipt;record["audioCacheHit"]=candidate["cacheHit"].toBool();
                        // At this boundary the worker and the record both
                        // belong to the current epoch; no late/cancelled
                        // candidate may become persistent cache knowledge.
                        AudioTiming::publishSourceEvidence(candidate,options);
                    }
                    records.append(record);job["analysis"]=records;
                    Diagnostics::record("source_study.read_speech_only",{{"jobId",Diagnostics::id(id)},{"assetId",Diagnostics::id(aid)},
                        {"frameCount",0},{"cueCount",audio["speech"].toArray().size()},{"reused",reused},{"audioStatus",audio["status"]}});
                    updateJob(job);queueAdvance(id);
                };
                const auto cached=db.get(SourceAnalysis::pathSpace,key);
                if(!needReceipt&&cached["signature"]==signature&&cached["contentId"]==digest){
                    const auto d=db.get(SourceAnalysis::dataSpace,cached["ref"].toString()),audio=d["audio"].toObject();
                    if(d["readSpeechOnly"].toBool()&&SpeechEvidence::current(audio)&&audio["status"]!="unavailable"){
                        finish(audio,true);return;
                    }
                }
                // A previous real multimodal study may already contain
                // current source speech for these exact bytes and ranges.
                // This route copies only that audio, never cached frames.
                const auto studiedAudio=(!strictRead&&!needReceipt)?SourceAnalysis::lookup(db,digest,ranges)["audio"].toObject():QJsonObject{};
                if(!needReceipt&&!strictRead&&SpeechEvidence::current(studiedAudio)&&studiedAudio["status"]!="unavailable"){
                    finish(studiedAudio,true);return;
                }
                if(const auto old=sourceAudioCancels.take(id))old->store(true);
                const auto token=std::make_shared<std::atomic_bool>(false);sourceAudioCancels.insert(id,token);
                const auto options=audioOptionsFor(token);
                auto*watch=new QFutureWatcher<QJsonObject>(this);
                connect(watch,&QFutureWatcherBase::finished,this,[this,id,epoch,token,watch,finish,options]{
                    const bool current=sourceAudioCancels.value(id)==token;if(current)sourceAudioCancels.remove(id);
                    watch->deleteLater();if(!current||token->load()||epochs.value(id)!=epoch||!activeJobs.contains(id))return;
                    const auto candidate=watch->result();
                    finish(candidate["evidence"].toObject(),candidate["cacheHit"].toBool(),candidate,options);
                });
                j["phase"]="正在核对原声";updateJob(j);
                watch->setFuture(QtConcurrent::run([path,ranges,options]{
                    return AudioTiming::sourceEvidenceCandidate(path,ranges,options);
                }));
                return;
            }
            const bool preferVideo = a["kind"]=="video" && !videoRoute.isEmpty() && !strictRead &&
                !readScoped && !visualTextStudy && !directional && !selectedStyle && !ProviderWholeScope::emptyCreative(j);
            bool videoSound = preferVideo && needSpeech && assetHasOriginalAudio(a);
            // Never include muted/detached source sound in the visual upload.
            if (videoSound) for (auto value : doc.value("clips").toArray()) {
                const auto clip = value.toObject();
                if (clip.value("assetId") == aid && !clip.value("disabled").toBool() &&
                    (clip.value("audioDetached").toBool() || clip.value("volume").toDouble(1)<=0 ||
                     clip.value("muted").toBool())) videoSound = false;
            }
            auto reusable = (strictRead||singleVision||onlineFilm)?QJsonObject{}:SourceAnalysis::lookup(db, digest, ranges);
            if (preferVideo) {
                if (reusable.value("videoRoute")!=videoRoute || reusable.value("videoSound")!=videoSound ||
                    videoRoute=="codex_default") reusable={};
            } else if (reusable.contains("videoRoute")) {
                // A video observation may describe sound or movement absent
                // from an isolated frame. Do not treat it as a local sample.
                reusable={};
            }
            if(strictRead){
                // Only a private local observation record may supply literal
                // or semantic frame evidence. A prior generic creative model
                // may have interpreted a frame using voice/context, and is not
                // a source-local observation.
                reusable={};
                const auto link=db.get(SourceAnalysis::pathSpace,scopedFrameKey);
                if(link["signature"]==signature&&link["contentId"]==digest){
                    const auto held=db.get(SourceAnalysis::dataSpace,link["ref"].toString());
                    if(held["readScopedLocalVisual"].toBool()&&VisualTextEvidence::current(held))reusable=held;
                }
                // Never carry unrelated ASR into a frame-only observation.
                if(!needSpeech)reusable.remove("audio");
            }
            // The independent audio candidate verifies exact model and
            // source bytes; never accept an old unauthenticated audio row
            // from frame knowledge. Retain visual observations themselves.
            if(needReceipt)reusable.remove("audio");
            // An old frame cache did not record the explicit visual-text
            // candidate protocol. Reobserve these frames, but retain exact
            // current local speech evidence to avoid a second transcription.
            QJsonObject priorTextAudio;
            // An old data row may contain a model description and/or
            // genuine prior audio, but no native frame measurement. It
            // cannot satisfy this whole visual evidence protocol.
            if(nativeVisual&&!NativeVisualEvidence::current(reusable,ranges)){
                const auto prior=reusable.value("audio").toObject();
                if(needSpeech&&!needReceipt&&!refresh&&SpeechEvidence::current(prior))priorTextAudio=prior;
                reusable={};
            }
            if(directional&&!SourceScope::directionalObservationCurrent(sourceCert,aid,reusable))reusable={};
            if(selectedStyle&&!SelectedStyleComposition::observation(styleProof,aid,reusable))reusable={};
            if(ProviderWholeScope::emptyCreative(j)&&!ProviderWholeScope::emptyCreativeObservation(reusable,ranges))reusable={};
            if(nativeVisual&&!needSpeech)reusable.remove("audio");
            if(visualTextStudy&&!VisualTextEvidence::current(reusable)){
                if(!refresh&&SpeechEvidence::current(reusable["audio"].toObject()))
                    priorTextAudio=reusable["audio"].toObject();
                reusable={};
            }
            if(!needReceipt&&readScoped&&needSpeech&&visualTextStudy&&!refresh&&priorTextAudio.isEmpty()&&
                !SpeechEvidence::current(reusable.value("audio").toObject())){
                const auto link=db.get(SourceAnalysis::pathSpace,scopedSpeechKey);
                if(link["signature"]==signature&&link["contentId"]==digest){
                    const auto held=db.get(SourceAnalysis::dataSpace,link["ref"].toString()),audio=held["audio"].toObject();
                    if(held["readSpeechOnly"].toBool()&&SpeechEvidence::current(audio)&&audio["status"]!="unavailable")
                        priorTextAudio=audio;
                }
            }
            if (refresh) {
                if(!nativeVisual)sourceStudy |= reusable["audio"].isObject();
                reusable = {};
            }
            const bool titleScan = j["nameFromContent"].toBool() || j["autoName"].toBool();
            auto sampling = analysisSampling(ranges, qMax(a["width"].toInt(), a["height"].toInt()),
                QThread::idealThreadCount(), physicalMemoryBytes(), libraryOnly, titleScan, (singleVision||sourceStudy||(nativeVisual&&!strictRead)) && a["kind"] == "video");
            if (j.value("filmVersion")==1 && a["kind"]=="video" && !singleVision) {
                const auto quality=j.value("filmQuality").toString();
                const int stride=quality=="economy"?3000:quality=="balanced"?1500:500;
                sampling["samples"]=FilmBoard::samples(ranges,stride);
            }
            const auto sampleCount = sampling["samples"].toArray().size();
            QJsonArray previousFrames;
            if (!preferVideo && !onlineFilm && !singleVision && !strictRead && !refresh && !visualTextStudy && !nativeVisual && reusable.isEmpty()) {
                auto missing = sampling["samples"].toArray();
                previousFrames = SourceAnalysis::reuseSamples(db, digest, missing);
                if (missing.isEmpty() && !previousFrames.isEmpty()) {
                    reusable["segments"] = previousFrames;
                    previousFrames = {};
                } else if (!missing.isEmpty()) {
                    reusable = {};
                    sampling["samples"] = missing;
                }
            }
            const auto reuseCount = reusable.isEmpty() ? previousFrames.size() : reusable["segments"].toArray().size();
            QJsonObject analysisLog = logScope;
            analysisLog["cacheResult"] = refresh ? "refresh" : !reusable.isEmpty() ? "hit" : reuseCount > 0 ? "partial" : "miss";
            analysisLog["sampleCount"] = sampleCount;
            analysisLog["requestedFrames"] = reusable.isEmpty() ? sampling["samples"].toArray().size() : 0;
            analysisLog["reusedFrames"] = reuseCount;
            const int filmAttempt=qBound(0,j.value("filmFrameRetries").toObject().value(aid).toInt(),2);
            const bool filmObservation=onlineFilm && !singleVision && sourceStudy;
            if(filmObservation)analysisLog["filmObservationAttempt"]=filmAttempt;
            analysisLog["sourceStudy"] = sourceStudy;
            analysisLog["libraryOnly"] = libraryOnly;

            auto connection = reusable.isEmpty() ? connectionConfig(j["connectionId"].toString())
                : db.get("connections", j["connectionId"].toString());
            if (j.contains("requestedModel"))
                connection["model"] = j["requestedModel"];
            j["connectionId"] = connection["id"];
            j["model"] = connection["model"];
            j["connectionName"] = connection["name"];
            const auto selected = connection["model"].toString();
            const auto capabilities = db.get("connections", connection["id"].toString())["visionModels"].toArray();
            const bool officialImages = capabilities.isEmpty() &&
                (connection["kind"] == "codex" || connection["kind"] == "gemini");
            if (preferVideo || capabilities.contains(selected) || officialImages || (sourceStudy && officialVisionModel(connection))) {
                connection["vision"] = true;
                connection["visionModel"] = selected;
            }
            if (j.value("filmVersion")==1) {
                if(connection["visionModel"].toString()!=selected) connection.remove("visionModel");
                const auto saved=db.get("connections",connection["id"].toString());
                const bool manualVision=capabilities.isEmpty()&&saved["visionModel"].toString().isEmpty()&&saved["vision"].toBool();
                if(!preferVideo&&!capabilities.contains(selected)&&!officialImages&&!officialVisionModel(connection)&&
                   saved["visionModel"]!=selected&&!manualVision)connection["vision"]=false;
            }
            bool automaticVision = false;
            if (!connection["vision"].toBool() && connection["visionModel"].toString().isEmpty()) {
                if (configuredKind=="local" && !j["automaticVisionUnavailable"].toBool()) {
                    const auto installed = db.get("connections", "local-vision");
                    if (!installed.isEmpty()) {
                        connection = installed;
                        automaticVision = true;
                    }
                }
            }
            // For literal read-only frame evidence, native OCR supplies
            // authoritative observations. The owner's text-model selection
            // remains unchanged, but no frames are sent to a vision API and
            // no extra provider requests can be incurred by this route.
            if(directional||selectedStyle||ProviderWholeScope::emptyCreative(j)||(readScoped&&ReadEvidence::assetMode(readScope,aid)["visual"].toBool())){
                connection=QJsonObject{{"id","local"},{"kind","local"},{"name","本机识别"},{"vision",false}};
                automaticVision=false;
            }
            if(connection["kind"]!="local"&&connection["id"]!="local-vision"){
                const auto fullText=j["prompt"].toString();
                const auto owner=j["filmVersion"]==1 ? brief.instruction : fullText;
                const auto purpose=ProviderRequest::currentPurpose(owner);
                const bool sealed=j.contains("creativeIntentKey")&&creativeStillCurrent(j);
                const bool manual=j["analysisOnly"].toBool()&&j["analysisRequest"].toObject()["assetId"]==aid;
                const bool explicitRead=sealed&&readScoped;
                const bool production=ordinaryWhole?!wholeProof.isEmpty():legacyRebuild?!rebuildProof.isEmpty():ProviderRequest::positiveAction(owner)&&
                    (ProviderRequest::explicitLibrarySelection(owner)||EditPlan::montage(owner)||containsAny(purpose,{"剪辑","剪成","旁白","配音","解说","讲解","口播","选材","挑素材","成片","风格剪","混剪"}));
                const auto locator=ScopeEvidence::inspect(owner,!doc["clips"].toArray().isEmpty());
                auto targetIds=ScopeEvidence::targets(doc,locator,false);
                if(locator.currentObject){
                    const auto selected=j["selectedClipId"].toString();
                    if(!ScopeEvidence::referenceRow(doc,selected).isEmpty())targetIds.insert(selected);
                }
                bool explicitTarget=false;
                for(const auto &cid:targetIds)explicitTarget|=ScopeEvidence::referenceRow(doc,cid)["assetId"]==aid;
                const bool binSelection=ProviderRequest::explicitLibrarySelection(owner);
                const bool sourceScope=finiteVisual?sourceCert.value("ranges").toObject().value(aid)==ranges:
                    ordinaryWhole?ProviderRebuild::sourceRange(wholeProof,aid,ranges,path,signature,digest):
                    legacyRebuild?ProviderRebuild::sourceRange(rebuildProof,aid,ranges,path,signature,digest):
                    binSelection?a["kind"]=="video":ProviderRequest::sourceAssetAuthorized(purpose,a,placed.contains(aid),
                    (production||sealed)&&placed.isEmpty(),sealed&&j["timelineRebuild"].toBool())&&
                    (!locator.scoped||explicitTarget||ProviderRequest::namedSource(purpose,a)||sealed);
                if(ProviderRequest::privateText(fullText)||(!manual&&(!(sealed||explicitRead||production||finiteVisual)||!sourceScope))){
                    // Native identification can still satisfy local features.
                    // An ambiguous old route never escalates to remote frame bytes.
                    connection=QJsonObject{{"id","local"},{"kind","local"},{"name","本机识别"},{"vision",false}};
                    automaticVision=false;
                }
            }
            const bool sendVideo = preferVideo && !VideoChannel::route(connection).isEmpty() &&
                !j.value("videoUnavailable").toBool() && filmAttempt==0;
            if (sendVideo) {
                analysisLog["requestedFrames"]=0;
                analysisLog["videoRoute"]=videoRoute;
            }
            Diagnostics::record("analysis.cache_checked", analysisLog);
            if(onlineFilm&&(connection["kind"]=="local"||(!connection["vision"].toBool()&&connection["visionModel"].toString().isEmpty()))){
                releaseSourceAnalysis(id);
                Diagnostics::record("film.step",{{"jobId",Diagnostics::id(id)},{"projectId",Diagnostics::id(pid)},{"stage","analyze"},
                    {"result","vision_required"},{"reason",connection["kind"]=="local"?"source_scope":"model_not_visual"}},Diagnostics::Level::Warning);
                failJob(id,connection["kind"]=="local" ? "请明确本次要剪辑的素材范围，未将画面发给模型。"
                    : "当前模型没有启用看图能力，请选择带「视觉」标记的模型再剪辑。");return;
            }
            // A supplied narrative needs a visual match, not a second local
            // interpretation. Only admit whole videos approved above.
            if(visualBrief && !preferVideo && !singleVision && connection["kind"]=="api" && connection["vision"].toBool() &&
               a["kind"]=="video" && ranges.size()==1 &&
               ranges.first().toObject()["startMs"]==0 && ranges.first().toObject()["endMs"]==a["durationMs"]) {
                releaseSourceAnalysis(id);
                auto sheets=j["filmSheetSources"].toObject();
                sheets[aid]=signature;
                j["filmSheetSources"]=sheets;
                records.append(QJsonObject{{"assetId",aid},{"sheetSource",true},{"contentId",digest},
                    {"sourceRanges",ranges},{"path",path},{"signature",signature}});
                j["analysis"]=records;
                j["phase"]=QString("核对云端选镜素材 · %1/%2").arg(records.size()).arg(required.size());
                j["progress"]=0.1+0.22*records.size()/required.size();
                updateJob(j);queueAdvance(id);return;
            }
            const auto configuredVision = connection["visionModel"].toString();
            const bool vision = connection["vision"].toBool() || !configuredVision.isEmpty();
            const auto model = configuredVision.isEmpty() ? connection["model"].toString() : configuredVision;
            connection["vision"] = vision;
            connection["sessionId"] = id;
            const auto endpoint = connection["kind"] == "local" ? connection["visionEndpoint"].toString()
                                                                 : connection["endpoint"].toString();
#ifdef Q_OS_WIN
            const QString fallbackModel = "SqueezeNet + Tesseract";
            const QString fallbackVariant = "SqueezeNet-Tesseract-adaptive-v1";
#else
            const QString fallbackModel = "Apple Vision";
            const QString fallbackVariant = "AppleVision-adaptive-v1";
#endif
            const QString variant = (strictRead?QStringLiteral("read-local-frame-v2/"):QString{})+
                (visualTextStudy?QStringLiteral("visual-text-v1/"):QString{})+
                (nativeVisual?QStringLiteral("native-visual-evidence-v1/"):QString{})+
                (sourceStudy ? QStringLiteral("source-study-v2/") : titleScan ? QStringLiteral("title-v1/") :
                libraryOnly ? QStringLiteral("bin-v1/") : QString{}) +
                (
                vision ? (sendVideo ? "video-scenes-v1/" : "adaptive-frames-v1/") + connection["id"].toString() + "/" + endpoint + "/" + model
                       : fallbackVariant);
            const auto scopeKey = QString::fromUtf8(QJsonDocument(ranges).toJson(QJsonDocument::Compact));
            const auto identity = strictRead?scopedFrameKey:original.canonicalFilePath() + "|" + variant + "|" + scopeKey;
            analysisLog["visionRoute"] = !vision ? "builtin" : connection["kind"] == "local" ? "local_model" : "remote_model";
            QElapsedTimer analysisTimer;
            analysisTimer.start();
            const auto audioCandidate=std::make_shared<QJsonObject>();
            const auto audioOptions=std::make_shared<AudioTiming::SourceEvidenceOptions>();
            auto useResult = [this, id, epoch = epochs.value(id), a, aid, pid, identity, signature, digest, refresh, previousFrames, ranges, automaticVision, canSkipAsset, sourceStudy, visualTextStudy,
                              analysisLog, analysisTimer,strictRead,needSpeech,needReceipt,nativeVisual,directional,sourceCert,selectedStyle,styleProof,audioCandidate,audioOptions,singleVision,
                              frameFallback=preferVideo && !sendVideo && !VideoChannel::route(connection).isEmpty(),
                              routeId=vision ? connection["id"].toString() : QStringLiteral("local"),
                              routeName=vision ? connection["name"].toString() : db.get("connections", "local")["name"].toString(),
                              routeModel=vision ? model : fallbackModel](QJsonObject result, QString err) {
                if (err.isEmpty() && (routeId == "local" || routeId == "local-vision")) {
                    auto usage = result["usage"].toObject();
                    usage["remoteRequests"] = 0;
                    result["usage"] = usage;
                }
                if (result["reused"].toBool())
                    logUsage(result, {{"id", id}, {"projectId", pid}, {"connectionId", "local"}, {"model", "素材识别缓存"}}, "analysis");
                else logUsage(result, {{"id", id}, {"connectionId", routeId}, {"connectionName", routeName},
                                  {"model", routeModel}, {"projectId", pid}}, "analysis");
                if (epochs.value(id) != epoch || !activeJobs.contains(id))
                    return;
                releaseSourceAnalysis(id);
                if (analysisFileSignature(a["path"].toString()) != signature) {
                    auto fields = analysisLog;
                    fields["reason"] = "source_changed";
                    Diagnostics::record("analysis.identity_failed", fields, Diagnostics::Level::Warning);
                    failJob(id, "识别期间原素材已改变，请重新识别");
                    return;
                }
                auto job = db.get("jobs", id);
                if(singleVision){
                    const auto u = result.value("usage").toObject();
                    if(!err.isEmpty() || result.value("cached")==true || result.value("reused")==true ||
                        u.value("provider")!="api" || u.value("remoteRequests").toInt()<=0){
                        failJob(id,err.isEmpty()?QStringLiteral("指定模型未返回本轮有效画面观察。"):err);
                        return;
                    }
                }
                const auto cert=job.value("sourceScopeCertificate").toObject();
                if(cert.value("kind")=="read"&&!creativeStillCurrent(job)){
                    stopCreativeDraft(job,"原片观察范围已变化，请重新核对。");return;
                }
                if(cert.value("kind")=="finite_visual"&&!SourceScope::finiteCurrent(cert,job.value("turnExecutionContract").toObject(),job,
                    db.get("chat/"+job.value("scope").toString(),job.value("messageId").toString()),db.get("documents",pid))){
                    failJob(id,"片段观察范围已变化，请重新发起。");return;
                }
                const auto skipUnreadable = [&] {
                    auto failed = job["failedLibraryAnalysis"].toArray();
                    failed.append(aid);
                    job["failedLibraryAnalysis"] = failed;
                    updateJob(job);
                    queueAdvance(id);
                };
                auto fields = analysisLog;
                fields["elapsedMs"] = analysisTimer.elapsed();
                fields["framesReported"] = job["analysisFrameCount"].toInt();
                if (!err.isEmpty()) {
                    fields["reason"] = Diagnostics::errorCode(err);
                    fields["stage"] = job["analysisStep"];
                    const auto issue=result.value("filmReplyIssue").toString();
                    if(analysisLog.contains("filmObservationAttempt") && fields["reason"]=="vision_observation_invalid" &&
                       QStringList{"not_json","count_mismatch","empty_description"}.contains(issue)){
                        fields["filmReplyIssue"]=issue;
                        fields["expectedFrames"]=qBound(0,result.value("expectedFrames").toInt(),4);
                        fields["receivedFrames"]=qBound(0,result.value("receivedFrames").toInt(),10000);
                    }
                    const bool retryFilm=job["filmVersion"]==1&&!singleVision&&routeId!="local"&&
                        job.value("filmFrameRetries").toObject().value(aid).toInt()<2&&fields["reason"]=="vision_observation_invalid";
                    fields["action"] = retryFilm ? "film_vision_retry" : automaticVision ? "retry_without_local_model"
                        : canSkipAsset ? "skip_library_asset" : "fail_job";
                    Diagnostics::record("analysis.content_failed", fields, Diagnostics::Level::Warning);
                    if (sourceStudy)
                        Diagnostics::record("source_study.failed", {{"jobId", Diagnostics::id(id)}, {"assetId", Diagnostics::id(aid)},
                            {"reason", "analysis_failed"}, {"retryLocal", automaticVision}}, Diagnostics::Level::Warning);
                    if (retryFilm) {
                        // Keep only the current job's local transcript in memory
                        // across a format retry. Never bypass receipt validation.
                        const auto evidence=audioCandidate->value("evidence").toObject();
                        if(!needReceipt && SpeechEvidence::current(evidence) && evidence["status"]!="unavailable")
                            filmRetryAudio.insert(id,{{"asset",aid},{"signature",signature},{"digest",digest},
                                {"ranges",ranges},{"evidence",evidence}});
                        auto retries=job.value("filmFrameRetries").toObject();
                        retries[aid]=retries.value(aid).toInt()+1;
                        job["filmFrameRetries"]=retries;
                        job["phase"]="重新核对画面与原声";
                        updateJob(job);queueAdvance(id);
                    } else if (automaticVision) {
                        job["automaticVisionUnavailable"] = true;
                        job["visionNotice"] = err;
                        updateJob(job);
                        queueAdvance(id);
                    } else if (canSkipAsset) {
                        skipUnreadable();
                    } else {
                        failJob(id, err);
                    }
                    return;
                }
                if (routeId == "local-vision")
                    job["analysisConnection"] = routeId;
                auto data = result["analysis"].toObject();
                if(directional&&(!SourceScope::directionalObservationCurrent(sourceCert,aid,data)||routeId!="local")){
                    failJob(id,"指定片段缺少可核对的本机画面观察，未修改。");return;
                }
                if(ProviderWholeScope::emptyCreative(job)&&(routeId!="local"||!ProviderWholeScope::emptyCreativeObservation(data,ranges))){
                    failJob(id,"本轮缺少当前本机画面观察。");return;
                }
                if(selectedStyle&&(routeId!="local"||!SelectedStyleComposition::observation(styleProof,aid,data)||
                   SelectedStyleComposition::current(db,job,db.get("documents",pid))!=styleProof)){
                    failJob(id,"所选风格主画面缺少当前本机观察。");return;
                }
                if(nativeVisual){
                    if(!NativeVisualEvidence::current(data,ranges)){
                        failJob(id,"原片画面本机测量待核对，未修改。");return;
                    }
                    // Whole visual selection alone never inherits cached
                    // original speech, even for the same actual asset.
                    if(!needSpeech)data.remove("audio");
                }
                if(strictRead){
                    if(routeId!="local"){failJob(id,"当前证据需要本机识别");return;}
                    data["readScopedLocalVisual"]=true;
                    if(!needSpeech)data.remove("audio");
                    for(auto v:data["segments"].toArray())if(!v.toObject().value("visualProvider").toString().isEmpty()){
                        failJob(id,"原片观察来源待核对");return;
                    }
                }
                if(visualTextStudy&&!VisualTextEvidence::current(data)){
                    failJob(id,"当前画面识别组件不支持文字候选核对，请更新后重试");
                    return;
                }
                if (!previousFrames.isEmpty()) {
                    QMap<qint64, QJsonObject> combined;
                    for (const auto &group : {previousFrames, data["segments"].toArray()})
                        for (const auto &v : group) combined.insert(v.toObject()["sampleMs"].toInteger(), v.toObject());
                    QJsonArray merged;
                    for (const auto &frame : std::as_const(combined)) merged.append(frame);
                    data["segments"] = merged;
                }
                const auto segments = data["segments"].toArray();
                const auto audio = strictRead?data.value("audio").toObject():data["audio"].toObject();
                const auto audioReceipt=audioCandidate->value("receipt").toObject();
                if(needReceipt&&!AudioTiming::sourceEvidenceReceiptCurrent(audioReceipt,audio,a["path"].toString(),ranges,digest,signature)){
                    failJob(id,"原声证据已变化，请重新核对");return;
                }
                if (sourceStudy) {
                    if (job.value("filmVersion")==1 && (routeId=="local" || routeId=="local-vision"))
                        job["filmLocalObservation"]=true;
                    Diagnostics::record("source_study.finished", {{"jobId", Diagnostics::id(id)}, {"assetId", Diagnostics::id(aid)},
                        {"provider", routeId == "local" || routeId == "local-vision" ? "local" : "online"},
                        {"frameCount", segments.size()}, {"cueCount", audio["speech"].toArray().size()},
                        {"modelRetries", data["structuredRetries"].toInt()},
                        {"audioStatus", audio["status"]}, {"speakerStatus", audio["speakerStatus"]}},
                        audio["status"] == "unavailable" ? Diagnostics::Level::Warning : Diagnostics::Level::Info);
                }
                for (const auto &value : ranges) {
                    const auto range = value.toObject();
                    const auto first = range["startMs"].toInteger(), end = range["endMs"].toInteger();
                    const auto observed = std::any_of(segments.begin(), segments.end(), [&](const QJsonValue &entry) {
                        const auto segment = entry.toObject();
                        const auto sample = segment["sampleMs"].toInteger(-1);
                        return sample >= first && sample < end && segment["startMs"].toInteger(-1) >= first &&
                            segment["endMs"].toInteger() <= end && (!segment["description"].toString().trimmed().isEmpty() ||
                            !segment["ocr"].toArray().isEmpty());
                    });
                    if (!observed) {
                        fields["reason"] = "missing_observations";
                        fields["stage"] = "check_coverage";
                        fields[data.contains("videoRoute")?"scenes":"frames"] = segments.size();
                        fields["missingRange"] = QJsonObject{{"startMs", first}, {"endMs", end}};
                        fields["action"] = canSkipAsset ? "skip_library_asset" : "fail_job";
                        Diagnostics::record("analysis.content_failed", fields, Diagnostics::Level::Warning);
                        if (canSkipAsset) {
                            skipUnreadable();
                            return;
                        }
                        failJob(id, QString("素材 %1 在 %2 至 %3 秒没有可用的画面分析")
                            .arg(a["name"].toString()).arg(first / 1000., 0, 'f', 2).arg(end / 1000., 0, 'f', 2));
                        return;
                    }
                }
                if (data["title"].toString() == QFileInfo(data["fileName"].toString()).completeBaseName())
                    data["title"] = QFileInfo(a["path"].toString()).completeBaseName();
                data["fileName"] = QFileInfo(a["path"].toString()).fileName();
                const bool reused = result["reused"].toBool();
                const bool publish = !strictRead&&(!reused || result["updatedAudio"].toBool());
                QString reference;
                try {
                    reference = SourceAnalysis::save(db, digest, ranges, data, identity, signature, publish, refresh);
                } catch (const std::exception &) {
                    fields["reason"] = "index_write_failed";
                    fields["stage"] = "save_knowledge";
                    Diagnostics::record("analysis.content_failed", fields, Diagnostics::Level::Warning);
                    failJob(id, QStringLiteral("无法保存素材识别结果，请检查资料库写入权限"));
                    return;
                }
                fields["result"] = reused ? "reused" : "recognized";
                if (data.contains("videoRoute")) fields["visionRoute"]=data.value("videoRoute");
                fields[data.contains("videoRoute")?"scenes":"frames"] = segments.size();
                fields["workerCacheHit"] = !reused && result["cached"].toBool();
                if(analysisLog.contains("filmObservationAttempt"))
                    fields["filmReusedFrames"]=result["usage"].toObject()["cachedFrames"].toInt();
                fields["published"] = publish;
                Diagnostics::record("analysis.content_resolved", fields);
                QStringList highlights;
                QSet<QString> seen;
                if (sourceStudy&&(!strictRead||needSpeech)) {
                    const auto cues = audio["speech"].toArray();
                    const auto speakers = audio["speakerCount"];
                    if (audio["status"] == "unavailable") highlights << QStringLiteral("原声转录未完成");
                    else if (audio["status"] == "no_audio_track" || audio["status"] == "silence") highlights << QStringLiteral("无可听原声");
                    else if (cues.isEmpty()) highlights << QStringLiteral("有原声 · 未识别到清晰台词");
                    else highlights << QStringLiteral("原声转录 %1 条 · %2").arg(cues.size())
                        .arg(speakers.isDouble() ? QStringLiteral("估计 %1 位说话人").arg(speakers.toInt()) : QStringLiteral("说话人数未确认"));
                }
                for (const auto &value : segments) {
                    const auto segment = value.toObject();
                    const auto description = ManagerContext::safeText(segment["description"].toString(), 86);
                    if (description.isEmpty() || seen.contains(description)) continue;
                    seen.insert(description);
                    const auto time = segment["sampleMs"].toInteger(segment["startMs"].toInteger());
                    highlights << QStringLiteral("原片 %1 秒  %2").arg(time / 1000., 0, 'f', 1).arg(description);
                    if (seen.size() == 3) break;
                }
                QJsonArray rec;
                for (const auto &prior : job["analysis"].toArray())
                    if (prior.toObject()["assetId"] != aid) rec.append(prior);
                QJsonObject record{{"assetId", aid}, {"ref", reference}, {"contentId", digest}, {"cached", result["cached"]},
                                       {"sourceRanges", ranges}, {"path", a["path"]}, {"signature", signature},
                                       {"activityName", a["name"]}, {"activityFrames", int(segments.size())},
                                       {"activityDetail", highlights.join('\n')}};
                if(data.contains("videoRoute")) record["activityVideo"]=data.value("videoRoute");
                if(result.value("usedFrameFallback").toBool() || (frameFallback && !data.contains("videoRoute")))
                    record["activityVideo"]="fallback";
                if(needReceipt){
                    record["audioReceipt"]=audioReceipt;record["audioCacheHit"]=audioCandidate->value("cacheHit").toBool();
                    AudioTiming::publishSourceEvidence(*audioCandidate,*audioOptions);
                }
                rec.append(record);job["analysis"] = rec;
                job.remove("analysisFrameCount");
                job.remove("analysisStep");
                QString text = data["title"].toString();
                for (auto seg : data["segments"].toArray())
                    text += " " + seg.toObject()["description"].toString();
                if (!strictRead && ranges.size() == 1 && ranges.first().toObject()["startMs"].toInteger() == 0 &&
                    ranges.first().toObject()["endMs"].toInteger() >= a["durationMs"].toInteger())
                    db.put(SourceAnalysis::factsSpace, a["path"].toString(), {{"path", a["path"]}, {"text", text.left(8000)}});
                updateJob(job);
                queueAdvance(id);
            };
            j["stage"] = "analyze";
            j["analysisAssetId"] = aid;
            j["analysisFrameCount"] = 0;
            const bool prepareAudio=(strictRead||nativeVisual)?needSpeech:sourceStudy;
            j["analysisStep"] = prepareAudio ? "prepare_audio_and_frames" : "prepare_frames";
            j["phase"] = (prepareAudio ? QStringLiteral("分析原声和画面 · ") : QStringLiteral("分析画面 · ")) + a["name"].toString();
            j["progress"] = 0.10 + 0.22 * records.size() / qMax(1, required.size());
            updateJob(j);
            QJsonObject request{{"op", "analyze"},
                                {"path", a["path"]},
                                {"assetKind", a["kind"]},
                                {"sourceRanges", ranges},
                                {"sourceStudy", sourceStudy},
                                {"durationMs", a["durationMs"]},
                                {"sourceKey", QString::fromLatin1(QCryptographicHash::hash((digest + "|" + variant + "|" + scopeKey + ((refresh||singleVision) ? id : QString{})).toUtf8(),
                                                                                         QCryptographicHash::Sha256).toHex())},
                                {"sampling", sampling},
                                {"cacheDir", SourceAnalysis::cacheDirectory(directory)},
                                {"progressToken", newId()},
                                {"connection", connection}};
            if(sendVideo){
                request["videoUnderstanding"]=true;
                request["videoSound"]=videoSound;
                request["videoHasAudio"]=assetHasOriginalAudio(a);
                request["videoQuality"]=j.value("filmQuality");
                request["videoSignature"]=signature;
                request["videoRevision"]=doc.value("revision");
            }
            if(filmObservation){
                request["filmObservationJob"]=id;
                request["filmObservationAttempt"]=filmAttempt;
            }
            if(visualTextStudy)request["visualTextStudy"]=true;
            if(nativeVisual)request["nativeVisualEvidenceVersion"]=NativeVisualEvidence::version;
            const auto onStage = [this, id, aid, libraryOnly, epoch = epochs.value(id),
                                  lastFrame = QElapsedTimer{}](const QString &event) mutable {
                if (epochs.value(id) != epoch || !activeJobs.contains(id)) return;
                int count = 0, total = 0;
                QString phase, step;
                if (event.startsWith("video-")) {
                    step = "video_understanding";
                    if (event=="video-check") phase="检查 Codex 视频能力";
                    else if (event.startsWith("video-prepare:"))
                        phase=QString("准备视频片段 · %1/%2").arg(event.section(':',1,1),event.section(':',2,2));
                    else if (event=="video-upload") phase="上传本次剪辑区间到 OpenAI";
                    else if (event=="video-openai") phase="OpenAI 正在查看视频";
                    else if (event=="video-codex") phase="Codex 正在查看视频";
                    else if (event=="video-local") phase="在本机核对镜头色调和文字";
                    else if (event=="video-fallback") phase="视频理解不可用，改用当前模型识别画面";
                    else return;
                } else if (event == "analysis-reading") {
                    phase = libraryOnly ? "读取素材库原片" : "读取时间线选中的画面";
                    step = "decode_frames";
                } else if (event == "analysis-observing") {
                    phase = "已抽取画面，正在识别物体和动作";
                    step = "recognize_frames";
                } else if (event.startsWith("frames:")) {
                    const auto parts = event.split(':');
                    if (parts.size() != 3) return;
                    count = parts[1].toInt();
                    total = parts[2].toInt();
                    if (count < 1 || count > total ||
                        (count < total && lastFrame.isValid() && lastFrame.elapsed() < 80)) return;
                    phase = QStringLiteral("已分析 %1/%2 帧画面").arg(count).arg(total);
                    step = "recognize_frames";
                } else {
                    return;
                }
                auto job = db.get("jobs", id);
                if (job["stage"] != "analyze" || job["analysisAssetId"] != aid || job["phase"] == phase) return;
                if (count) {
                    if (count <= job["analysisFrameCount"].toInt()) return;
                    job["analysisFrameCount"] = count;
                    lastFrame.start();
                }
                job["phase"] = phase;
                job["analysisStep"] = step;
                updateJob(job);
            };
            const auto epoch = epochs.value(id);
            auto launch = [this, id, epoch, legacyRebuild, ordinaryWhole, finiteVisual, selectedStyle, styleProof, aid, path, signature, digest, ranges,
                           localVision = connection["id"] == "local-vision", useResult, onStage, reusable](QJsonObject payload) mutable {
                if (epochs.value(id) != epoch || !activeJobs.contains(id)) return;
                const auto stillBound=[this,id,ordinaryWhole,finiteVisual,selectedStyle,styleProof,aid,path,signature,digest,ranges]{
                    const auto current=db.get("jobs",id);
                    const auto scratch=db.get("documents",current.value("projectId").toString());
                    if(selectedStyle){
                        const auto proof=SelectedStyleComposition::current(db,current,scratch);
                        return !proof.isEmpty()&&proof==styleProof&&
                            !current.value("sourceScopeCertificate").isObject()&&
                            proof.value("ranges").toObject().value(aid)==ranges&&
                            ProviderRebuild::sourceRange(proof,aid,ranges,path,signature,digest);
                    }
                    if(finiteVisual){
                        const auto cert=current.value("sourceScopeCertificate").toObject();
                        const auto owner=db.get("chat/"+current.value("scope").toString(),current.value("messageId").toString());
                        return SourceScope::finiteCurrent(cert,current.value("turnExecutionContract").toObject(),current,owner,scratch)&&
                            cert.value("ranges").toObject().value(aid)==ranges&&analysisFileSignature(path)==signature&&digest.size()==64;
                    }
                    const auto proof=ordinaryWhole?ProviderWholeScope::current(db,current,scratch):ProviderRebuild::current(db,current,scratch);
                    return !proof.isEmpty()&&(!proof.value("retryDigests").isObject()||
                        proof.value("retryDigests").toObject().value(aid)==digest)&&
                        ProviderRebuild::sourceRange(proof,aid,ranges,path,signature,digest);
                };
                const bool remote=payload.value("connection").toObject().value("kind")!="local"&&!localVision;
                const auto routeJob=db.get("jobs",id);
                if(!ProjectRoute::jobValid(db,routeJob)){updateJob(ProjectRoute::invalidated(db,routeJob));releaseSourceAnalysis(id);failJob(id,QStringLiteral("目标项目已变化，未分析。"));return;}
                if((selectedStyle||ordinaryWhole||finiteVisual||(legacyRebuild&&remote))&&!stillBound()){
                    releaseSourceAnalysis(id);failJob(id,"重剪原片范围已变化，未发送。");return;
                }
                if (!reusable.isEmpty()) {
                    if (payload.contains("audio")) reusable["audio"] = payload["audio"];
                    useResult({{"analysis", reusable}, {"cached", true}, {"reused", true},
                               {"updatedAudio", payload.contains("audio")}}, {});
                    return;
                }
                const auto accept = [this,id,epoch,legacyRebuild,ordinaryWhole,finiteVisual,selectedStyle,remote,stillBound,useResult, originalAudio=payload.value("audio")](QJsonObject result, QString err) {
                    if(epochs.value(id)!=epoch||!activeJobs.contains(id))return;
                    const auto routeJob=db.get("jobs",id);
                    if(!ProjectRoute::jobValid(db,routeJob)){updateJob(ProjectRoute::invalidated(db,routeJob));releaseSourceAnalysis(id);failJob(id,QStringLiteral("目标项目已变化，未接纳观察。"));return;}
                    if((selectedStyle||ordinaryWhole||finiteVisual||(legacyRebuild&&remote))&&!stillBound()){
                        releaseSourceAnalysis(id);failJob(id,"重剪原片已变化，请重新发起。");return;
                    }
                    // Source timing and factual provenance originate in the
                    // host's local decoder, never a vision-provider rewrite.
                    if(originalAudio.isObject()&&result["analysis"].isObject()) {
                        auto data=result["analysis"].toObject();data["audio"]=originalAudio;result["analysis"]=data;
                    }
                    useResult(result,err);
                };
                if (!localVision) {
                    launchWorker(id, payload, accept, onStage);
                    return;
                }
                runLocalVision(id, "start", [this, id, epoch, payload, accept, onStage](QString err) {
                    if (epochs.value(id) != epoch || !activeJobs.contains(id)) return;
                    if (!err.isEmpty()) { accept({}, err); return; }
                    const auto routeJob=db.get("jobs",id);
                    if(!ProjectRoute::jobValid(db,routeJob)){updateJob(ProjectRoute::invalidated(db,routeJob));releaseSourceAnalysis(id);failJob(id,QStringLiteral("目标项目已变化，未分析。"));return;}
                    launchWorker(id, payload, accept, onStage);
                });
            };
            const auto cachedAudio = reusable["audio"].toObject();
            const auto audioStatus = cachedAudio["status"].toString();
            const bool audioCurrent = !needReceipt&&!audioStatus.isEmpty() && audioStatus != "unavailable" && SpeechEvidence::current(cachedAudio);
            const auto priorFilm=filmRetryAudio.take(id);
            if(filmObservation && filmAttempt>0 && needSpeech && !needReceipt &&
               priorFilm["asset"]==aid && priorFilm["signature"]==signature && priorFilm["digest"]==digest &&
               priorFilm["ranges"]==ranges && priorFilm["evidence"].isObject()){
                *audioCandidate=QJsonObject{{"evidence",priorFilm["evidence"]}};
                request["audio"]=priorFilm["evidence"];
                Diagnostics::record("film.step",{{"jobId",Diagnostics::id(id)},{"projectId",Diagnostics::id(pid)},
                    {"stage","analyze"},{"result","audio_reused"},{"attempt",filmAttempt}});
                launch(request);
            } else if (!reusable.isEmpty() && (!needSpeech || audioCurrent)) {
                launch(request);
            } else if(!needReceipt&&needSpeech&&(visualTextStudy||nativeVisual)&&!priorTextAudio.isEmpty()){
                request["audio"]=priorTextAudio;
                launch(request);
            } else if (needSpeech && a["kind"] == "video" && a["hasAudio"].toBool(true)) {
                if (const auto old = sourceAudioCancels.take(id)) old->store(true);
                const auto token = std::make_shared<std::atomic_bool>(false);
                sourceAudioCancels.insert(id, token);
                *audioOptions=audioOptionsFor(token);
                auto *watch = new QFutureWatcher<QJsonObject>(this);
                connect(watch, &QFutureWatcherBase::finished, this, [this, id, epoch, token, watch, request, launch, audioCandidate, audioOptions, path, ranges, needReceipt]() mutable {
                    const bool current = sourceAudioCancels.value(id) == token;
                    if (current) sourceAudioCancels.remove(id);
                    watch->deleteLater();
                    if (!current || token->load() || epochs.value(id) != epoch || !activeJobs.contains(id)) return;
                    *audioCandidate=watch->result();
                    const auto evidence=audioCandidate->value("evidence").toObject();
                    if(evidence["status"]=="cancelled")return;
                    if(evidence["status"]=="source_changed"||(needReceipt&&!AudioTiming::sourceEvidenceReceiptCurrent(audioCandidate->value("receipt").toObject(),
                        evidence,path,ranges,audioOptions->digest,audioOptions->signature))){
                        failJob(id,"识别期间原片证据已改变，请重新识别");return;
                    }
                    request["audio"] = evidence;
                    launch(request);
                });
                watch->setFuture(QtConcurrent::run([path, ranges, options=*audioOptions] {
                    return AudioTiming::sourceEvidenceCandidate(path, ranges, options);
                }));
            } else {
                if (needSpeech) request["audio"] = QJsonObject{{"status", "no_audio_track"}, {"speech", QJsonArray{}},
                    {"speakerCount", 0}, {"speakerStatus", "no_audio_track"}};
                launch(request);
            }
            return;
        }
    }
    if (records.size() != required.size()) {
        failJob(id, "时间线引用的素材无效，请重新关联视频后重试");
        return;
    }
    if (j["analysisOnly"].toBool()) {
        j["phase"] = "画面分析已保存";
        j["reply"] = QString("已保存 %1 个素材的画面分析。").arg(records.size());
        finishJob(j);
        return;
    }
    j["stage"] = "plan";
    j.remove("analysisAssetId");
    j.remove("analysisFrameCount");
    j.remove("analysisStep");
    j["analysisRanges"] = required;
    updateJob(j);
    queueAdvance(id);
}
