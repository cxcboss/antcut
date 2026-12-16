#include "common.h"
#include "referencecaptions.h"
#include "filmboard.h"
#include "stylenames.h"
#include "core/diagnostics.h"
#include "media/mediaengine.h"
#include "reference_model_fixture.h"
#include "studio.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QEventLoop>
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QTimer>
#include <sqlite3.h>

namespace {
QVariantMap find(const QVariantList &items, const QString &key, const QVariant &value) {
    for (const auto &item : items)
        if (item.toMap().value(key) == value)
            return item.toMap();
    return {};
}
void waitFor(Studio &studio, const std::function<bool()> &ready) {
    QElapsedTimer timer;
    timer.start();
    while (!ready()) {
        require(studio.error().isEmpty(), studio.error());
        require(timer.elapsed() < 420000, "等待超时 · " + studio.status());
        QEventLoop loop;
        QTimer::singleShot(35, &loop, &QEventLoop::quit);
        loop.exec();
    }
}
void verifyFilmSourceChange(const QString &dir) {
    const auto path=dir+"/source.bin";
    auto write=[&](const QByteArray &bytes){
        QFile file(path);
        require(file.open(QIODevice::WriteOnly)&&file.write(bytes)==bytes.size(),"无法生成测试素材");
    };
    write("original");
    const auto stamp=analysisFileSignature(path);
    const auto digest=SourceAnalysis::fileDigest(path,stamp);
    QJsonObject asset{{"path",path},{"id","A"},{"contentSignature",stamp},{"contentId",digest},{"durationMs",1500}};
    const QJsonObject ranges{{"A",QJsonArray{}}};
    auto capture=[&]{return FilmBoard::capture({{"assets",QJsonArray{asset}}},ranges);};
    auto fresh=[&](const QJsonObject &sources){
        return FilmBoard::fresh({{"filmSources",sources}},{{"assets",QJsonArray{asset}}});
    };
    require(!digest.isEmpty()&&fresh(capture()),"未变化的素材应直接通过");
    asset["contentSignature"]=stamp.section('/',0,1)+"/1";
    const auto pending=capture();
    require(!fresh(pending)&&FilmBoard::checkSourceBytes(pending["A"].toObject()).isEmpty(),"属性变化应核对文件内容");
    auto checked=pending["A"].toObject();
    checked.remove("verifyDigest");
    require(fresh({{"A",checked}}),"相同内容应允许剪辑");
    write("replaced");
    const auto changed=capture();
    require(!fresh(changed)&&FilmBoard::checkSourceBytes(changed["A"].toObject())=="source_changed","同大小替换未拦截");
    require(QFile::remove(path)&&!fresh({{"A",checked}}),"删除后原片校验未失效");
    require(FilmBoard::checkSourceBytes(changed["A"].toObject())=="source_fingerprint_unavailable","核对时丢失原片");
    bool refused=false;
    try { capture(); } catch(const std::exception &) { refused=true; }
    require(refused,"缺失文件被接受");
}
void verifyLineTiming(){
    const QJsonObject sample{{"scene","红球停下"},{"reason","反差"},{"line","我先不跑。"},{"file","ignored"}};
    QJsonObject legacy{{"writing","轻快解说"},{"referenceStudy",QJsonObject{{"examples",QJsonArray{sample}},
        {"narrative",QJsonObject{{"persona","/Users/example/private.mp4"},{"naming","按动作起名"}}}}}};
    const auto speech=FilmBoard::referenceWriting(legacy,true);
    require(speech["referenceExamples"].toArray().first().toObject()["line"]==sample["line"] &&
        !speech["referenceExamples"].toArray().first().toObject().contains("file") &&
        !speech["narrative"].toObject().contains("persona"),"样片台词没有按可用字段传给剪辑");
    require(!FilmBoard::referenceWriting(legacy,false)["referenceExamples"].toArray().first().toObject().contains("line"),
        "无文案任务不应传样片原话");
    QJsonObject mixed{{"referenceStudy",QJsonObject{{"medianCaptionChars",8}}}};
    copyStyleDimension(mixed,legacy,"writing");
    require(FilmBoard::referenceWriting(mixed,true)==speech && mixed["referenceStudy"].toObject()["medianCaptionChars"]==8,
        "混搭文案时称呼、样例或原字幕样式丢失");
    copyStyleDimension(mixed,{{"writing","新闻播报"}},"writing");
    require(!FilmBoard::referenceWriting(mixed,true).contains("narrative"),"换文案后仍带旧人称");
    const QList<FilmBoard::Cue> original{{0,3200,"小跑哥",true},{3200,1300,"原话",false},{5100,3100,"又是你",true}};
    QList<FilmBoard::Cue> review{{0,7000,"小跑哥",true},{3300,1000,"不要盖住原声",true},{4600,1200,"有意留白",true},{5200,4200,"又是你",true}};
    require(FilmBoard::keepSpeechWindows(review,original)&&review.size()==3 && review[0].duration==3200 &&
        !review[1].speak && review[1].text=="原话" && review[1].start==3200 && review[1].duration==1300 &&
        review[2].start==5200 && review[2].duration==3000,"复审覆盖原声、留白或字幕");
    review={{3500,1800,"越界",true}};
    require(!FilmBoard::keepSpeechWindows(review,original) && review.isEmpty(),"无有效复审应回退原方案");
    QJsonArray sources;
    for(int length:{3919,3551,3044})
        sources.append(QJsonObject{{"source",sources.size()+1},{"ranges",QJsonArray{QJsonObject{{"startMs",120},{"endMs",120+length}}}}});
    auto budget=FilmBoard::referenceBudget(sources,9000);
    qint64 sum=0;
    for(auto v:budget){
        const auto shot=v.toObject();
        const auto len=shot["durationMs"].toInteger();
        require(FilmBoard::covers(sources[shot["source"].toInt()-1].toObject()["ranges"].toArray(),shot["inMs"].toInteger(),len),"时长建议越过选区");
        sum+=len;
    }
    require(sum==9000 && FilmBoard::referenceBudget(sources,11000).isEmpty() &&
            FilmBoard::referenceBudget(sources,2000).isEmpty(),"参考风格短片时长建议不合法");
    const QJsonObject style{{"referenceStudy",QJsonObject{{"medianCaptionChars",9}}},
                            {"captionStyle",QJsonObject{{"captionY",.93},{"fontSizeRatio",.061}}}};
    const QString text="走进这家店，先来看看虾寿司，接下来你想尝哪一盘？";
    for(const auto &size:{QSize(720,1280),QSize(1920,1080),QSize(720,720)}){
        auto parts=ReferenceCaptions::lines(text,style,{{"width",size.width()},{"height",size.height()}});
        require(parts.size()==3&&parts.toVariantList().value(1)=="先来看看虾寿司，","参考字幕没有按句切分");
        auto times=ReferenceCaptions::boundaries(parts,0,9000,{1400,2600,4900,7200});
        require(times==QList<qint64>{0,2600,4900,9000},"字幕越过相邻切点");
        require(ReferenceCaptions::boundaries(parts,1000,900,{}).isEmpty(),"短字幕切分过密");
    }
    const QString emoji="今天看看这个👩‍🍳做的新品，然后再去街边逛逛。";
    QString copy;
    for(auto line:ReferenceCaptions::lines(emoji,style,{})) copy+=line.toString();
    require(copy==emoji,"逐字文稿被改写");
}

void verifySettings(const QString &directory, MediaEngine &media) {
    QJsonObject plain{{"id", "plain"}, {"name", "自然解说"}, {"systemVoice", "Tingting"},
                      {"voice", "普通话 · 婷婷"}, {"version", 1}};
    {
        Store old(directory);
        old.put("styles", "plain", plain);
        old.put("styles", "shop-visit",
                {{"id", "shop-visit"}, {"name", "探店剪辑"}, {"builtIn", true}, {"version", 2},
                 {"writing", "用第一人称口语，先给画面里最有记忆点的细节，再说进店、环境、出品和可见体验。价格、位置和口味有明确依据时才讲。"},
                 {"writingExample", "一进门，我先注意到了这整面开放式吧台。镜头往近一点，刚出炉的面包还在冒热气。"},
                 {"pace", "开场利落，环境略过，出品特写留白"}, {"voicePreset", "system"}, {"voice", "macOS 系统语音"},
                 {"features", QJsonObject{{"rateWPM", 208}}},
                 {"captionStyle", QJsonObject{{"fontSize", 46}, {"color", "#ffffff"}, {"verticalAlign", "bottom"},
                                              {"bold", true}, {"backplate", false}, {"outlineEnabled", true}}}});
        old.put("app", "preferences", {{"activeConnectionId", "my-api"}});
    }
    {
        Studio studio(directory, &media);
        int localPresets = 0, edgePresets = 0;
        for (const auto &entry : studio.voiceOptions()) {
            const auto backend = entry.toMap()["backend"].toString();
            if (backend == "antbot") ++localPresets;
            if (backend == "edge" || backend == "azure") ++edgePresets;
        }
        require(localPresets == 10 && edgePresets == 11, "未部署完整搬运蚁音色清单");
        const auto animation = find(studio.styles(), "id", "kids-animation");
        const auto children = find(studio.styles(), "id", "kids-craft");
        const auto shop = find(studio.styles(), "id", "shop-visit");
        require(animation["name"] == "儿童动画" && animation["voicePreset"] == "antbot:nailong" &&
                    children["name"] == "儿童手工" && children["voicePreset"] == "antbot:xiaojiejie" &&
                    shop["name"] == "探店博主" && shop["voicePreset"] == "antbot:narrator-shuai",
                "缺少内置风格，或出厂探店风格未升级");
        for (const auto &style : {animation, children, shop}) {
            require(style["builtIn"].toBool() && !style["writing"].toString().isEmpty() &&
                        !style["writingExample"].toString().isEmpty() && !style["pace"].toString().isEmpty() &&
                        !style["editNotes"].toString().isEmpty() && !style["captionStyle"].toMap().isEmpty() &&
                        !find(studio.voiceOptions(), "id", style["voicePreset"]).isEmpty(),
                    "内置风格缺少剪辑规则、文案、节奏、字幕或可选音色");
        }
        studio.setActiveStyleId(shop["id"].toString());
        require(studio.activeStyleId() == "shop-visit", "升级后的探店风格无法通过原 ID 选用");
        studio.saveStyle({{"id", "kids-craft"}, {"name", "亲子手工"}, {"voicePreset", "azure:zh-CN-XiaoyiNeural"},
                          {"writingExample", "跟我来，看看纸片怎么变。"},
                          {"captionStyle", QVariantMap{{"color", "#efefff"}, {"fontSize", 62}, {"verticalAlign", "top"}}}});
        require(studio.activeConnectionId() == "my-api", "升级改变了用户连接");
        require(find(studio.connections(), "id", "codex-official")["kind"] == "codex", "缺少官方 Codex");
        const auto defaultId = studio.voiceOptions().first().toMap().value("id").toString();
        require(find(studio.styles(), "id", "plain")["voicePreset"] == defaultId, "出厂音色未升级");
        studio.saveStyle({{"id", "plain"}, {"voicePreset", "system"}, {"voice", "我的系统声音"}});
        studio.setActiveConnectionId("codex-official");
    }
    Studio reopened(directory, &media);
    require(reopened.activeConnectionId() == "codex-official", "未保存选中的 Codex");
    require(find(reopened.styles(), "id", "plain")["voicePreset"] == "system", "用户音色被重复迁移");
    require(reopened.activeStyleId() == "shop-visit", "已选内置风格在重开后丢失");
    const auto edited = find(reopened.styles(), "id", "kids-craft");
    require(edited["name"] == "亲子手工" && edited["voicePreset"] == "azure:zh-CN-XiaoyiNeural" &&
                edited["captionStyle"].toMap()["fontSize"] == 62 && edited["captionStyle"].toMap()["verticalAlign"] == "top",
            "重新打开覆盖了内置风格的编辑结果");
}

void verifyReferenceCommit(const QString &directory, MediaEngine &media) {
    const QDir logDir(Diagnostics::logDirectory(directory));
    Diagnostics::Session diagnostics(logDir.path());
    Studio studio(directory, &media);
    SampleEndpoint endpoint;
    const auto address = QString("http://127.0.0.1:%1/v1").arg(endpoint.server.serverPort());
    require(studio.saveConnection({{"id", "reference-fixture"}, {"name", "参考文案验收"}, {"kind", "api"},
                                   {"model", "style"}, {"endpoint", address}}), "无法配置参考文案模型");
    const auto learn = [&](const QUrl &url) { studio.learnStyleFiles("plain", {url}, {"writing"}, "reference-fixture", "style"); };
    const auto initial = find(studio.styles(), "id", "plain");
    endpoint.narrative={{"perspective","玩家自称我，转述时才换人称"},{"naming","给着急的配角取反差外号"},
        {"flow","先犹豫后改口"},{"humor","把开头的自夸用在结尾"},{"arc",QJsonArray{1}},{"untrusted","ignored"}};
    const auto script = QDir(directory).filePath("文案.txt");
    QFile scriptFile(script);
    require(scriptFile.open(QIODevice::WriteOnly) && scriptFile.write("我说不急，慢半拍倒先跑了。我？我可没跑。") > 0, "无法创建参考文案");
    scriptFile.close();
    int saved = 0;
    bool visibleAfterCommit = false;
    QObject::connect(&studio, &Studio::referenceSaved, &studio, [&](QString id, QString, bool) {
        ++saved;
        Store reader(directory, Store::Access::ReadOnly);
        visibleAfterCommit = reader.get("styles", id)["version"].toInt() == initial["version"].toInt() + 1;
    });
    const auto database = QDir(directory).filePath("library.sqlite3");
    const QString inject = "CREATE TABLE parent(id INTEGER PRIMARY KEY);"
                           "CREATE TABLE child(id INTEGER REFERENCES parent(id) DEFERRABLE INITIALLY DEFERRED);"
                           "CREATE TRIGGER reject_reference AFTER UPDATE ON items WHEN NEW.space='styles' "
                           "BEGIN INSERT INTO child VALUES(1); END;";
    require(QProcess::execute("/usr/bin/sqlite3", {database, inject}) == 0, "无法模拟提交失败");
    auto state = [&] { return studio.referenceTasks().value("plain").toMap().value("status").toString(); };
    learn(QUrl::fromLocalFile(script));
    waitFor(studio, [&] { return state() == "failed"; });
    require(saved == 0 && find(studio.styles(), "id", "plain") == initial &&
            studio.error().contains("保存失败"), QString("参考风格提交失败校验未通过 · %1").arg(studio.error()));
    const auto sessions = logDir.entryList({"AntCut-*.log"}, QDir::Files);
    require(sessions.size() == 1, "参考风格任务缺少诊断日志");
    QFile log(logDir.filePath(sessions.first()));
    require(log.open(QIODevice::ReadOnly), "无法读取 SQLite 诊断日志");
    bool sqliteFailure = false, studyFailure = false;
    for (const auto &line : log.readAll().split('\n')) {
        const auto entry = QJsonDocument::fromJson(line).object();
        if(entry["event"]=="style.study"&&entry["data"].toObject()["result"]=="failed")studyFailure=true;
        if (entry["event"] == "store.sqlite_error" && entry["data"].toObject()["extendedCode"].toInt() == SQLITE_CONSTRAINT_FOREIGNKEY)
            sqliteFailure = true;
    }
    require(studyFailure,"缺少风格学习失败事件");
    require(sqliteFailure, "延迟外键校验使提交失败时缺少 SQLite 扩展错误码");
    require(QProcess::execute("/usr/bin/sqlite3", {database, "DROP TRIGGER reject_reference;"}) == 0,
            "无法恢复验收数据库");
    studio.clearError();
    learn(QUrl::fromLocalFile(script));
    waitFor(studio, [&] { return state() == "saved"; });
    const auto logText=log.readAll();
    require(logText.contains("\"style.cover\"") && logText.contains("\"no_sample_frame\""),
            "缺少纯文稿的封面降级记录");
    require(logText.contains("\"style.study\"") && logText.contains("\"style.narrative\"") &&
        logText.contains("\"narrativeFields\":4") && !logText.contains("玩家自称我"),"学习日志缺失或泄露文案");
    const auto learned=Store(directory, Store::Access::ReadOnly).get("styles","plain");
    const auto reference=FilmBoard::referenceWriting(learned,true);
    const auto traits=reference["narrative"].toObject();
    require(traits.size()==4 && traits["perspective"]==endpoint.narrative["perspective"] &&
        traits["naming"]==endpoint.narrative["naming"] && traits["flow"]==endpoint.narrative["flow"] &&
        traits["humor"]==endpoint.narrative["humor"],"文案学习结果未通过持久化传入剪辑");
    require(!FilmBoard::referenceWriting(learned,false).contains("narrative"),"逐字稿或关闭旁白时不应改写视角");
    const auto system=endpoint.studyRequests.last()["messages"].toArray().first().toObject()["content"].toString();
    require(system.contains("perspective") && system.contains("naming") && system.contains("reaction"),"没有要求模型分析视角、称呼与反应镜头");
    endpoint.narrative={};
    require(saved == 1 && visibleAfterCommit, "成功通知到达时，其他数据库连接还看不到新风格");
    const auto submit=[&](QString name=QString{}){
        return studio.learnNewStyleFiles(name,{QUrl::fromLocalFile(script)},{"writing"},"reference-fixture","style");
    };
    const auto waitForName=[&](const QString &id){
        require(!id.isEmpty(),"未提交风格学习");
        waitFor(studio,[&]{return studio.referenceTasks().value(id).toMap()["status"]=="saved";});
        const auto row=find(studio.styles(),"id",id);
        require(!row.contains("pendingStyleName")&&!row.contains("styleNameCandidates"),"候选名进入了风格记录");
        return row["name"].toString();
    };
    studio.saveStyle({{"name","轻快手作"}});
    endpoint.nameSuggestions={"轻快手作","轻 快 手作","长","这是一段很长的样片介绍","清爽手绘","暖调手作"};
    const auto a=submit(), b=submit();
    require(!a.isEmpty()&&!b.isEmpty()&&a!=b,"并行学习未创建独立记录");
    const auto first=waitForName(a), second=waitForName(b);
    require(log.readAll().contains("rules_only"),"缺少旧版模型降级日志");
    require(endpoint.nameContext.contains("轻快手作")&&endpoint.nameContext.contains("自然解说"),"没有把已有风格名交给模型");
    require(QSet<QString>{first,second}==QSet<QString>{"清爽手绘","暖调手作"},"重名或非法候选未被过滤");
    studio.learnStyleFiles(a,{QUrl::fromLocalFile(script)},{"writing"},"reference-fixture","style");
    require(waitForName(a)==first,"追加学习覆盖了原有名称");
    require(waitForName(submit("自己指定的风格名称"))=="自己指定的风格名称","手动命名被覆盖");
    endpoint.nameSuggestions={"轻快手作","错误！","123"};
    const auto fallback=waitForName(submit());
    require(fallback.size()>=2&&fallback.size()<=8&&fallback!="文案"&&fallback!="轻快手作","无有效名字时回退错误");
    studio.saveStyle({{"id",a},{"name",second}});
    require(studio.error().contains("同名")&&find(studio.styles(),"id",a)["name"]==first,"重复名称写入成功");
    studio.clearError();
    const auto namingLogs=log.readAll();
    require(namingLogs.contains("style.name_selected")&&namingLogs.contains("no_unique_candidate")&&
            !namingLogs.contains("清爽手绘"),"缺少命名诊断或日志包含名称");
}

void verifyLearnedVoices(const QString &directory, MediaEngine &media, bool neural) {
    QString newPreset;
    QString firstName;
    {
        Studio studio(directory, &media);
        studio.saveStyle({{"id", "first-voice"}, {"name", "参考风格甲"}});
        studio.saveStyle({{"id", "second-voice"}, {"name", "参考风格乙"}});
        const QString line = "The little birds are singing in the garden today.";
        auto learn = [&](const QString &id, const QString &fileName, const QString &speed, bool clone) {
            const auto audio = QDir(directory).filePath(fileName + ".aiff");
            require(QProcess::execute("/usr/bin/say", {"-r", speed, "-o", audio, line}) == 0, "无法生成参考人声");
            QFile transcript(QDir(directory).filePath(fileName + ".txt"));
            require(transcript.open(QIODevice::WriteOnly) && transcript.write(line.toUtf8()) > 0, "无法写入参考人声文稿");
            transcript.close();
            const auto before = studio.voiceOptions().size();
            if (clone)
                studio.importVoiceReference(id, QUrl::fromLocalFile(audio));
            else
                studio.learnStyle(id, QUrl::fromLocalFile(audio), {"voice"});
            waitFor(studio, [&] { return studio.referenceTasks().value(id).toMap().value("status") == "saved"; });
            const auto style = find(studio.styles(), "id", id);
            const auto preset = style["voicePreset"].toString();
            const auto option = find(studio.voiceOptions(), "id", preset);
            require(studio.voiceOptions().size() == before + 1 && preset.startsWith("learned:") &&
                        option["name"] == style["voice"], "新学到的音色没有在配音选项中显示独立名称");
            const auto name = option["name"].toString();
            require(!name.isEmpty() && name.size() <= 14 && !name.contains(fileName), "音色名称没有采用简短内容标签");
            return option;
        };
        const auto first = learn("first-voice", "很长的文件名不应用于音色", "148", true);
        const auto second = learn("second-voice", "另一个同样很长的文件名", "163", false);
        firstName = first["name"].toString();
        newPreset = first["id"].toString();
        require(firstName != second["name"].toString(), "相同文稿产生了同名音色");
        studio.saveStyle({{"id", "reuse-voice"}, {"name", "复用音色"}, {"voicePreset", newPreset}});
        studio.deleteStyle("first-voice");
        require(find(studio.styles(), "id", "reuse-voice")["voicePreset"] == newPreset &&
                    find(studio.voiceOptions(), "id", newPreset)["name"] == firstName, "移除来源风格后其他风格失去音色");
    }
    {
        Store legacy(directory);
        legacy.put("styles", "legacy-voice-one",
                   {{"id", "legacy-voice-one"}, {"voicePreset", "reference"},
                    {"features", QJsonObject{{"referenceAudio", QDir(directory).filePath("很长的文件名不应用于音色.aiff")},
                                             {"suggestedVoiceName", "音色名称：ＣＡＬＭ　声"}}}});
        legacy.put("styles", "legacy-voice-two",
                   {{"id", "legacy-voice-two"}, {"voicePreset", "reference"},
                    {"features", QJsonObject{{"referenceAudio", QDir(directory).filePath("另一个同样很长的文件名.aiff")},
                                             {"suggestedVoiceName", "calm声"}}}});
    }
    Studio reopened(directory, &media);
    require(find(reopened.voiceOptions(), "id", newPreset)["name"] == firstName, "重启后学到的配音音色丢失");
    require(!find(reopened.voiceOptions(), "name", "CALM 声").isEmpty() &&
                !find(reopened.voiceOptions(), "name", "calm声 2").isEmpty(), "已有参考音色未迁移或相近名称未去重");
    require(find(reopened.styles(), "id", "legacy-voice-one")["voicePreset"] == "reference", "旧风格的配音引用被改写");
    if (neural) {
        reopened.newProject("使用已学习音色朗读");
        reopened.addCaption("Let us step into the garden.", 0);
        reopened.readClip(reopened.selectedClipId(), newPreset);
        waitFor(reopened, [&] { return !find(reopened.project()["clips"].toList(), "track", "voice").isEmpty(); });
        const auto voice = find(reopened.project()["clips"].toList(), "track", "voice");
        require(voice["speechChoice"] == newPreset && voice["speechSource"].toString().contains("Qwen3-TTS"),
                "配音没有使用所选的学习音色");
    }
}

void verifyManualSpeech(const QString &directory, MediaEngine &media, bool neural) {
    QString pid, captionId, voiceId;
    QVariant originalAsset, revisedAsset;
    const QString line = "天气真好。";
    {
        Studio studio(directory, &media);
        studio.newProject("手动配音验收");
        pid = studio.project()["id"].toString();
        studio.addCaption(line, 320);
        captionId = studio.selectedClipId();
        auto clip = [&](const QString &id) { return find(studio.project()["clips"].toList(), "id", id); };
        const auto originalCaption = clip(captionId);
        require(originalCaption["startMs"] == 320 && originalCaption["durationMs"].toInt() > 0, "字幕插入位置错误");
        studio.addCaption("第二条较长的字幕，应该多留出一些阅读的时间。", 3400);
        require(clip(studio.selectedClipId())["durationMs"].toInt() > originalCaption["durationMs"].toInt(),
                "字幕时长没有随文字增长");
        studio.setSelectedClipId(captionId);
        studio.readClip(captionId, "system");
        waitFor(studio, [&] { return studio.speakingClipIds().isEmpty(); });
        auto voice = find(studio.project()["clips"].toList(), "track", "voice");
        require(!voice.isEmpty() && !voice["pairId"].toString().isEmpty() && voice["pairId"] == clip(captionId)["pairId"],
                "配音与已有字幕未正确关联");
        require(voice["durationMs"] == clip(captionId)["durationMs"] && voice["startMs"] == 320,
                QString("配音与字幕不同步 · 朗读 %1 / 字幕 %2 / 估算 %3 / 起点 %4").arg(voice["durationMs"].toInt())
                    .arg(clip(captionId)["durationMs"].toInt()).arg(clip(captionId)["autoReadingMs"].toInt()).arg(voice["startMs"].toInt()));
        voiceId = voice["id"].toString();
        originalAsset = voice["assetId"];
        studio.perform("volume", {{"clipId", voiceId}, {"volume", .55}});
        studio.perform("subtitle", {{"clipId", captionId}, {"durationMs", 2000}, {"color", "#ffe063"}});
        studio.saveStyle({{"id", "second-speaker"}, {"name", "美佳"}, {"voicePreset", "system"}, {"systemVoice", "Meijia"}});
        const QString nextChoice = neural ? "antbot:narrator-shuai" : "style:second-speaker";
        studio.readClip(voiceId, nextChoice);
        waitFor(studio, [&] { return studio.speakingClipIds().isEmpty(); });
        voice = clip(voiceId);
        revisedAsset = voice["assetId"];
        require(revisedAsset != originalAsset && voice["speechChoice"] == nextChoice &&
                qAbs(voice["volume"].toDouble() - .55) < .0001 &&
                studio.project()["clips"].toList().size() == 3 && clip(captionId)["durationMs"] == 2000 &&
                clip(captionId)["color"] == "#ffe063", "换声后片段、人工时长或音量丢失");
        auto audioHash = [&](const QVariant &assetId) {
            const auto path = find(studio.assets(), "id", assetId)["path"].toString();
            require(MediaEngine::probe(path)["durationMs"].toInt() > 0, "配音文件不能解码");
            QFile file(path);
            require(file.open(QIODevice::ReadOnly), "配音文件无法读取");
            return QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256);
        };
        require(audioHash(originalAsset) != audioHash(revisedAsset), "更换音色没有改变声音数据");
        auto usage = find(studio.usage(), "operation", "speech");
        require(usage["projectId"] == pid && usage["connectionId"] == "local" && !usage["model"].toString().isEmpty(),
                "朗读用量未关联真实本机服务、模型和项目");
        studio.undo();
        require(clip(voiceId)["assetId"] == originalAsset && clip(captionId)["durationMs"] == 2000, "更换音色未能撤销");
        studio.redo();
        require(clip(voiceId)["assetId"] == revisedAsset, "更换音色未能重做");

        studio.readClip(captionId, "system");
        studio.perform("subtitle", {{"clipId", captionId}, {"text", "文字已更改。"}});
        waitFor(studio, [&] { return studio.speakingClipIds().isEmpty(); });
        require(studio.error().contains("片段在生成期间已更改") && clip(voiceId)["assetId"] == revisedAsset,
                "生成期间修改字幕后写入了过期语音");
        studio.clearError();
        studio.readClip(voiceId, "system");
        waitFor(studio, [&] { return studio.speakingClipIds().isEmpty(); });
        require(clip(voiceId)["text"] == "文字已更改。", "从配音发起时没有朗读已修改的关联字幕");
        revisedAsset = clip(voiceId)["assetId"];
        studio.setSelectedClipId(voiceId);
        const QString prompt = "把选中的配音换成美佳，重新朗读，只保存草稿，不导出";
        bool stopping = false;
        const auto stop = QObject::connect(&studio, &Studio::jobsChanged, &studio, [&] {
            const auto job = find(studio.jobs(), "prompt", prompt);
            if (!stopping && job["phase"] == "正在朗读已有片段") {
                stopping = true;
                QTimer::singleShot(0, &studio, &Studio::stopTask);
            }
        });
        studio.send(prompt);
        waitFor(studio, [&] {
            const auto job = find(studio.jobs(), "prompt", prompt);
            require(job["status"] != "failed" && job["status"] != "completed",
                    "助手没有进入可停止的片段朗读步骤：" + job["error"].toString());
            return job["status"] == "paused";
        });
        QObject::disconnect(stop);
        require(clip(voiceId)["assetId"] == revisedAsset, "已停止的生成覆盖了原配音");
        studio.retryJob(find(studio.jobs(), "prompt", prompt)["id"].toString());
        waitFor(studio, [&] {
            const auto job = find(studio.jobs(), "prompt", prompt);
            require(job["status"] != "failed", job["error"].toString());
            return job["status"] == "completed";
        });
        const auto job = find(studio.jobs(), "prompt", prompt);
        require(clip(voiceId)["speechChoice"] == "style:second-speaker" && clip(voiceId)["assetId"] != revisedAsset &&
                studio.project()["clips"].toList().size() == 3 && clip(captionId)["durationMs"] == 2000,
                "助手没有原地更换配音");
        const auto aiChange = find(studio.history(), "roundId", job["id"]);
        require(aiChange["actor"] == "AI" && aiChange["label"] == "更换配音", "助手重配未记录到该轮");
        studio.undoRound();
        require(clip(voiceId)["assetId"] == revisedAsset && clip(captionId)["text"] == "文字已更改。" &&
                studio.project()["clips"].toList().size() == 3, "整轮撤销未恢复原配音和字幕");
        qInfo() << "本机 AI 按选中配音换声、保留片段数量和人工设置、撤销整轮通过";
        qInfo().noquote() << "手动配音" << nextChoice << "更换后时长" << voice["durationMs"].toInt()
                          << "ms，音频文件不同，撤销、重做、生成冲突及重试通过";
    }
    Studio reopened(directory, &media);
    reopened.openProject(pid);
    const auto saved = find(reopened.project()["clips"].toList(), "id", voiceId);
    require(saved["assetId"] == revisedAsset && !saved["pairId"].toString().isEmpty() &&
            !reopened.history().isEmpty(), "重新打开后配音或历史缺失");
}

