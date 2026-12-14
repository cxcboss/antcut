// Independent owner-written natural inquiry corpus; no benchmark inputs.
// Tests the host speech act and evidence-vs-metadata classification separately.
#define main prior_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include "typedintent.h"
#include "scopeevidence.h"
#include "creativeauthority.h"
#include "core/analysisinput.h"
#include "core/sourceanalysis.h"
#include "media/speechevidence.h"
#include <iostream>
#include <QPainter>

namespace {
enum class Route { Content, State, Action };
struct Inquiry { const char *text; Route route; };
const QList<Inquiry> cases{
    {"开场的那个人在干嘛？",Route::Content},
    {"前几秒他说的那句是啥？",Route::Content},
    {"结尾提到了什么价钱？",Route::Content},
    {"第二段里头那声是什么动静？",Route::Content},
    {"片子开始那会儿是不是有人咳嗽？",Route::Content},
    {"从头到尾听一下，里面有几个人在讲话",Route::Content},
    {"屏幕上那行字写的啥？",Route::Content},
    {"原声有几个说话的？",Route::Content},
    {"片尾有没有冒出二维码？",Route::Content},
    {"镜头里那辆车是什么颜色？",Route::Content},
    {"听着像是哪种语言？",Route::Content},
    {"有没有人在说话？",Route::Content},
    {"帮我看看第2条原声是不是突然没声了",Route::Content},
    {"第一段说的那句话是哪几个字？",Route::Content},
    {"最后出现的英文是什么？",Route::Content},
    {"第二段有没有声音？",Route::Content},
    {"第四秒听得到什么东西？",Route::Content},
    {"第一段讲完了吗？",Route::Content},
    {"画面最开始那一闪是什么？",Route::Content},
    {"哪里有人在讲话？",Route::Content},
    {"开头听上去吵不吵？",Route::Content},
    {"仔细听听这段原声",Route::Content},
    {"字幕之外，视频里的人念的是什么？",Route::Content},
    {"里面那个词是「二十三」吗？",Route::Content},
    {"这段听起来是不是有两个人？",Route::Content},
    {"那一幕看上去是白天还是晚上？",Route::Content},
    {"第一个镜头里有几个行人？",Route::Content},
    {"画面上打了几行字？",Route::Content},
    {"开场是不是黑屏？",Route::Content},
    {"结尾有笑声吗？",Route::Content},
    {"第二个视频的画面里出现了什么颜色？",Route::Content},
    {"这些视频的原声里能听到什么？",Route::Content},
    {"现在一共有几段视频？",Route::State},
    {"时间线第1行字幕写的是什么？",Route::State},
    {"第二个视频的文件多大？",Route::State},
    {"当前片子的总时长是多少？",Route::State},
    {"第二段视频的分辨率多少？",Route::State},
    {"第二段原声音量当前是多少？",Route::State},
    {"第二段视频有音轨吗？",Route::State},
    {"这个素材叫什么名字？",Route::State},
    {"这个视频是什么编码？",Route::State},
    {"已有几行字幕？",Route::State},
    {"第二段原声目前是否关闭？",Route::State},
    {"时间线哪里有空位？",Route::State},
    {"如何调整视频原声？",Route::State},
    {"怎么生成第二段字幕？",Route::State},
    {"怎么检查视频的分辨率？",Route::State},
    {"如何识别视频里的字幕？",Route::State},
    {"你上一轮说的是什么？",Route::State},
    {"先告诉我当前时间线时长，稍后我自己裁剪",Route::State},
    {"把第二段静音，然后说说里面的人在说什么",Route::Action},
    {"先删掉开头半秒，再告诉我那个人在讲什么",Route::Action},
    {"请把开头那句原声去掉",Route::Action},
    {"帮我剪成一条展示人物在干嘛的短片",Route::Action},
    {"请把第二段的人声调低一点",Route::Action},
    {"把有笑声的地方剪掉",Route::Action},
    {"看着画面，帮我删掉第三个片段",Route::Action},
    {"找出声音后加字幕",Route::Action},
    {"帮我将屏幕文字替换成「打开包装」",Route::Action},
    {"把第一段改成快进，再说说片长",Route::Action},
    {"告诉我她说了啥，然后把第二段彻底静音",Route::Action},
    {"把第2个视频开头剪去一秒",Route::Action},
    {"请剪一条展示有谁在讲话的短视频",Route::Action},
    {"把声音关闭",Route::Action},
    {"你好",Route::Action},
    // Independent paraphrases and adversarial scope controls, authored
    // after the first local corpus (not hidden evaluation examples).
    {"开头他到底喊了个啥？",Route::Content},
    {"这会儿能听清是谁在讲话吗？",Route::Content},
    {"最后两秒有一阵响声，你听听",Route::Content},
    {"头一段念了哪几个数字？",Route::Content},
    {"没看清那行字，能告诉我写了啥？",Route::Content},
    {"视频里有狗叫吗？",Route::Content},
    {"第四秒是不是有敲门声？",Route::Content},
    {"能告诉我片子里面的人拿着啥？",Route::Content},
    {"这一帧左上角是什么？",Route::Content},
    {"当前时间线第2行字幕是什么内容？",Route::State},
    {"目前有几个音轨？",Route::State},
    {"这段的原声现在是不是静音了？",Route::State},
    {"我稍后自己听听原声，现在先问文件大小",Route::State},
    {"请只说开头画面里有什么，不要修改",Route::Content},
    {"给第二段原声加一点回声，你看这样好吗？",Route::Action},
    {"把听到的内容生成字幕",Route::Action},
    {"先识别里面说的话，然后直接生成字幕",Route::Action},
    {"帮我把这个人说错的话删掉，顺便告诉我现在片长",Route::Action}
};
QString label(Route x) {return x==Route::Content?"content":x==Route::State?"state":"action-or-other";}
Route actualRoute(const QString&text) {
    return !TypedIntent::readOnlyRequest(text)?Route::Action:
        TypedIntent::readNeedsContent(text)?Route::Content:Route::State;
}
int classify(bool strict) {
    int correct=0;
    for(const auto &entry:cases){
        const auto actual=actualRoute(QString::fromUtf8(entry.text));correct+=actual==entry.route;
        std::cerr<<"READ_ROUTE "<<label(entry.route).toStdString()<<" "<<label(actual).toStdString()<<" "<<entry.text<<"\n";
    }
    std::cerr<<"READ_ROUTE_SUMMARY "<<correct<<"/"<<cases.size()<<"\n";
    struct ScopeCase{QString prompt;bool timeline,library;};
    const QList<ScopeCase> scopes{
        {"前几秒他说的那句是啥？",true,false},
        {"前几秒他说的那句有没有「素材库」这几个字？",true,false},
        {"现在画面上的文字有没有写「所有素材」？",true,false},
        {"素材库里有哪些原片有人讲话？",true,true},
        {"所有素材的原声里有什么动静？",true,true},
        {"只看时间线，所有素材的原声里有什么动静？",true,false},
        {"用所有素材剪成短片",true,true},
        {"里面有几个人在讲话？",false,true},
        {"前几秒他说了什么，别读素材库",true,false},
        {"画面上写了什么，不看未用素材",true,false},
        {"这段原声有没有人讲话？不要分析全部素材",true,false},
        {"画面上有啥，别额外查看所有原片",true,false},
        {"声音听得清吗？无需扫描其他素材或素材库",true,false},
        {"所有素材里有谁说过「别读素材库」？",true,true}
    };
    int scopeCorrect=0;for(const auto &entry:scopes){
        const auto result=usesSourceLibrary(QJsonObject{{"prompt",entry.prompt},{"sourceStudy",true}},entry.timeline);
        scopeCorrect+=result==entry.library;
        std::cerr<<"READ_SCOPE "<<entry.library<<" "<<result<<" "<<entry.prompt.toStdString()<<"\n";
    }
    std::cerr<<"READ_SCOPE_SUMMARY "<<scopeCorrect<<"/"<<scopes.size()<<"\n";
    return strict&&(correct!=cases.size()||scopeCorrect!=scopes.size())?1:0;
}
bool terminal(const QJsonObject &j){
    return QStringList{"completed","failed","cancelled","paused","awaiting_input"}.contains(j["status"].toString());
}
void spinMedia(const std::function<bool()> &ready,int limit=120000){
    QElapsedTimer timer;timer.start();
    while(!ready()){
        require(timer.elapsed()<limit,"media inquiry fixture timeout");
        QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);
    }
}
bool noPrivate(const QJsonValue&v){
    if(v.isObject()){
        const auto o=v.toObject();for(auto it=o.constBegin();it!=o.constEnd();++it){
            if(QStringList{"path","filePath","proxyPath","sourcePath","sourceDescriptors","sourceProof","apiKey","history","conversation","memories","manualEdits"}.contains(it.key())||!noPrivate(it.value()))return false;
        }
    }else if(v.isArray()){for(auto x:v.toArray())if(!noPrivate(x))return false;}
    return true;
}
QString renderCard(const QTemporaryDir&dir,const QString &label,const QColor&background,const QString &wav={}){
    const auto image=dir.filePath(label+".png"),video=dir.filePath(label+".mp4");
    QImage card(480,270,QImage::Format_RGB32);card.fill(background);
    QPainter paint(&card);paint.setRenderHint(QPainter::TextAntialiasing);paint.setPen(Qt::white);
    QFont font("Sans Serif",48,QFont::Bold);paint.setFont(font);
    paint.drawText(card.rect(),Qt::AlignCenter,label);paint.end();
    require(card.save(image),"synthetic card unavailable");
    if(!qEnvironmentVariableIsEmpty("ANTCUT_QUERY_CAPTURE_DIR")){
        const auto out=qEnvironmentVariable("ANTCUT_QUERY_CAPTURE_DIR");QDir().mkpath(out);
        const auto copy=QDir(out).filePath(label+".png");QFile::remove(copy);
        require(QFile::copy(image,copy),"synthetic card capture failed");
    }
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    QStringList args{"-nostdin","-v","error","-loop","1","-framerate","25","-i",image};
    if(!wav.isEmpty())args<<QStringList{"-i",wav,"-map","0:v:0","-map","1:a:0","-c:a","aac"};
    else args<<"-an";
    args<<QStringList{"-c:v",encoder,"-pix_fmt","yuv420p","-t","7",video};
    require(QProcess::execute("ffmpeg",args)==0,"synthetic media generation failed");
    return video;
}
QString serialized(const QJsonObject &o){return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));}
void actualMedia(){
    const auto wav=qEnvironmentVariable("ANTCUT_QUERY_SYNTHETIC_WAV");
    require(QFileInfo(wav).isFile(),"supply a newly generated synthetic spoken WAV, not user audio");
    QTemporaryDir scratch;require(scratch.isValid(),"fixture directory unavailable");
    const auto first=renderCard(scratch,"BLUE BOX",QColor("#224477"),wav);
    const auto second=renderCard(scratch,"FINAL CARD",QColor("#663333"));
    const auto unused=renderCard(scratch,"UNUSED PRIVATE",QColor("#553377"));
    const auto root=scratch.filePath("studio");
    MediaEngine media;Studio studio(root,&media);Store db(root);Endpoint ep;
    require(studio.saveConnection({{"id","inquiry-loopback"},{"name","synthetic evidence fixture"},{"kind","api"},{"model","model-alpha"},
        {"vision",false},{"endpoint",ep.url()}}),studio.error());
    studio.newProject("actual inquiry source");studio.importUrls({QUrl::fromLocalFile(first),QUrl::fromLocalFile(second),QUrl::fromLocalFile(unused)});
    spinMedia([&]{return studio.timelineClips().size()==3;});
    auto original=db.get("documents",studio.projectId());
    const auto originalClips=original["clips"].toArray(),assets=original["assets"].toArray();
    const auto sourceOne=originalClips.at(0).toObject()["assetId"].toString();
    const auto sourceTwo=originalClips.at(1).toObject()["assetId"].toString();
    const auto hidden=originalClips.at(2).toObject()["assetId"].toString();
    require(!hidden.isEmpty()&&sourceOne!=hidden&&sourceTwo!=hidden,"fixture source identities bad");
    auto prepared=original;prepared["id"]=newId();prepared["name"]="active draft with unplaced source";prepared["revision"]=0;
    prepared["width"]=480;prepared["height"]=270;prepared["fps"]=25;prepared["fpsAutomatic"]=false;prepared["formatManual"]=true;
    prepared["clips"]=QJsonArray{originalClips.at(0),originalClips.at(1),
        QJsonObject{{"id",newId()},{"track","subtitle"},{"startMs",1000},{"durationMs",1400},{"text","编辑字幕保留文字"}}};
    db.saveDocument(prepared);const auto pid=prepared["id"].toString();studio.openProject(pid);
    studio.setActiveConnectionId("inquiry-loopback");
    auto current=[&]{return db.get("documents",pid);};
    auto send=[&](const QString&prompt){
        QSet<QString> ids;for(auto v:db.list("jobs"))ids.insert(v.toObject()["id"].toString());
        require(studio.send(prompt),studio.error());
        QString id;spinMedia([&]{
            for(auto v:db.list("jobs")){const auto j=v.toObject();if(j["projectId"]==pid&&j["prompt"]==prompt&&!ids.contains(j["id"].toString()))id=j["id"].toString();}
            return !id.isEmpty();
        });
        spinMedia([&]{return ep.pending||terminal(db.get("jobs",id));});
        require(ep.pending,QStringLiteral("actual inquiry did not reach loopback: ")+prompt+QStringLiteral(" / ")+db.get("jobs",id)["error"].toString());
        return id;
    };
    auto finish=[&](const QString&id,const QJsonObject&response,const QString&status,const QJsonObject&before,bool guardedVisual=false){
        ep.answer(5,0,serialized(response));spinMedia([&]{return terminal(db.get("jobs",id));});
        const auto done=db.get("jobs",id);
        require(done["status"]==status,QStringLiteral("expected ")+status+QStringLiteral(" got ")+done["status"].toString()+QStringLiteral(" / ")+done["error"].toString());
        require(ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(before),"inquiry changed real draft");
        require(done["typedPendingProposalId"].toString().isEmpty()&&done["outputPath"].toString().isEmpty(),"inquiry unexpectedly created an edit/export");
        if(status=="completed"||status=="awaiting_input"){
            int answerCount=0;
            for(auto v:db.list("chat/"+pid)){const auto msg=v.toObject();if(msg["role"]=="assistant"&&msg["jobId"]==id)++answerCount;}
            require(answerCount==1,"inquiry did not produce exactly one terminal answer");
            const auto expectedReply=response["reply"].toString()+
                (response.contains("intentSpec")?QStringLiteral("\n草稿未修改。"):QString{});
            if(!guardedVisual)
                require(done["reply"].toString()==expectedReply,QStringLiteral("answer changed or fabricated: expected ")+expectedReply+
                    QStringLiteral(" actual ")+done["reply"].toString());
            else require(done["reply"].toString().contains("请确认具体素材"),"ambiguous visual evidence lacked clarification");
        }
        return done;
    };
    auto contentEvidence=[&](const QString&id){
        require(ep.lastPlan["sourceStudy"].toBool()&&ep.lastPlan["creativeStudyOnly"].toBool()&&noPrivate(ep.lastPlan),
            "content route missing or private provider context leaked");
        require(!ep.lastPlan.contains("typedIntentContract"),"content accidentally used metadata-only route");
        const auto analysis=ep.lastPlan["analysis"].toArray();require(analysis.size()==2,"inquiry scanned wrong number of sources");
        QSet<QString> observed;QJsonObject facts;
        for(auto row:analysis){
            const auto r=row.toObject();const auto aid=r["assetId"].toString();
            observed.insert(aid);require(aid!=hidden,"unplaced source leaked to provider analysis");
            const auto evidence=r["analysis"].toObject();
            require(!evidence["segments"].toArray().isEmpty(),"real frame observations absent");
            facts[aid]=evidence;
        }
        const auto stored=db.get("jobs",id);
        require(stored["sourceStudy"].toBool()&&stored["analysis"].toArray().size()==2&&
            observed==QSet<QString>{sourceOne,sourceTwo},"actual retained source scope mismatch");
        for(auto value:stored["analysis"].toArray()){
            const auto row=value.toObject();const auto evidence=db.get(SourceAnalysis::dataSpace,row["ref"].toString());
            require(!evidence["segments"].toArray().isEmpty(),"source observations were not persisted");
        }
        if(!qEnvironmentVariableIsEmpty("ANTCUT_QUERY_CAPTURE_DIR")){
            const auto dir=qEnvironmentVariable("ANTCUT_QUERY_CAPTURE_DIR");QDir().mkpath(dir);
            QFile file(QDir(dir).filePath(id+".json"));require(file.open(QIODevice::WriteOnly),"synthetic capture unavailable");
            file.write(QJsonDocument(ep.lastPlan).toJson(QJsonDocument::Indented));
        }
        return facts;
    };
    const auto pre=current();
    auto id=send("前几秒他说的那句是啥？");
    const auto speechFacts=contentEvidence(id);
    const auto audio=speechFacts[sourceOne].toObject()["audio"].toObject();
    require(audio["status"]=="transcribed"&&!audio["speech"].toArray().isEmpty()&&SpeechEvidence::current(audio),"genuine local ASR was unavailable");
    QStringList transcript;bool uncertain=false;
    for(auto row:audio["speech"].toArray()){
        const auto cue=row.toObject();require(cue["startMs"].toInteger()>=0&&cue["endMs"].toInteger()>cue["startMs"].toInteger(),"bad source speech time");
        transcript.append(cue["text"].toString());uncertain|=cue["uncertain"].toBool();
    }
    const auto words=transcript.join(" ");
    require(!words.trimmed().isEmpty(),"empty ASR output");
    require(!audio.contains("reviewCandidates"),"unverified alternative ASR leaked");
    // Reply cites only real delivered transcription, labels it as such, and
    // does not assert any uncertain numerical value as an established fact.
    const auto reply=uncertain?QStringLiteral("本机转录仍有不确定字词，请核对原声。"):QStringLiteral("本机转录：")+words;
    finish(id,{{"reply",reply},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"}},"completed",pre);
    std::cerr<<"ACTUAL_MEDIA_HEARING "<<audio["speech"].toArray().size()<<" cues uncertain="<<uncertain<<" "<<words.toStdString()<<"\n";

    id=send("开场那一幕看上去是什么颜色？");
    const auto colorFacts=contentEvidence(id);
    bool measuredBlue=false;
    for(auto segment:colorFacts[sourceOne].toObject()["segments"].toArray())
        measuredBlue|=segment.toObject()["description"].toString().contains("蓝色");
    require(measuredBlue,"actual frame evidence did not support known blue card");
    finish(id,{{"reply","实际抽帧显示蓝色为主。"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"}},"completed",pre);
    std::cerr<<"ACTUAL_MEDIA_COLOR real observation\n";

    id=send("屏幕上那行字写的啥？");
    const auto pictureFacts=contentEvidence(id);
    QStringList ocr;
    for(auto segment:pictureFacts[sourceOne].toObject()["segments"].toArray()){
        const auto frame=segment.toObject();
        for(auto word:frame["ocr"].toArray())ocr.append(word.toString());
    }
    const auto visible=ocr.join(" ").toUpper();
    std::cerr<<"ACTUAL_MEDIA_OCR_RAW "<<visible.toStdString()<<" descriptions=";
    for(auto segment:pictureFacts[sourceOne].toObject()["segments"].toArray())std::cerr<<segment.toObject()["description"].toString().toStdString()<<" | ";
    std::cerr<<"\n";
    const bool actualOCR=visible.contains("BLUE")&&visible.contains("BOX");
    if(actualOCR){
        const auto done=finish(id,{{"reply","抽帧文字识别为 BLUE BOX。"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"}},"awaiting_input",pre,true);
        require(done["reply"].toString().contains("BLUE BOX")&&done["reply"].toString().contains("抽帧识别"),"real multi-source frame text lost");
        std::cerr<<"ACTUAL_MEDIA_SIGHT "<<visible.toStdString()<<"\n";
    }else{
        // Keep strict OCR failure as the default release check. Separately
        // exercise honest unavailable-evidence handling in a headless host.
        require(QCoreApplication::arguments().contains("--allow-ocr-unavailable"),"real OCR did not read known synthetic card");
        require(visible.isEmpty(),"OCR returned unexpected text, do not accept false facts");
        const auto done=finish(id,{{"reply","实际画面可见，但本机未可靠识别文字。请提供清晰截图？"},{"commands",QJsonArray{}},{"readOnlyDisposition","clarify"}},"awaiting_input",pre,true);
        require(done["reply"].toString().contains("未能可靠识别")&&!done["reply"].toString().contains("BLUE BOX"),"no visual evidence falsely confirmed text");
        std::cerr<<"ACTUAL_MEDIA_OCR_UNAVAILABLE honest no-fact clarification (not OCR pass)\n";
    }

    id=send("那一幕看上去是白天还是晚上？");contentEvidence(id);
    finish(id,{{"reply","画面只有字卡，无法判断时段。您指哪一幕？"},{"commands",QJsonArray{}},{"readOnlyDisposition","clarify"}},"awaiting_input",pre);
    std::cerr<<"ACTUAL_MEDIA_HONEST_CLARIFICATION one terminal, no edit\n";

    id=send("第二段里头那声是什么动静？");contentEvidence(id);
    finish(id,{{"reply","合成越权操作"},{"commands",QJsonArray{QJsonObject{{"type","volume"},{"clipId","C1"},{"volume",0}}}},
        {"readOnlyDisposition","answer"}},"failed",pre);
    std::cerr<<"ACTUAL_MEDIA_REJECT_UNREQUESTED_WRITE no edit\n";

    const auto typedQuery=[&](const QString&prompt,const QString&answer,const QString&expected){
        const auto jid=send(prompt);
        require(ep.lastPlan["typedIntentContract"].isObject()&&!ep.lastPlan.contains("analysis")&&noPrivate(ep.lastPlan),
            "metadata/typed route needlessly decoded content or disclosed private context");
        const auto binding=ep.lastPlan.value("typedIntentContract").toObject().value("binding");
        const QJsonObject response{{"reply",answer},{"commands",QJsonArray{}},{"intentEvidence",QJsonArray{}},
             {"intentSpec",QJsonObject{{"schema_version",1},{"binding",binding},{"kind","query"},{"objective",prompt},
                  {"target_ids",QJsonArray{}},{"commands",QJsonArray{}},{"postconditions",QJsonArray{}},
                  {"export_ticket_id",QJsonValue::Null},{"clarification",QJsonValue::Null}}}};
        finish(jid,response,expected,pre);
    };
    typedQuery("时间线第1行字幕写的是什么？","编辑字幕保留文字","completed");
    std::cerr<<"ACTUAL_MEDIA_EXISTING_CAPTION_METADATA no frame analysis\n";
    typedQuery("把第二段静音，然后说说里面的人在说什么","仅给回答","failed");
    std::cerr<<"ACTUAL_MEDIA_ACTION_QUESTION not false completed\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{
        if(app.arguments().contains("--actual")){
            require(classify(true)==0,"classification controls failed");
            actualMedia();return 0;
        }
        return classify(app.arguments().contains("--strict"));
    }catch(const std::exception&e){std::cerr<<"media inquiry: "<<e.what()<<"\n";return 1;}
}
