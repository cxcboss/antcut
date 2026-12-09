#include "chatstylelearning.h"
#include "common.h"
#include "core/analysisinput.h"
#include "core/sourceanalysis.h"
#include "core/diagnostics.h"
#include "core/managercontext.h"
#include "core/edits.h"
#include "core/files.h"
#include "editplan.h"
#include "media/audiotiming.h"
#include "media/mediaengine.h"
#include "studio.h"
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
    return j["status"] == "completed" || j["status"] == "failed" || j["status"] == "cancelled";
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
bool Studio::send(const QString &input) {
    QElapsedTimer timer;
    timer.start();
    bool accepted = false;
    safe([&] {
        auto prompt = input.trimmed();
        require(!prompt.isEmpty(), "请输入消息");
        const QString s = scope(), id = newId();
        const bool management = s == "home";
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
        const auto linked = db.list("attachment/" + s);
        const auto connection = management ? managerConnectionId() : activeConnectionId();
        QJsonObject msg{{"id", id},
                        {"role", "user"},
                        {"text", prompt},
                        {"status", outstanding ? "queued" : "pending"},
                        {"attachments", linked},
                        {"styleId", activeStyleId()},
                        {"skillId", activeSkillId()},
                        {"connectionId", connection},
                        {"requestedModel", chatModel(connection, management)},
                        {"createdAt", nowISO()},
                        {"playheadMs", media->positionMs()},
                        {"selectedClipId", selection},
                        {"selectedClipIds", QJsonArray::fromStringList(clipSelection)}};
        if (management) {
            msg["editorConnectionId"] = activeConnectionId();
            msg["editorModel"] = chatModel(activeConnectionId(), false);
        }
        if (!credentials.isEmpty())
            msg["credentialSetup"] = true;
        db.transaction([&] {
            recordMessage(s, msg);
            for (auto v : linked)
                db.erase("attachment/" + s, v.toObject()["id"].toString());
            db.erase("draftText", s);
        });
        pendingDrafts.remove(s);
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
void Studio::dispatchMessage(const QString &s, QJsonObject m) {
    dispatching.insert(s, m["id"].toString());
    setMessageStatus(s, m["id"].toString(), "running");
    emit conversationChanged();
    emit jobsChanged();
    if (dispatching.value(s) != m["id"].toString()) return;
    const auto p = m["text"].toString();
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
            const auto style = learnProjectStyle(s, *learning, false);
            const auto ref = ChatStyleLearning::projectReference(db.get("documents", s), style);
            const auto route = ChatStyleLearning::cloudId(m);
            const auto conn = learningConnection(route, route.isEmpty() ? QString{} : m["requestedModel"].toString(), ref.needsVision);
            const QJsonObject request{{"op", "learn"}, {"path", ref.paths.first()}, {"paths", QJsonArray::fromStringList(ref.paths)},
                {"style", style}, {"dimensions", ref.needsVision ? QJsonArray{"scene", "writing"} : QJsonArray{"writing"}},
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
                        db.put("styles", learned["id"].toString(), learned);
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
            style["name"] = QFileInfo(references.first()).completeBaseName() + " · 参考风格";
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
                  {"path", references[index]},
                  {"style", style},
                  {"dimensions", dimensions},
                  {"requireOnlineStudy", !voiceOnly},
                  {"cacheDir", directory + "/analysis"},
                  {"connection", connection}},
                 [this, s, m, files, batch, mid, index, styleId, previousVersion, usageRoute](QJsonObject result,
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
    auto prompt = m["text"].toString();
    auto att = m["attachments"].toArray();
    QString continuedFrom;
    if (s != "home" && files.isEmpty() && att.isEmpty() && continuesFilm(prompt)) {
        db.visitNewest("jobHeads", [&](const QString &id, const QJsonObject &previous) {
            if (previous["projectId"] != s || previous["scope"] != s || previous["manager"].toBool() ||
                (!previous["sourceStudy"].toBool() && !EditPlan::montage(previous["prompt"].toString()))) return true;
            if (previous["status"] != "completed" || previous["index"].toInt() == 0 ||
                previous["expertReview"].toObject()["status"] == "needsChanges") {
                prompt = previous["prompt"].toString();
                continuedFrom = id;
            }
            return false;
        });
    }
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
    const bool requestedStyle = !matchedStyle.isEmpty() || m["referenceStyle"].isObject();
    if (m["referenceStyle"].isObject())
        style = m["referenceStyle"].toObject();
    QString looseName;
    for (auto v : att) {
        auto a = v.toObject();
        if (a["role"] != "reference" &&
            (a["kind"] == "audio" || a["kind"] == "image" || a["kind"] == "subtitle")) {
            looseName = QFileInfo(a["path"].toString()).completeBaseName();
            break;
        }
    }
    db.transaction([&] {
        auto owner = db.get("chat/" + s, mid);
        const auto earlyGuides = owner.take("earlyGuides");
        if (earlyGuides.isArray()) recordMessage(s, owner);
        auto add = [&](QString pid, QStringList reads, QString name, bool automatic) {
            if (pid.isEmpty() && (!reads.isEmpty() || !looseName.isEmpty())) {
                name = uniqueGeneratedTitle(reads.isEmpty() ? looseName : name, {});
                pid = createDocument(name);
            }
            QString id = newId();
            auto st = style;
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
                {"attachments", att},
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
            if (!continuedFrom.isEmpty()) j["continuedFrom"] = continuedFrom;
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
            }
            db.put("jobs", id, j);
            db.put("jobHeads", id, jobSummary(j));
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
        if (autoMemory() && s != "home" && !containsAny(prompt, {"这批", "本批"})) {
            const auto preference = ManagerContext::preference(prompt);
            if (!preference.isEmpty() && ManagerContext::explicitMemory(prompt).isEmpty())
                remember(preference, containsAny(prompt, {"全局", "所有项目"}) ? "global" : s, "剪辑助手对话");
        }
        if (!dispatchStep.isEmpty())
            db.markApplied(dispatchStep);
    });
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
void Studio::updateJob(QJsonObject j) {
    j["updatedAt"] = nowISO();
    const QString id = j["id"].toString();
    const auto previous = db.get("jobHeads", id);
    db.transaction([&] {
        db.put("jobs", id, j);
        db.put("jobHeads", id, jobSummary(j));
    });
    if (j["status"] != previous["status"] || j["stage"] != previous["stage"]) {
        Diagnostics::record("job.state", {{"jobId", Diagnostics::id(j["id"])}, {"projectId", Diagnostics::id(jobSummary(j)["projectId"])},
                            {"stage", j["stage"]}, {"status", j["status"]}, {"commandIndex", j["index"].toInt()},
                            {"commandCount", j["commands"].toArray().size()}});
    }
    if (j["status"] != previous["status"] || j["stage"] != previous["stage"] ||
        j["index"] != previous["index"] || j["activityStepId"] != previous["activityStepId"]) {
        emit jobsChanged();
    } else if (!jobProgressTimer.isActive()) {
        jobProgressTimer.start();
    }
}
void Studio::pump() {
    if (pumping || shuttingDown)
        return;
    pumping = true;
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
        auto start = [&](const QJsonObject &head) {
            const auto id = head["id"].toString();
            activeJobs.insert(id);
            auto job = db.get("jobs", id);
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
            queueAdvance(id);
        };
        for (const auto &j : std::as_const(waiting)) {
            if (!j["manager"].toBool() || (managing && j["stage"] != "awaitAnalysis"))
                continue;
            start(j);
            managing = managing || j["stage"] != "awaitAnalysis";
        }
        while (editing < 2) {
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
            start(*next);
            ++editing;
            ++runningByMessage[next->value("messageId").toString()];
            const auto project = next->value("projectId").toString();
            if (!project.isEmpty()) busyProjects.insert(project);
            waiting.erase(next);
        }
    } catch (...) {
        pumping = false;
        throw;
    }
    pumping = false;
}
void Studio::queueAdvance(const QString &id, int ms) {
    const auto epoch = epochs.value(id);
    QTimer::singleShot(ms, this, [this, id, epoch] {
        if (epochs.value(id) != epoch || !activeJobs.contains(id))
            return;
        try {
            advance(id);
        } catch (const std::exception &e) {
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
    db.transaction([&] {
        db.saveDocument(draft);
        db.put("jobs", id, job);
        db.put("jobHeads", id, jobSummary(job));
    });
    Diagnostics::record("timeline_rebuild.started", {{"jobId", Diagnostics::id(id)},
        {"projectId", Diagnostics::id(target)}, {"assetCount", imports.size()}, {"oldClipCount", original["clips"].toArray().size()}});
}

void Studio::advance(const QString &id) {
    if (shuttingDown || !activeJobs.contains(id) || workers.contains(id) || cliWorkers.contains(id))
        return;
    auto j = db.get("jobs", id);
    if (j["status"] != "running")
        return;
    const QString stage = j["stage"].toString();
    const auto target = j["timelineRebuildTarget"].toString(j["projectId"].toString());
    if (!target.isEmpty() && stage != "export")
        require(db.get("projects", target)["trashedAt"].toString().isEmpty(), "项目已移到最近删除，恢复后可重试");
    if (stage == "prepare" && !j["timelineRebuild"].toBool() && !target.isEmpty() && j["scope"] == target &&
        !j["analysisOnly"].toBool() && requestsTimelineRebuild(editIntent(j)))
        beginTimelineRebuild(j);
    const auto pid = j["projectId"].toString();
    if (stage == "manage") {
        planHomeJob(j);
        return;
    }
    if (stage == "awaitAnalysis") {
        continueHomeAnalysis(j);
        return;
    }
    if (stage == "execute" && !j["manager"].toBool() && !j["guides"].toArray().isEmpty() && !j["handlingGuides"].toBool()) {
        applyGuides(j);
        return;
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
        bool reuse =
            containsAny(prompt, {"已有字幕", "原字幕", "配套字幕", "原有字幕", "同名字幕", "现有字幕"});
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
            if (j["verifiedEditing"].toBool() &&
                j["verifiedRevision"].toInteger(-1) != db.get("documents", pid)["revision"].toInteger()) {
                j["checkingCompletion"] = true;
                j["stage"] = "plan";
                j["phase"] = "正在按原要求核对已保存的草稿";
                updateJob(j);
                queueAdvance(id);
                return;
            }
            if (j["timelineRebuildTarget"].isString()) publishTimelineRebuild(j);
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
        recordMessage(pid, message);
        emit conversationChanged();
        dispatchNext(pid);
    });
}

void Studio::releaseSourceAnalysis(const QString &jobId) {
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
    const auto doc = db.get("documents", pid);
    const auto required = requiredVideoRanges(j, doc);
    bool sourceStudy = j["sourceStudy"].toBool();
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
                record["signature"] == analysisFileSignature(asset["path"].toString()) &&
                !db.get(SourceAnalysis::dataSpace, record["ref"].toString()).isEmpty())
                records.append(record);
        }
    }
    j["analysis"] = records;
    if (!pid.isEmpty()) {
        for (const auto &v : assets) {
            const auto a = v.toObject();
            const auto aid = a["id"].toString();
            const auto ranges = required[aid].toArray();
            const bool libraryOnly = !j["analysisOnly"].toBool() && !placed.contains(aid);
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
            if (analysisOwners.contains(digest)) {
                if (analysisOwners.value(digest) != id && !analysisWaiters.contains(digest, id))
                    analysisWaiters.insert(digest, id);
                return;
            }
            analysisOwners.insert(digest, id);
            const bool refresh = j["analysisRequest"].toObject()["refresh"].toBool();
            auto reusable = SourceAnalysis::lookup(db, digest, ranges);
            if (refresh) {
                sourceStudy |= reusable["audio"].isObject();
                reusable = {};
            }
            const bool titleScan = j["nameFromContent"].toBool() || j["autoName"].toBool();
            auto sampling = analysisSampling(ranges, qMax(a["width"].toInt(), a["height"].toInt()),
                QThread::idealThreadCount(), physicalMemoryBytes(), libraryOnly, titleScan, sourceStudy && a["kind"] == "video");
            const auto sampleCount = sampling["samples"].toArray().size();
            QJsonArray previousFrames;
            if (!refresh && reusable.isEmpty()) {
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
            analysisLog["sourceStudy"] = sourceStudy;
            analysisLog["libraryOnly"] = libraryOnly;
            Diagnostics::record("analysis.cache_checked", analysisLog);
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
            if (capabilities.contains(selected) || officialImages || (sourceStudy && officialVisionModel(connection))) {
                connection["vision"] = true;
                connection["visionModel"] = selected;
            }
            bool automaticVision = false;
            if (!connection["vision"].toBool() && connection["visionModel"].toString().isEmpty()) {
                if (!j["automaticVisionUnavailable"].toBool()) {
                    const auto installed = db.get("connections", "local-vision");
                    if (!installed.isEmpty()) {
                        connection = installed;
                        automaticVision = true;
                    }
                }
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
            const QString variant = (sourceStudy ? QStringLiteral("source-study-v2/") : titleScan ? QStringLiteral("title-v1/") :
                libraryOnly ? QStringLiteral("bin-v1/") : QString{}) +
                (
                vision ? "adaptive-frames-v1/" + connection["id"].toString() + "/" + endpoint + "/" + model
                       : fallbackVariant);
            const auto scopeKey = QString::fromUtf8(QJsonDocument(ranges).toJson(QJsonDocument::Compact));
            const auto identity = original.canonicalFilePath() + "|" + variant + "|" + scopeKey;
            analysisLog["visionRoute"] = !vision ? "builtin" : connection["kind"] == "local" ? "local_model" : "remote_model";
            QElapsedTimer analysisTimer;
            analysisTimer.start();
            auto useResult = [this, id, epoch = epochs.value(id), a, aid, pid, identity, signature, digest, refresh, previousFrames, ranges, automaticVision, libraryOnly, sourceStudy,
                              analysisLog, analysisTimer,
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
                    fields["action"] = automaticVision ? "retry_without_local_model"
                        : libraryOnly && !sourceStudy ? "skip_library_asset" : "fail_job";
                    Diagnostics::record("analysis.content_failed", fields, Diagnostics::Level::Warning);
                    if (sourceStudy)
                        Diagnostics::record("source_study.failed", {{"jobId", Diagnostics::id(id)}, {"assetId", Diagnostics::id(aid)},
                            {"reason", "analysis_failed"}, {"retryLocal", automaticVision}}, Diagnostics::Level::Warning);
                    if (automaticVision) {
                        job["automaticVisionUnavailable"] = true;
                        job["visionNotice"] = err;
                        updateJob(job);
                        queueAdvance(id);
                    } else if (libraryOnly && !sourceStudy) {
                        skipUnreadable();
                    } else {
                        failJob(id, err);
                    }
                    return;
                }
                if (routeId == "local-vision")
                    job["analysisConnection"] = routeId;
                auto data = result["analysis"].toObject();
                if (!previousFrames.isEmpty()) {
                    QMap<qint64, QJsonObject> combined;
                    for (const auto &group : {previousFrames, data["segments"].toArray()})
                        for (const auto &v : group) combined.insert(v.toObject()["sampleMs"].toInteger(), v.toObject());
                    QJsonArray merged;
                    for (const auto &frame : std::as_const(combined)) merged.append(frame);
                    data["segments"] = merged;
                }
                const auto segments = data["segments"].toArray();
                const auto audio = data["audio"].toObject();
                if (sourceStudy) {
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
                        fields["frames"] = segments.size();
                        fields["missingRange"] = QJsonObject{{"startMs", first}, {"endMs", end}};
                        fields["action"] = libraryOnly && !sourceStudy ? "skip_library_asset" : "fail_job";
                        Diagnostics::record("analysis.content_failed", fields, Diagnostics::Level::Warning);
                        if (libraryOnly && !sourceStudy) {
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
                const bool publish = !reused || result["updatedAudio"].toBool();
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
                fields["frames"] = segments.size();
                fields["workerCacheHit"] = !reused && result["cached"].toBool();
                fields["published"] = publish;
                Diagnostics::record("analysis.content_resolved", fields);
                QStringList highlights;
                QSet<QString> seen;
                if (sourceStudy) {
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
                rec.append(QJsonObject{{"assetId", aid}, {"ref", reference}, {"contentId", digest}, {"cached", result["cached"]},
                                       {"sourceRanges", ranges}, {"path", a["path"]}, {"signature", signature},
                                       {"activityName", a["name"]}, {"activityFrames", int(segments.size())},
                                       {"activityDetail", highlights.join('\n')}});
                job["analysis"] = rec;
                job.remove("analysisFrameCount");
                job.remove("analysisStep");
                QString text = data["title"].toString();
                for (auto seg : data["segments"].toArray())
                    text += " " + seg.toObject()["description"].toString();
                if (ranges.size() == 1 && ranges.first().toObject()["startMs"].toInteger() == 0 &&
                    ranges.first().toObject()["endMs"].toInteger() >= a["durationMs"].toInteger())
                    db.put(SourceAnalysis::factsSpace, a["path"].toString(), {{"path", a["path"]}, {"text", text.left(8000)}});
                updateJob(job);
                queueAdvance(id);
            };
            j["stage"] = "analyze";
            j["analysisAssetId"] = aid;
            j["analysisFrameCount"] = 0;
            j["analysisStep"] = sourceStudy ? "prepare_audio_and_frames" : "prepare_frames";
            j["phase"] = (sourceStudy ? QStringLiteral("分析原声和画面 · ") : QStringLiteral("分析画面 · ")) + a["name"].toString();
            j["progress"] = 0.10 + 0.22 * records.size() / qMax(1, required.size());
            updateJob(j);
            QJsonObject request{{"op", "analyze"},
                                {"path", a["path"]},
                                {"assetKind", a["kind"]},
                                {"sourceRanges", ranges},
                                {"sourceStudy", sourceStudy},
                                {"durationMs", a["durationMs"]},
                                {"sourceKey", QString::fromLatin1(QCryptographicHash::hash((digest + "|" + variant + "|" + scopeKey + (refresh ? id : QString{})).toUtf8(),
                                                                                         QCryptographicHash::Sha256).toHex())},
                                {"sampling", sampling},
                                {"cacheDir", SourceAnalysis::cacheDirectory(directory)},
                                {"progressToken", newId()},
                                {"connection", connection}};
            const auto onStage = [this, id, aid, libraryOnly, epoch = epochs.value(id),
                                  lastFrame = QElapsedTimer{}](const QString &event) mutable {
                if (epochs.value(id) != epoch || !activeJobs.contains(id)) return;
                int count = 0, total = 0;
                QString phase, step;
                if (event == "analysis-reading") {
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
            auto launch = [this, id, epoch, localVision = connection["id"] == "local-vision", useResult, onStage, reusable](QJsonObject payload) mutable {
                if (epochs.value(id) != epoch || !activeJobs.contains(id)) return;
                if (!reusable.isEmpty()) {
                    if (payload.contains("audio")) reusable["audio"] = payload["audio"];
                    useResult({{"analysis", reusable}, {"cached", true}, {"reused", true},
                               {"updatedAudio", payload.contains("audio")}}, {});
                    return;
                }
                if (!localVision) {
                    launchWorker(id, payload, useResult, onStage);
                    return;
                }
                runLocalVision(id, "start", [this, id, epoch, payload, useResult, onStage](QString err) {
                    if (epochs.value(id) != epoch || !activeJobs.contains(id)) return;
                    if (!err.isEmpty()) { useResult({}, err); return; }
                    launchWorker(id, payload, useResult, onStage);
                });
            };
            const auto audioStatus = reusable["audio"].toObject()["status"].toString();
            if (!reusable.isEmpty() && (!sourceStudy || (!audioStatus.isEmpty() && audioStatus != "unavailable"))) {
                launch(request);
            } else if (sourceStudy && a["kind"] == "video" && a["hasAudio"].toBool(true)) {
                auto *watch = new QFutureWatcher<QJsonObject>(this);
                connect(watch, &QFutureWatcherBase::finished, this, [watch, request, launch]() mutable {
                    request["audio"] = watch->result();
                    watch->deleteLater();
                    launch(request);
                });
                watch->setFuture(QtConcurrent::run(AudioTiming::sourceEvidence, a["path"].toString(), ranges));
            } else {
                if (sourceStudy) request["audio"] = QJsonObject{{"status", "no_audio_track"}, {"speech", QJsonArray{}},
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