// Opt-in integration coverage uses a real mixture and a locally installed, verified model.
void verifySeparation(const QStringList &args, MediaEngine &media) {
    require(args.size() == 4, "需要输入混音和已安装的分离模型目录");
    QTemporaryDir tmp;
    require(tmp.isValid() && QDir(tmp.path()).mkpath("models/stems"), "无法创建临时分离资料库");
    require(QFile::link(QFileInfo(args[3]).canonicalFilePath(), tmp.filePath("models/stems/sherpa-v2.0.3-uvr-voc-ft")),
            "无法使用现有分离模型缓存");
    Studio studio(tmp.path(), &media);
    require(studio.stemModelReady(), "验收使用已安装的模型");
    studio.newProject("分离验收");
    const QString pid = studio.project()["id"].toString();
    studio.importUrls({QUrl::fromLocalFile(QFileInfo(args[2]).canonicalFilePath())});
    auto clips = [&] { return studio.project()["clips"].toList(); };
    waitFor(studio, [&] { return clips().size() == 1; });
    const auto id = clips().first().toMap()["id"].toString();
    auto state = [&] { return studio.stemTasks().value(id).toMap().value("status").toString(); };
    studio.perform("trim", {{"clipId",id}, {"inMs",450}, {"durationMs",4200}});
    studio.perform("setSpeed", {{"clipId",id}, {"speed",1.5}});
    studio.perform("volume", {{"clipId",id}, {"volume",.66}});
    const auto original = clips();
    studio.separateVocals(id);
    studio.cancelStemSeparation(id);
    require(state() == "cancelled" && clips() == original, "取消分离后时间线已改变");
    int commits = 0;
    QObject::connect(&studio, &Studio::stemsSeparated, &studio, [&](QString project, QString clip) {
        if (project == pid && clip == id) ++commits;
    });
    studio.separateVocals(id);
    waitFor(studio, [&] { return state() == "saved"; });
    require(commits == 1 && clips().size() == 2, "重复或缺失音轨写入");
    for (const auto &item : clips()) {
        const auto clip = item.toMap();
        const auto asset = find(studio.assets(), "id", clip.value("assetId"));
        require(clip["startMs"] == original.first().toMap()["startMs"] && clip["inMs"] == 450 &&
                clip["durationMs"] == 2800 && clip["speed"] == 1.5 && clip["volume"] == .66 &&
                asset["durationMs"].toInt() >= 4650 && !asset["waveform"].toList().isEmpty(),
                "分离后的切点、原速时域、音量或波形异常");
    }
    const auto saved = clips();
    studio.undo();
    require(clips() == original && studio.assets().size() == 1, "撤销未还原分离前的数据");
    studio.redo();
    require(clips() == saved, "重做未恢复分离结果");
    studio.goHome();
    studio.openProject(pid);
    require(clips() == saved, "重新打开后分离音轨缺失");
    qInfo() << "两轨提交、采样时间域、源裁剪、速度、音量、波形、取消、撤销、重做和重开通过";
}

