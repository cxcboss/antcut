// Independent second actual owner-advice breadth panel. The first 12-case
// fixture and its raw result remain unchanged.
#define ANTCUT_OWNER_ARB_FIXTURE_ONLY
#include "owner_turn_arbitration_actual.cpp"
#undef ANTCUT_OWNER_ARB_FIXTURE_ONLY
#include "core/readevidence.h"
namespace {
void placedReview(const QTemporaryDir&tmp,const QString&red,const QString&blue,const QString&green){
    flags(true);const QString owner="帮我评估当前草稿的整体画面构图，给出改进建议，不要动草稿";
    const auto dir=tmp.filePath("placed-review");require(QDir().mkpath(dir),"placed review capture");
    const auto path=QDir(dir).filePath("studio");
    MediaEngine media;Studio studio(path,&media);Store db(path);Loopback ep;
    require(studio.saveConnection({{"id","review-provider"},{"name","fixture"},{"kind","api"},{"model","review-fixture"},
        {"endpoint",ep.url()},{"vision",false},{"visionAuto",false}}),studio.error());
    studio.newProject("Synthetic placed review");const auto pid=studio.projectId();studio.setActiveConnectionId("review-provider");
    studio.importUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue),QUrl::fromLocalFile(green)});
    waitFor([&]{return studio.timelineClips().size()==3&&!studio.busy();},"actual placed originals");
    const auto initial=db.get("documents",pid);const auto rows=initial.value("clips").toArray();
    const auto a=rows.at(0).toObject(),b=rows.at(1).toObject(),decoy=rows.at(2).toObject();
    studio.perform("remove",{{"clipId",decoy.value("id")}});
    studio.perform("trim",{{"clipId",a.value("id")},{"inMs",100},{"durationMs",1900}});
    studio.perform("trim",{{"clipId",b.value("id")},{"inMs",400},{"durationMs",1600}});
    const auto before=db.get("documents",pid);
    require(before.value("assets").toArray().size()==3&&before.value("clips").toArray().size()==2,"unplaced source decoy");
    QTcpSocket*held=nullptr;QJsonArray picks;
    ep.received=[&](const Capture&cap,QTcpSocket*sock){
        require(!held&&ep.posts.size()==1&&!containsPrivate(cap.context)&&cap.images.isEmpty(),"one scoped review dispatch");
        const auto j=jobFor(db,pid,owner),cert=j.value("sourceScopeCertificate").toObject();
        const auto aid=a.value("assetId").toString(),bid=b.value("assetId").toString(),cid=decoy.value("assetId").toString();
        const QJsonObject ranges{{aid,QJsonArray{QJsonObject{{"startMs",100},{"endMs",2000}}}},{bid,QJsonArray{QJsonObject{{"startMs",400},{"endMs",2000}}}}};
        require(cert.value("kind")=="read"&&cert.value("ranges")==ranges&&j.value("analysis").toArray().size()==2,"all and only placed retained source ranges");
        for(auto v:j.value("analysis").toArray()){
            const auto ref=v.toObject(),data=db.get(SourceAnalysis::dataSpace,ref.value("ref").toString());
            require(ranges.contains(ref.value("assetId").toString())&&!data.value("segments").toArray().isEmpty()&&
                ref.value("contentId")==hashFile(ref.value("assetId")==aid?red:blue),"native evidence actual source bytes");
        }
        for(const auto&native:QStringList{pid,aid,bid,cid,a.value("id").toString(),b.value("id").toString(),decoy.value("id").toString()})
            require(!cap.rawBody.contains(native.toUtf8()),"native identity or unplaced source escaped");
        const auto wire=cap.context.value("readEvidence").toObject();QSet<QString> sources;
        for(auto item:wire.value("observations").toArray()){
            const auto v=item.toObject();const auto source=v.value("source").toString();
            if(sources.contains(source))continue;sources.insert(source);
            QJsonObject pick;for(auto k:{"id","modality","startMs","endMs","literal"})pick[k]=v.value(k);
            picks.append(pick);
        }
        require(sources.size()==2&&picks.size()==2&&cap.context.value("creativeStudyOnly")==true,"exact two scoped read alias sources");
        storeProof(QDir(dir).filePath("http.json"),QJsonDocument::fromJson(cap.rawBody).object());
        storeProof(QDir(dir).filePath("proof.json"),{{"job",j},{"before",before}});held=sock;
    };
    require(studio.send(owner),studio.error());
    waitFor([&]{return held||!ep.error.isEmpty()||terminal(jobFor(db,pid,owner));},"placed review dispatch or terminal",120000);
    require(ep.error.isEmpty()&&held,"actual source review reached loopback");
    Loopback::answer(held,{{"reply","未核实的额外建议"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"},{"readEvidenceSelections",picks}});
    waitFor([&]{return terminal(jobFor(db,pid,owner));},"actual placed review terminal");
    const auto done=jobFor(db,pid,owner);
    storeProof(QDir(dir).filePath("terminal.json"),{{"before",before},{"after",db.get("documents",pid)},{"job",done}});
    require(done.value("readEvidenceHostAnswer")==true&&!done.value("reply").toString().contains("未核实的额外建议")&&
        db.get("documents",pid)==before&&!db.hasRoundEdits(pid,done.value("id").toString())&&ep.posts.size()==1,
        "zero-write actual grounded host review; uncertain answer remains explicit");
    std::cerr<<"PLACED_REVIEW_STATUS "<<qPrintable(done.value("status").toString())<<"\n";
}
}
int main(int argc,char **argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    const auto capture=qEnvironmentVariable("ANTCUT_OWNER_ARB_CAPTURE");
    require(!capture.isEmpty()&&QDir().mkpath(capture),"private capture");
    QTemporaryDir t(QDir(capture).filePath("owner-arb-breadth-XXXXXX"));require(t.isValid(),"private isolated root");t.setAutoRemove(false);
    const auto red=video(t,"PRIVACY_RED.mp4","red"),blue=video(t,"PRIVACY_BLUE.mp4","blue"),green=video(t,"PRIVACY_GREEN.mp4","green");
    qputenv("ANTCUT_MEASURED_TONE_ENABLE","1");
    const QList<Case> cases{
        {"evaluate","希望评估叙事安排，不修改草稿","advice"},
        {"critique","认真点评一下转场选择，给我三个建议","advice"},
        {"feedback","先不动时间线，帮我审视字幕排版的原则","advice"},
        {"review","想复盘下剪辑方法，给我两个改进方向","advice"},
        {"fact","审视一下配色策略，第二段视频画面是什么颜色？不要动草稿","read",1},
        {"conflicting","评价一下镜头取舍，把第一段视频删掉，不动草稿","negative"},
        {"unknown","有点不舒服，先不要动草稿，待会儿再看","negative"}
    };
    int pass=0;
    for(const auto&c:cases){
        try{
            runCase(c,t,red,blue,green);
            if(c.name=="fact"){
                QFile f(t.filePath("fact/terminal.json"));require(f.open(QIODevice::ReadOnly),"measured fact actual terminal");
                const auto j=QJsonDocument::fromJson(f.readAll()).object().value("job").toObject();
                require(j.value("status")=="completed"&&j.value("reply").toString().contains("蓝"),"completed measured color fact within advisory turn");
            }
            ++pass;std::cerr<<"PASS "<<qPrintable(c.name)<<"\n";
        }catch(const std::exception&e){std::cerr<<"FAIL "<<qPrintable(c.name)<<" "<<e.what()<<"\n";}
    }
    try{placedReview(t,red,blue,green);++pass;std::cerr<<"PASS placed-review\n";}catch(const std::exception&e){std::cerr<<"FAIL placed-review "<<e.what()<<"\n";}
    std::cout<<"OWNER_ARB_BREADTH_ACTUAL "<<pass<<"/"<<cases.size()+1<<" path="<<qPrintable(t.path())<<"\n";
    return pass==cases.size()+1?0:1;
}
