// Independent synthetic controls for read-only natural timeline edges.
// Neither baseline inquiry test is changed. Actual runs require a distinct
// externally hash-pinned spoken fixture and the packaged ASR runtime.
#define main baseline_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include "sourcescopecertificate.h"
#include "media/speechevidence.h"
#include <QCryptographicHash>
#include <iostream>

namespace {
QJsonArray range(qint64 a,qint64 b){return {QJsonObject{{"startMs",a},{"endMs",b}}};}
QJsonObject docFixture(){
    return {{"id","bounded-reader"},{"revision",1},
        {"assets",QJsonArray{
            QJsonObject{{"id","intro"},{"name","intro-fixture.mp4"},{"kind","video"},{"imported",true},{"hasAudio",true},{"durationMs",10000}},
            QJsonObject{{"id","end"},{"name","end-fixture.mp4"},{"kind","video"},{"imported",true},{"hasAudio",true},{"durationMs",8000}},
            QJsonObject{{"id","unplaced"},{"name","unplaced-fixture.mp4"},{"kind","video"},{"imported",true},{"hasAudio",true},{"durationMs",8000}}}},
        {"clips",QJsonArray{
            QJsonObject{{"id","ending"},{"assetId","end"},{"track","video"},{"startMs",6200},{"durationMs",4000},{"inMs",2000},{"speed",0.5},{"sourceDurationMs",2000}},
            QJsonObject{{"id","opening"},{"assetId","intro"},{"track","video"},{"startMs",100},{"durationMs",5000},{"inMs",1200},{"speed",1.5},{"sourceDurationMs",7500}},
            QJsonObject{{"id","inactive"},{"assetId","unplaced"},{"track","video"},{"startMs",0},{"durationMs",800},{"inMs",0},{"disabled",true}}}}};
}
QJsonObject certificate(const QString&p,const QJsonObject&d){
    const auto turn=TurnExecutionContract::freeze(p,d,"bounded-turn");
    require(turn["kind"]=="source_read","natural query lost independent owner source-read act: "+p);
    return SourceScope::freezeRead(turn,p,d,{},0);
}
void denied(const QString&p,const QJsonObject&d){
    const auto turn=TurnExecutionContract::freeze(p,d,"bounded-denial");
    if(turn["kind"]=="clarify"||turn["kind"]=="read"){
        require(TurnExecutionContract::noMedia(turn),"ambiguous dialogue acquired source observation");return;
    }
    const auto c=certificate(p,d);
    require(c["ranges"].toObject().isEmpty()&&!c["reason"].toString().isEmpty(),"ambiguous edge expanded scope: "+p);
}
void exact(const QString&p,const QJsonObject&d,const QString&aid,const QString&row,qint64 a,qint64 b,qint64 t0,qint64 t1,bool speech){
    const auto c=certificate(p,d),s=c["readScope"].toObject();
    require(c["ranges"]==QJsonObject{{aid,range(a,b)}}&&c["reason"].toString().isEmpty(),
        "wrong bounded source range: "+QString::fromUtf8(QJsonDocument(c).toJson(QJsonDocument::Compact)));
    require(s["timelineRows"]==QJsonArray{row}&&s["assetModes"].toObject().size()==1,"unrelated row authorised");
    const auto mode=ReadEvidence::assetMode(s,aid);
    require(mode["speech"].toBool()==speech&&mode["visual"].toBool()!=speech,"wrong modality");
    const auto e=s["boundedEdges"].toArray();
    require(e.size()==1&&e.first().toObject()["timelineStartMs"]==t0&&e.first().toObject()["timelineEndMs"]==t1&&
        e.first().toObject()["sourceStartMs"]==a&&e.first().toObject()["sourceEndMs"]==b,"bounded interval not independently reported");
}
void units(){
    const auto d=docFixture();
    const QString opening="开头几秒的原话是什么？",closing="片尾的画面是什么颜色？";
    exact(opening,d,"intro","opening",1200,4200,100,2100,true);
    exact(closing,d,"end","ending",2500,4000,7200,10200,false);
    auto overlap=d;auto rows=overlap["clips"].toArray();
    rows.append(QJsonObject{{"id","overlap"},{"assetId","unplaced"},{"track","video"},{"startMs",1800},{"durationMs",1000},{"inMs",0}});
    overlap["clips"]=rows;denied(opening,overlap);
    auto closingOverlap=d;rows=closingOverlap["clips"].toArray();
    rows.append(QJsonObject{{"id","overlap-end"},{"assetId","unplaced"},{"track","video"},{"startMs",8000},{"durationMs",1000},{"inMs",0}});
    closingOverlap["clips"]=rows;denied(closing,closingOverlap);
    auto duplicateRow=d;rows=duplicateRow["clips"].toArray();
    auto repeated=rows.at(1).toObject();repeated["startMs"]=5100;repeated["durationMs"]=1000;repeated["sourceDurationMs"]=1500;rows.append(repeated);
    duplicateRow["clips"]=rows;denied(opening,duplicateRow);
    // Independent voice/unknown audio can carry the words even when
    // a camera original has audio. An unqualified query cannot choose.
    auto voiceOverlap=d;rows=voiceOverlap["clips"].toArray();
    rows.append(QJsonObject{{"id","other-voice"},{"assetId","unknown-audio"},{"track","voice"},{"startMs",300},{"durationMs",1000},{"inMs",0}});
    voiceOverlap["clips"]=rows;denied(opening,voiceOverlap);
    auto audioBefore=d;rows=audioBefore["clips"].toArray();
    rows.append(QJsonObject{{"id","other-audio"},{"assetId","unknown-audio"},{"track","audio"},{"startMs",0},{"durationMs",50},{"inMs",0}});
    audioBefore["clips"]=rows;denied(opening,audioBefore);
    auto separateVoice=d;rows=separateVoice["clips"].toArray();
    rows.append(QJsonObject{{"id","middle-voice"},{"assetId","unknown-audio"},{"track","voice"},{"startMs",4500},{"durationMs",1000},{"inMs",0}});
    separateVoice["clips"]=rows;exact(opening,separateVoice,"intro","opening",1200,4200,100,2100,true);
    auto laterAudio=d;rows=laterAudio["clips"].toArray();
    rows.append(QJsonObject{{"id","later-audio"},{"assetId","unknown-audio"},{"track","audio"},{"startMs",10500},{"durationMs",500},{"inMs",0}});
    laterAudio["clips"]=rows;denied("结尾几秒的原话是什么？",laterAudio);
    auto initialGap=d;rows=initialGap["clips"].toArray();auto late=rows.at(1).toObject();
    late["startMs"]=3500;rows.replace(1,late);initialGap["clips"]=rows;denied(opening,initialGap);
    auto partialGap=d;rows=partialGap["clips"].toArray();late=rows.at(1).toObject();
    late["startMs"]=2500;rows.replace(1,late);partialGap["clips"]=rows;
    exact(opening,partialGap,"intro","opening",1200,1950,2500,3000,true);
    auto silent=d;auto assets=silent["assets"].toArray();auto a=assets.at(0).toObject();a["hasAudio"]=false;assets.replace(0,a);silent["assets"]=assets;
    denied(opening,silent); // never jump to a later audible row
    auto shortFirst=d;rows=shortFirst["clips"].toArray();auto row=rows.at(1).toObject();
    row["durationMs"]=800;row["sourceDurationMs"]=1200;rows.replace(1,row);shortFirst["clips"]=rows;
    exact(opening,shortFirst,"intro","opening",1200,2400,100,900,true);
    auto tied=d;rows=tied["clips"].toArray();
    rows.append(QJsonObject{{"id","tie"},{"assetId","unplaced"},{"track","video"},{"startMs",100},{"durationMs",3000},{"inMs",0}});
    tied["clips"]=rows;denied(opening,tied);
    denied("开头大约某秒的原话是什么？",d);
    denied("开头和结尾的画面是什么颜色？",d);
    denied("画面中的物体是什么？",d);
    const auto scope=certificate(opening,d)["readScope"].toObject();
    const auto catalog=ReadEvidence::catalog(scope,{},d,"bounded-turn");
    const auto answer=ReadEvidence::answer(catalog,{{"readEvidenceSelections",QJsonArray{}}});
    require(answer["needsInput"].toBool()&&answer["reply"].toString().contains("100–2100 ms")&&
        answer["reply"].toString().contains("1200–4200 ms"),"missing evidence concealed bounded interval");
    // Current editor sound switches/gain are metadata. Explicit real
    // listening and utterance predicates retain observation necessity.
    for(const auto&p:QStringList{"第一个镜头的声音现在是什么状态？",
        "第二个视频原音是不是关闭了？","原声当前设置的增益是多少？"}){
        const auto turn=TurnExecutionContract::freeze(p,d,"audio-control-metadata");
        require(turn["kind"]=="read"&&TurnExecutionContract::noMedia(turn)&&ObservationNeed::knownNonSource(p),
            "editor audio control incorrectly required source decode: "+p);
    }
    for(const auto&p:QStringList{"第一个视频的原声音量听起来怎么样？",
        "第二个视频原声里提到了哪天关闭设备？","第二个视频原音听上去是什么状态？"}){
        const auto t=ObservationNeed::inspect(p);
        require(t.complete&&t.hasSource()&&!t.currentEdit&&!t.purposes.isEmpty()&&t.purposes.first().speech,
            "real audible content hidden by metadata noun: "+p);
    }
    auto compareDoc=d;rows=compareDoc["clips"].toArray();rows.removeLast();compareDoc["clips"]=rows;
    const QString comparison="第二个视频的招牌写了什么，原声有没有念出那些文字？";
    const auto cmpTurn=ObservationNeed::inspect(comparison);
    require(cmpTurn.complete&&cmpTurn.purposes.size()==2&&cmpTurn.purposes.at(0).visualText&&
        cmpTurn.purposes.at(1).speech&&cmpTurn.purposes.at(1).comparison,"adjacent visual-to-spoken same-word relationship lost");
    const auto cmpScope=certificate(comparison,compareDoc)["readScope"].toObject();
    require(cmpScope["ranges"]==QJsonObject{{"end",range(2000,4000)}}&&cmpScope["reason"].toString().isEmpty()&&
        cmpScope["modes"].toObject()["compare"].toBool()&&!cmpScope["modes"].toObject()["crossSources"].toBool(),
        "same-word relation increased source scope");
    const auto cmpMode=ReadEvidence::assetMode(cmpScope,"end");
    require(cmpMode["speech"].toBool()&&cmpMode["visualText"].toBool(),"separate requested modalities missing");
    for(const auto&p:QStringList{"第二个视频的招牌写了什么？原声有没有念出那些文字？",
        "第二个视频的招牌写了什么，第一段原声有没有念出那些文字？",
        "第二个视频的画面是什么颜色，原声有没有念出那些文字？"}){
        const auto t=ObservationNeed::inspect(p);
        require(std::none_of(t.purposes.cbegin(),t.purposes.cend(),[](const auto&x){return x.comparison;}),
            "unanchored or non-literal relationship guessed: "+p);
    }
    // Identical low-confidence strings are still just two observations,
    // not confirmation the sign displayed the actual spoken words.
    QJsonObject spoken{{"id","O1"},{"assetId","end"},{"source","A2"},{"modality","speech_transcript"},
        {"startMs",2200},{"endMs",2500},{"literal","小青灯"},{"uncertain",false}};
    QJsonObject visual{{"id","O2"},{"assetId","end"},{"source","A2"},{"modality","visual_low"},
        {"startMs",2200},{"endMs",3000},{"literal","小青灯"},{"uncertain",true}};
    auto select=[](QJsonObject r){for(const auto*k:{"assetId","source","uncertain"})r.remove(k);return r;};
    const auto qualified=ReadEvidence::answer({{"version",1},{"modes",cmpScope["modes"]},{"requirements",cmpScope["requirements"]},
        {"rows",QJsonArray{spoken,visual}}},{{"readEvidenceSelections",QJsonArray{select(spoken),select(visual)}}});
    require(qualified["needsInput"].toBool()&&qualified["reply"].toString().contains("不能确认画面文字与原声一致")&&
        !qualified["reply"].toString().contains("两条识别结果文字相同"),"low-confidence candidate reported as verified equality");
    std::cerr<<"BOUNDED_TIMELINE_READ_UNIT_OK opening/closing/remap/disabled/overlap/silent/ambiguous/control/compare\n";
}
bool terminal(const QJsonObject&j){
    return QStringList{"completed","awaiting_input","failed","cancelled","paused"}.contains(j["status"].toString());
}
void spin(const std::function<bool()>&ready){
    QElapsedTimer t;t.start();
    while(!ready()){
        require(t.elapsed()<120000,"actual bounded read timeout");
        QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);
    }
}
QString syntheticVideo(const QTemporaryDir&dir,const QString&name,const QString&color,const QString&wav={}){
    const auto path=dir.filePath(name+".mp4");
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    QStringList args{"-nostdin","-v","error","-f","lavfi","-i",QString("color=%1:s=320x180:r=25:d=6").arg(color)};
    if(!wav.isEmpty())args<<QStringList{"-i",wav,"-map","0:v:0","-map","1:a:0","-c:a","aac"};
    else args<<"-an";
    args<<QStringList{"-c:v",encoder,"-pix_fmt","yuv420p","-t","6",path};
    require(QProcess::execute("ffmpeg",args)==0,"actual fixture encoding failed");return path;
}
QJsonObject selection(const QJsonObject&r){
    QJsonObject s;for(const auto*k:{"id","modality","startMs","endMs","literal"})s[k]=r[k];return s;
}
void actual(){
    const auto wav=qEnvironmentVariable("ANTCUT_READ_QUALITY_SYNTHETIC_WAV");
    const auto pinned=qEnvironmentVariable("ANTCUT_READ_QUALITY_WAV_SHA256").toLower();
    QFile fixture(wav);
    require(pinned.size()==64&&fixture.open(QIODevice::ReadOnly),"new synthetic spoken fixture+SHA required");
    QCryptographicHash hash(QCryptographicHash::Sha256);
    require(hash.addData(&fixture)&&QString::fromLatin1(hash.result().toHex())==pinned,"spoken fixture hash not pinned");
    fixture.close();
    const auto runFixture=QTemporaryDir();require(runFixture.isValid(),"scratch unavailable");
    const auto p0=syntheticVideo(runFixture,"opening-vivid","yellow",wav);
    const auto p1=syntheticVideo(runFixture,"closing-vivid","green");
    const auto p2=syntheticVideo(runFixture,"unplaced-vivid","magenta");
    const auto root=runFixture.filePath("studio");MediaEngine media;Studio studio(root,&media);Store db(root);Endpoint ep;
    require(studio.saveConnection({{"id","bounded-loopback"},{"name","isolated source reader"},{"kind","api"},{"model","model-alpha"},
        {"vision",false},{"endpoint",ep.url()}}),studio.error());
    studio.newProject("实际片段只读证据");
    studio.importUrls({QUrl::fromLocalFile(p0),QUrl::fromLocalFile(p1),QUrl::fromLocalFile(p2)});
    spin([&]{return studio.timelineClips().size()==3;});
    auto draft=db.get("documents",studio.projectId());auto clips=draft["clips"].toArray();
    const auto intro=clips.at(0).toObject()["assetId"].toString(),ending=clips.at(1).toObject()["assetId"].toString(),
        hidden=clips.at(2).toObject()["assetId"].toString();
    require(!intro.isEmpty()&&!ending.isEmpty()&&!hidden.isEmpty()&&intro!=ending&&ending!=hidden&&hidden!=intro,"fixture source identities");
    // Hidden imported asset remains in the project but is removed from the
    // new test timeline. Any accidental full-bin scan is observable.
    auto placed=clips.at(1).toObject();const auto closingStart=placed["startMs"].toInteger(-1);
    require(closingStart==6000&&clips.at(0).toObject()["durationMs"].toInteger()==6000,"fixture timeline unexpectedly trimmed");
    draft["id"]=newId();draft["revision"]=0;draft["clips"]=QJsonArray{clips.at(0),placed};
    db.saveDocument(draft);const auto pid=draft["id"].toString();studio.openProject(pid);
    studio.setActiveConnectionId("bounded-loopback");
    const auto before=db.get("documents",pid);
    auto send=[&](const QString&p,const QString&aid,const QJsonArray&r)->QJsonObject{
        QSet<QString> prior;for(auto v:db.list("jobs"))prior.insert(v.toObject()["id"].toString());
        require(studio.send(p),studio.error());QString id;
        spin([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if(j["scope"]==pid&&j["prompt"]==p&&!prior.contains(j["id"].toString()))id=j["id"].toString();}
            return !id.isEmpty();});
        spin([&]{return ep.pending||terminal(db.get("jobs",id));});
        auto j=db.get("jobs",id);
        require(ep.pending,"actual read did not reach loopback: "+j["reply"].toString()+" / "+j["error"].toString());
        require(j["sourceScopeCertificate"].toObject()["ranges"]==QJsonObject{{aid,r}}&&
            j["analysis"].toArray().size()==1&&j["analysis"].toArray().first().toObject()["assetId"]==aid,"actual read broadened beyond owner source");
        require(ep.lastPlan["creativeStudyOnly"].toBool()&&ep.lastPlan["sourceStudy"].toBool()&&ep.lastPlan["readEvidence"].isObject()&&
            !ep.lastPlan.contains("analysis")&&ep.imageCount==0,"unscoped provider context");
        const auto observations=ep.lastPlan["readEvidence"].toObject()["observations"].toArray();
        for(auto v:observations){
            const auto o=v.toObject(),window=r.first().toObject();
            require(!o.contains("assetId")&&o["startMs"].toInteger(-1)>=window["startMs"].toInteger()&&
                o["endMs"].toInteger(-1)<=window["endMs"].toInteger(),"provider observed unrelated/unbounded source");
        }
        return j;
    };
    auto answer=[&](const QJsonObject&j,const QJsonArray&rows,const QString&status,const QString&wanted,const QString&interval={}){
        ep.answer(5,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"reply","仅选择实际观察"},{"commands",QJsonArray{}},
            {"readOnlyDisposition",rows.isEmpty()?"clarify":"answer"},{"readEvidenceSelections",rows}}).toJson(QJsonDocument::Compact)));
        const auto id=j["id"].toString();spin([&]{return terminal(db.get("jobs",id));});const auto done=db.get("jobs",id);
        require(done["status"]==status,"unexpected terminal: "+done["status"].toString()+" "+done["reply"].toString()+" "+done["error"].toString());
        require(done["readEvidenceHostAnswer"].toBool()&&!done["reply"].toString().isEmpty()&&done["reply"].toString().contains(wanted)&&
            (interval.isEmpty()||done["reply"].toString().contains(interval))&&!done["reply"].toString().contains("仅选择实际观察"),
            "host did not report actual evidence or limitation");
        require(db.get("documents",pid)==before&&!db.hasRoundEdits(pid,id)&&done["commands"].toArray().isEmpty()&&
            done["outputPath"].toString().isEmpty()&&!done["wantsExport"].toBool(),"read changed or exported the draft");
        int messages=0;for(auto v:db.list("chat/"+pid))if(v.toObject()["role"]=="assistant"&&v.toObject()["jobId"]==id)++messages;
        require(messages==1,"read did not produce one terminal answer");
    };
    auto j=send("开头几秒的原话是什么？",intro,range(0,3000));
    auto ref=j["analysis"].toArray().first().toObject();
    auto record=db.get(SourceAnalysis::dataSpace,ref["ref"].toString());
    const auto audio=record["audio"].toObject();
    require(SpeechEvidence::current(audio)&&audio["status"]=="transcribed"&&!audio["speech"].toArray().isEmpty(),"actual pinned ASR unavailable");
    QJsonObject spoken;
    for(auto value:ep.lastPlan["readEvidence"].toObject()["observations"].toArray()){
        const auto o=value.toObject();
        if(o["modality"]=="speech_transcript"&&!o["literal"].toString().trimmed().isEmpty()){spoken=o;break;}
    }
    require(!spoken.isEmpty(),"actual ASR transcript did not enter bounded catalog");
    answer(j,QJsonArray{selection(spoken)},spoken["uncertain"].toBool()?"awaiting_input":"completed",
        spoken["literal"].toString(),"0–3000 ms");
    std::cerr<<"BOUNDED_ACTUAL_SPEECH_SELECTED uncertainty="<<spoken["uncertain"].toBool()<<"\n";

    const auto visionQuery=QStringLiteral("片尾的画面是什么颜色？");
    j=send(visionQuery,ending,range(3000,6000));ref=j["analysis"].toArray().first().toObject();
    record=db.get(SourceAnalysis::dataSpace,ref["ref"].toString());
    require(record["readScopedLocalVisual"].toBool()&&!record["segments"].toArray().isEmpty(),"real scoped observations not retained");
    QJsonObject scene;for(auto v:ep.lastPlan["readEvidence"].toObject()["observations"].toArray()){
        const auto o=v.toObject();if(o["modality"]=="visual_scene"&&o["literal"].toString().contains("绿")){scene=o;break;}
    }
    require(!scene.isEmpty()&&scene["uncertain"].toBool(),"real green frame evidence missing/overclaimed");
    answer(j,QJsonArray{selection(scene)},"awaiting_input",scene["literal"].toString(),"9000–12000 ms");
    std::cerr<<"BOUNDED_ACTUAL_ENDING_FRAME_SELECTED_UNCERTAIN\n";

    j=send("第二个视频画面里的关键信息有哪些？",ending,range(0,6000));
    ref=j["analysis"].toArray().first().toObject();record=db.get(SourceAnalysis::dataSpace,ref["ref"].toString());
    require(!record["segments"].toArray().isEmpty()&&record["readScopedLocalVisual"].toBool(),"exact second-source content evidence missing");
    // Frame colors alone do not establish whether the content is
    // indispensable. Do not fake a semantic answer from a selection.
    answer(j,QJsonArray{},"awaiting_input","没有选到");
    std::cerr<<"BOUNDED_ACTUAL_SECOND_SOURCE_RETAINED_SEMANTIC_LIMIT\n";
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    try{units();if(app.arguments().contains("--actual"))actual();return 0;}
    catch(const std::exception&e){std::cerr<<"bounded read quality: "<<e.what()<<"\n";return 1;}
}