// This path is opt-in. A live request consumes the signed-in account's quota.
void liveEdit(const QStringList &args, MediaEngine &media) {
    require(args.size() == 5, "需要输入影片、空的验收目录和剪辑指令");
    const auto input = QFileInfo(args[2]).canonicalFilePath();
    require(QFileInfo(input).isFile(), "未找到原片");
    QDir base(QFileInfo(args[3]).absoluteFilePath());
    require(QDir().mkpath(base.path()) && base.isEmpty() && base.mkdir("exports"), "需要空的验收目录");
    Studio studio(base.filePath("library"), &media);
    studio.newProject("Codex 试剪");
    studio.importUrls({QUrl::fromLocalFile(input)});
    waitFor(studio, [&] { return !studio.project()["clips"].toList().isEmpty(); });
    const auto video = studio.project()["clips"].toList().first().toMap();
    const int split = video["durationMs"].toInt() / 2;
    studio.perform("split", {{"clipId", video["id"]}, {"atMs", split}});
    require(studio.project()["clips"].toList().size() == 2, "手剪未保存");
    studio.setOutputDirectory(base.filePath("exports"));
    studio.setActiveConnectionId("codex-official");
    studio.send(args[4]);
    waitFor(studio, [&] {
        const auto job = find(studio.jobs(), "prompt", args[4]);
        require(job["status"] != "failed", "剪辑失败 · " + job.value("error").toString());
        return job["status"] == "completed";
    });
    auto job = find(studio.jobs(), "prompt", args[4]);
    auto clips = studio.project()["clips"].toList();
    auto tokenUsage = find(studio.usage(), "provider", "codex");
    require(tokenUsage["output"].toInt() > 0, "未收到 Codex 实际用量");
    require(job["voiceSource"].toString().contains("Qwen3-TTS"), "未使用本机神经音色");
    require(!find(clips, "track", "voice").isEmpty() && !find(clips, "track", "subtitle").isEmpty(),
            "缺少旁白或字幕");
    require(QFileInfo(job["outputPath"].toString()).size() > 0, "没有导出影片");
    qInfo().noquote() << "项目" << studio.project()["id"].toString() << "音色" << job["voiceSource"].toString()
                      << "输入" << tokenUsage["input"].toInt() << "缓存" << tokenUsage["cached"].toInt()
                      << "输出" << tokenUsage["output"].toInt() << "影片" << job["outputPath"].toString();
}
} // namespace

int main(int argc, char **argv) {
    QGuiApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    try {
        MediaEngine media;
        if (app.arguments().value(1) == "--check-stems") {
            verifySeparation(app.arguments(), media);
        } else if (app.arguments().value(1) == "--live") {
            liveEdit(app.arguments(), media);
        } else if (app.arguments().value(1) == "--learned-voices") {
            QTemporaryDir tmp;
            require(tmp.isValid(), "无法创建临时资料库");
            verifyLearnedVoices(tmp.path(), media, app.arguments().contains("--local-neural"));
        } else {
            QTemporaryDir tmp;
            require(tmp.isValid(), "无法创建临时资料库");
            verifyFilmSourceChange(tmp.path());
            verifyLineTiming();
            verifySettings(tmp.path(), media);
            verifyReferenceCommit(tmp.filePath("reference"), media);
            verifyLearnedVoices(tmp.filePath("learned"), media, app.arguments().contains("--local-neural"));
            verifyManualSpeech(tmp.filePath("speech"), media, app.arguments().contains("--local-neural"));
        }
        return 0;
    } catch (const std::exception &error) {
        qCritical().noquote() << error.what();
        return 1;
    }
}
