// Host-owned observation answers must use only the independently frozen,
// currently verified catalog. No generic local planner, no writes/remote.
#define main original_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include "core/readevidence.h"
#include "core/sourceanalysis.h"
#include <QCryptographicHash>
#include <QFile>
#include <iostream>
#include <memory>
namespace {
QString sha(const QString&p){QFile f(p);QCryptographicHash h(QCryptographicHash::Sha256);require(f.open(QIODevice::ReadOnly)&&h.addData(&f),"actual source SHA");return QString::fromLatin1(h.result().toHex());}
QJsonObject findJob(Store&db,const QString&pid,const QString&prompt){auto all=db.list("jobs");for(qsizetype n=all.size();n>0;--n){const auto j=all.at(n-1).toObject();if(j.value("projectId")==pid&&j.value("prompt")==prompt)return j;}return {};}
bool done(const QJsonObject&j){return QStringList{"completed","awaiting_input","failed","cancelled"}.contains(j.value("status").toString());}
void waitFor(const std::function<bool()>&ready){QElapsedTimer t;t.start();while(!ready()){require(t.elapsed()<90000,"actual local source query did not reach terminal");QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(5);}}
void unit(){
    const QJsonObject range{{"startMs",0},{"endMs",1000}};
    const auto proof=QJsonObject{{"assetId","source-a"},{"sourceDigest",QString(64,'a')},{"sourceRanges",QJsonArray{range}}};
    auto row=[](QString id,QString asset,QString mode,QString literal,bool low=false){return QJsonObject{{"id",id},{"assetId",asset},{"source","A2"},{"modality",mode},{"startMs",100},{"endMs",400},{"literal",literal},{"uncertain",low}};};
    const auto scene=row("O1","source-a","visual_scene","本机抽帧平均色调：蓝色；画面描述（不确定）：水面",true);
    const auto intruder=row("O2","source-b","speech_transcript","PRIVATE NON-TARGET");
    QJsonObject c{{"version",1},{"localContentLoss",true},{"modes",QJsonObject{{"strict",true},{"visualScene",true},{"speech",true}}},
        {"requirements",QJsonArray{QJsonObject{{"assets",QJsonArray{"source-a"}},{"visualScene",true},{"speech",true}}}},
        {"proofs",QJsonArray{proof}},{"rows",QJsonArray{scene,intruder}}};
    auto answer=ReadEvidence::localAnswer(c,"剪掉第2段会不会损失必要信息？");auto text=answer.value("reply").toString();
    require(answer.value("needsInput").toBool()&&text.contains("蓝色")&&!text.contains("水面")&&!text.contains("PRIVATE")&&text.contains("没有可靠原声转录")&&text.endsWith("这条成片必须保留哪些信息？"),"bounded scene/uncertainty/other source rejected");
    auto speech=row("O3","source-a","speech_transcript","原话候选甲",true),alternative=row("O4","source-a","speech_candidate","原话候选乙",true);
    c["rows"]=QJsonArray{scene,speech,alternative,intruder};answer=ReadEvidence::localAnswer(c,"剪掉第2段会不会损失必要信息？");text=answer.value("reply").toString();
    require(answer.value("needsInput").toBool()&&text.contains("原话候选甲")&&text.contains("原话候选乙")&&text.contains("待核对"),"uncertain competing speech retained");
    c.remove("localContentLoss");c["modes"]=QJsonObject{{"strict",true},{"visualTone",true},{"visual",true}};
    c["requirements"]=QJsonArray{QJsonObject{{"assets",QJsonArray{"source-a"}},{"visualTone",true}}};
    const auto tone=row("O5","source-a","visual_tone","授权范围内本机抽帧平均色调（2个采样时点）：蓝色");c["rows"]=QJsonArray{tone,intruder};
    answer=ReadEvidence::localAnswer(c,"第2段视频画面是什么颜色？");require(!answer.value("needsInput").toBool()&&answer.value("reply").toString().contains("蓝色")&&!answer.value("reply").toString().contains("PRIVATE"),"local direct measured tone complete");
    auto outside=tone;outside["startMs"]=1000;outside["endMs"]=1200;c["rows"]=QJsonArray{outside};
    require(ReadEvidence::localAnswer(c,"第2段视频画面是什么颜色？").value("needsInput").toBool(),"outside range cannot become a fact");
}
void actual(){
    const auto capture=qEnvironmentVariable("ANTCUT_LOCAL_EVIDENCE_CAPTURE_DIR");
    if(!capture.isEmpty())require(QDir().mkpath(capture),"diagnostic capture root");
    QTemporaryDir tmp(capture.isEmpty()?QDir::temp().filePath("local-source-XXXXXX"):QDir(capture).filePath("local-source-XXXXXX"));
    require(tmp.isValid(),"isolated root");if(!capture.isEmpty())tmp.setAutoRemove(false);QStringList files,hashes;QVariantList urls;
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    for(int i=0;i<3;++i){const auto file=tmp.filePath(QString("scope-%1.mp4").arg(i));
        QStringList args{"-nostdin","-v","error","-f","lavfi","-i",QString("color=%1:s=160x90:r=25:d=2").arg(QStringList{"red","blue","green"}.at(i))};
        // A real sound-bearing candidate and an actual no-audio source. No
        // fabricated human speech or pre-written OCR output in these clips.
        if(i!=2)args<<"-f"<<"lavfi"<<"-i"<<QString("sine=frequency=%1:sample_rate=48000:duration=2").arg(330+i*110)<<"-c:a"<<"aac";
        args<<"-c:v"<<encoder<<"-threads"<<"1"<<"-t"<<"2"<<file;
        require(QProcess::execute("ffmpeg",args)==0,"synthetic fixture video");files<<file;hashes<<sha(file);urls<<QUrl::fromLocalFile(file);}
    const auto base=tmp.filePath("store");Store db(base);Endpoint ep;auto media=std::make_unique<MediaEngine>();auto studio=std::make_unique<Studio>(base,media.get());
    require(studio->saveConnection({{"id","never-remote"},{"name","synthetic loopback guard"},{"kind","api"},{"model","model-alpha"},{"vision",false},{"visionAuto",false},{"endpoint",ep.url()}}),studio->error());
    studio->newProject("Actual scoped local source");const auto pid=studio->projectId();studio->setActiveConnectionId("local");studio->importUrls(urls);
    waitFor([&]{return studio->timelineClips().size()==3&&!studio->busy();});
    int caseIndex=0;
    const auto run=[&](QString query,int ord,bool loss,bool expectSpeech,bool complete){
        const auto before=db.get("documents",pid);const auto row=before.value("clips").toArray().at(ord-1).toObject();const auto aid=row.value("assetId").toString();
        require(studio->send(query),studio->error());waitFor([&]{return done(findJob(db,pid,query))&&!studio->busy();});const auto j=findJob(db,pid,query),after=db.get("documents",pid);
        const auto jid=j.value("id").toString();const auto refs=j.value("analysis").toArray();const auto ref=refs.isEmpty()?QJsonObject{}:refs.first().toObject();
        const auto data=db.get(SourceAnalysis::dataSpace,ref.value("ref").toString());const auto scope=j.value("readEvidenceScope").toObject();
        const auto reply=j.value("reply").toString();int replies=0;for(auto v:db.list("chat/"+pid)){const auto m=v.toObject();if(m.value("jobId")==jid&&m.value("role")=="assistant")++replies;}
        if(!capture.isEmpty()){
            const auto evidence=QJsonDocument(QJsonObject{{"before",before},{"after",after},{"job",j},{"source",data},{"scope",scope},{"expectedAsset",aid},{"expectedSha256",hashes.at(ord-1)},{"providerPosts",ep.models.size()},{"replies",replies}}).toJson(QJsonDocument::Indented);
            QFile f(tmp.filePath(QString("case-%1.json").arg(++caseIndex)));require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(evidence)==evidence.size(),"synthetic native capture");
        }
        require(refs.size()==1&&ref.value("assetId")==aid&&ref.value("contentId")==hashes.at(ord-1)&&ref.value("sourceRanges")==QJsonArray{QJsonObject{{"startMs",0},{"endMs",2000}}}&&
            !data.value("segments").toArray().isEmpty(),"actual source digest/range/observations");
        require(scope.value("ranges").toObject().size()==1&&scope.value("assetModes").toObject().value(aid).toObject().value("speech").toBool()==expectSpeech,"actual modality scope");
        require(j.value("status")==QString(complete?"completed":"awaiting_input")&&j.value("localReadEvidenceAnswer").toBool()&&j.value("connectionId")=="local"&&
            !j.value("providerPlanProjected").toBool()&&replies==1&&db.applied("dialogue-terminal/"+jid)&&before==after&&!db.hasRoundEdits(pid,jid)&&j.value("commands").toArray().isEmpty()&&
            j.value("outputPath").toString().isEmpty()&&ep.models.isEmpty(),"actual one host answer zero remote/writes/export");
        if(loss)require(reply.contains("无法据此判断删除是否会损失必要信息")&&reply.endsWith("这条成片必须保留哪些信息？")&&!reply.contains("水面"),"actual useful uncertain content judgment");
        if(complete)require(reply.contains("蓝色"),"actual measured color answer");
        if(!loss&&!complete)require(reply.contains("语义")&&!reply.contains("水面"),"default OFF scene remains explicitly uncertain");
        std::cerr<<"LOCAL_EVIDENCE "<<query.toStdString()<<" "<<j.value("status").toString().toStdString()<<" "<<reply.toStdString()<<"\n";
    };
    // Pure metadata/how-to remains independent of source proof.
    const QString metadata="怎么删除第2个视频？";const auto original=db.get("documents",pid);require(studio->send(metadata),studio->error());
    waitFor([&]{return done(findJob(db,pid,metadata))&&!studio->busy();});const auto m=findJob(db,pid,metadata);
    require(m.value("status")=="completed"&&m.value("analysis").toArray().isEmpty()&&db.get("documents",pid)==original,"local metadata still zero analysis/edit");
    // Actual measured-tone completion is a gated feature, not an
    // implicit prerequisite of the new default independent local answer.
    // First prove default-OFF scene uncertainty, then enable all three
    // existing gates solely for the explicit color positive, and restore.
    run("第2段视频画面是什么颜色？",2,false,false,false);
    for(auto key:{"ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","ANTCUT_OBSERVATION_NECESSITY_ENABLE","ANTCUT_MEASURED_TONE_ENABLE"})qputenv(key,"1");
    run("第2段视频画面的平均色调是什么？",2,false,false,true);
    for(auto key:{"ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","ANTCUT_OBSERVATION_NECESSITY_ENABLE","ANTCUT_MEASURED_TONE_ENABLE"})qputenv(key,"0");
    run("剪掉第2段会不会损失必要信息？",2,true,true,false);
    studio.reset();media.reset();media=std::make_unique<MediaEngine>();studio=std::make_unique<Studio>(base,media.get());studio->openProject(pid);studio->resumeAfterOpen();waitFor([&]{return studio->projectId()==pid&&!studio->busy();});
    run("剪掉第3段会不会损失必要信息？",3,true,false,false);
    for(int i=0;i<3;++i)require(sha(files.at(i))==hashes.at(i),"source bytes preserved");
}
}
int main(int argc,char**argv){QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","ANTCUT_OBSERVATION_NECESSITY_ENABLE","ANTCUT_MEASURED_TONE_ENABLE"})qputenv(k,"0");try{unit();if(app.arguments().contains("--actual"))actual();return 0;}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
