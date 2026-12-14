// Independent prospective real Studio integration safety fixture. This
// source-only test requires actual native helper/recognition lease later.
#define main existing_source_fixtures_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "ownerturnrouting.h"
#include "ownerauthorityexclusive.h"
#include "rolecompositionsemanticowner.h"
#include "rolecompositioncommit.h"
#include "legacycompoundcommit.h"
#include <QtEndian>
#include <cmath>
namespace {
namespace OA=OwnerAuthorityExclusive;
QString newOwnerJob(Store&db,const QString&pid,const QSet<QString>&prior){
    QString id;
    wait([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();const auto jid=j.value("id").toString();
        if(j.value("scope")==pid&&!prior.contains(jid)){require(id.isEmpty()||id==jid,"one actual owner job");id=jid;}}
        return !id.isEmpty();},"new owner job",30000);return id;
}
void save(const QString&p,const QJsonObject&o){
    QFile f(p);const auto b=QJsonDocument(o).toJson(QJsonDocument::Indented);
    require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(b)==b.size(),"actual private fixture capture");
}
void raw(const QTemporaryDir&t,const QString&name,const QByteArray&data){
    QFile f(t.filePath(name));require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(data)==data.size(),"raw fixture HTTP");
}
void bytes(const QString&p,const QByteArray&data){QFile f(p);require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(data)==data.size(),"synthetic fixture");}
QByteArray tone(){
    constexpr int n=80000,rate=16000;QByteArray b;
    const auto u32=[&](quint32 x){char a[4];qToLittleEndian(x,a);b.append(a,4);};
    const auto u16=[&](quint16 x){char a[2];qToLittleEndian(x,a);b.append(a,2);};
    b.append("RIFF");u32(36+2*n);b.append("WAVEfmt ");u32(16);u16(1);u16(1);u32(rate);u32(rate*2);u16(2);u16(16);b.append("data");u32(n*2);
    for(int i=0;i<n;++i)u16(quint16(qint16(6000*std::sin(2*3.141592653589793*770*i/rate))));return b;
}
QJsonObject userWire(const Endpoint&ep){
    const auto m=QJsonDocument::fromJson(ep.lastRaw).object().value("messages").toArray();
    require(!m.isEmpty(),"actual HTTP provider messages");
    const auto body=m.last().toObject().value("content");
    if(body.isString())return QJsonDocument::fromJson(body.toString().toUtf8()).object();
    return ep.lastPlan;
}
void answer(Endpoint&ep,const QJsonObject&o){ep.answer(2,0,QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact)));}
void flags(){
    for(auto k:{"ANTCUT_OWNER_TURN_ARBITRATION_ENABLE","ANTCUT_OWNER_DISCUSSION_CONTRACT_ENABLE","ANTCUT_TYPED_INTENT_ENABLE",
        "ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE",
        "ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","ANTCUT_OBSERVATION_NECESSITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE",
        "ANTCUT_PROVIDER_READ_ALIAS_ENABLE","ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE","ANTCUT_MEASURED_TONE_ENABLE",
        "ANTCUT_SOURCE_UNDERSTANDING_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_WAV48_ENABLE",
        "ANTCUT_SOURCE_UNDERSTANDING_WAV48_MULTIROLE_ENABLE","ANTCUT_SOURCE_AUDIO_CACHE_ENABLE",
        "ANTCUT_ROLE_COMPOSITION_V2_ENABLE","ANTCUT_ROLE_COMPOSITION_UNIVERSE_ENABLE","ANTCUT_ROLE_COMPOSITION_SEMANTIC_ENABLE",
        "ANTCUT_LEGACY_COMPOUND_ENABLE","ANTCUT_OCCURRENCE_OWNER_FIXED_ENABLE","ANTCUT_OWNER_OPERATION_AST_ENABLE",
        "ANTCUT_SOURCE_UNDERSTANDING_MULTIROLE_DIRECT_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_MULTIROLE_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE"})qputenv(k,"1");
}
void initialConnection(Studio&studio,Endpoint&ep,bool vision){
    require(studio.saveConnection({{"id","shared-profile"},{"name","private synthetic loopback"},{"kind","api"},{"model","image-model"},
        {"vision",vision},{"visionModel","image-model"},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
    studio.newProject("Independent shared routing fixture");studio.setActiveConnectionId("shared-profile");
}
void advice(const QTemporaryDir&t,const QString&red,const QString&blue,const QString&mode){
    const auto path=t.filePath("studio");MediaEngine media;Studio studio(path,&media);Store db(path);Endpoint ep;
    initialConnection(studio,ep,false);const auto pid=studio.projectId();
    studio.importUrls({QUrl::fromLocalFile(red),QUrl::fromLocalFile(blue)});
    wait([&]{return studio.timelineClips().size()==2&&!studio.busy();},"actual current visible videos");
    const auto before=db.get("documents",pid);
    const auto rows=before.value("clips").toArray();const auto target=rows.at(1).toObject(),first=rows.at(0).toObject();
    if(mode=="compound-conflict"){
        const auto p=QStringLiteral("当前时间线0到6秒的主轨视频末尾剪掉半秒，保持起点不变，不移动其他片段");
        const auto prior=jobIds(db);require(studio.send(p),studio.error());
        // This direct exact owner route persists job synchronously, before
        // its queued native pump. No wait/event loop before corruption.
        QString jid;for(auto v:db.list("jobs")){const auto j=v.toObject();if(!prior.contains(j.value("id").toString())&&j.value("scope")==pid)jid=j.value("id").toString();}
        auto j=db.get("jobs",jid);const auto mid=j.value("messageId").toString();auto owner=db.get("chat/"+pid,mid);
        require(j.contains(LegacyCompoundCommit::grantKey)&&owner.contains(LegacyCompoundCommit::grantKey),"actual granted exact occurrence before corruption");
        owner["roleSkeletonDestination"]=QJsonObject{{"invalid","competing route"}};
        db.put("chat/"+pid,mid,owner);
        wait([&]{return terminal(db.get("jobs",jid));},"competing role marker before native entry");
        const auto after=db.get("jobs",jid);
        require(after.value("status")!="completed"&&after.value("outcomeNotVerified")==true&&db.get("documents",pid)==before&&
            !db.hasRoundEdits(pid,jid)&&!db.applied(LegacyCompoundCommit::appliedKey(jid))&&ep.models.isEmpty(),"actual cross-family attempt denied");
        save(t.filePath("compound-conflict.json"),{{"job",after},{"owner",owner},{"before",before},{"after",db.get("documents",pid)}});return;
    }
    if(mode=="orphan"){
        const QString p="请评价转场安排，不要修改草稿";
        const auto prior=jobIds(db);require(studio.send(p),studio.error());
        QString mid;QJsonObject owner;
        for(auto v:db.list("chat/"+pid)){const auto x=v.toObject();if(x.value("role")=="user"&&x.value("text")==p){mid=x.value("id").toString();owner=x;}}
        require(!mid.isEmpty()&&OA::family({},owner)==OA::Family::None,"ordinary pending owner before corruption");
        owner["roleSkeletonDestination"]=QJsonObject{{"orphan","not authority"}};
        db.put("chat/"+pid,mid,owner);
        wait([&]{return db.get("chat/"+pid,mid).value("status")=="stopped";},"orphan owner stopped before generic dispatch",30000);
        require(jobIds(db)==prior&&db.get("documents",pid)==before&&ep.models.isEmpty(),"orphan cannot fall into generic model");
        save(t.filePath("orphan.json"),{{"owner",db.get("chat/"+pid,mid)},{"before",before},{"after",db.get("documents",pid)}});return;
    }
    const auto run=[&](const QString&p,QString kind){
        const auto prior=jobIds(db);const auto postCount=ep.models.size();require(studio.send(p),studio.error());
        const auto jid=newOwnerJob(db,pid,prior);
        wait([&]{return ep.pending||terminal(db.get("jobs",jid));},"actual owner stance dispatch",120000);
        auto j=db.get("jobs",jid);const auto owner=db.get("chat/"+pid,j.value("messageId").toString());
        require(OA::family(j,owner)==OA::Family::None,"advice/hold cannot be claimed as role or compound");
        if(kind=="advice"){
            require(ep.pending&&ep.models.size()==postCount+1,"actual pure advice provider dispatch");
            const auto wire=userWire(ep);raw(t,QString("advice-%1-http.json").arg(postCount),ep.lastRaw);
            require(wire.value("dialogueContract")==TurnExecutionContract::schema()&&wire.value("requiresTimelineEdit")==false&&
                wire.value("project").toObject()==QJsonObject{{"revision",before.value("revision")}}&&ep.imageCount==0,
                "role-prefixed advice revision-only projection");
            answer(ep,{{"reply","可以先确定旁白主线，再围绕它安排字幕与镜头。"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"}});
        }else if(kind=="source"){
            require(ep.pending&&ep.models.size()==postCount+1&&ep.imageCount==0,"actual current scoped native source read");
            const auto wire=userWire(ep);const auto cert=j.value("sourceScopeCertificate").toObject();const auto refs=j.value("analysis").toArray();
            require(cert.value("kind")=="read"&&cert.value("ranges").toObject().size()==1&&
                cert.value("ranges").toObject().contains(target.value("assetId").toString())&&refs.size()==1,
                "only actual requested placed second source");
            const auto ref=refs.first().toObject();
            require(ref.value("contentId")==sha(blue),"actual authorized current source bytes");
            QJsonObject choice;for(auto v:wire.value("readEvidence").toObject().value("observations").toArray()){
                const auto obs=v.toObject();if(obs.value("modality")=="visual_tone"&&!obs.value("uncertain").toBool())
                    for(auto k:{"id","modality","startMs","endMs","literal"})choice[k]=obs.value(k);
            }
            require(!choice.isEmpty(),"actual measured source color observation");
            for(auto id:QStringList{pid,target.value("id").toString(),first.value("id").toString(),target.value("assetId").toString()})
                require(!ep.lastRaw.contains(id.toUtf8()),"native identity escaped role advice source projection");
            raw(t,"source-http.json",ep.lastRaw);
            answer(ep,{{"reply","unverified model prose"},{"commands",QJsonArray{}},{"readOnlyDisposition","answer"},{"readEvidenceSelections",QJsonArray{choice}}});
        }else if(ep.pending){
            const auto wire=userWire(ep);
            require(wire.value("requiresTimelineEdit")!=true&&!wire.contains("analysis")&&ep.imageCount==0,"hold/conflict no writer or source projection");
            answer(ep,{{"reply","请确认当前只咨询"},{"commands",QJsonArray{}},{"readOnlyDisposition","clarify"}});
        }
        wait([&]{return terminal(db.get("jobs",jid));},"actual advice/hold terminal");
        j=db.get("jobs",jid);const auto after=db.get("documents",pid);
        require(after==before&&!db.hasRoundEdits(pid,jid)&&j.value("commands").toArray().isEmpty()&&
            OA::family(j,db.get("chat/"+pid,j.value("messageId").toString()))==OA::Family::None,"read-only role consultation no native changes");
        if(kind=="advice")require(j.value("status")=="completed","actual generic role advice completion");
        if(kind=="source")require(j.value("status")=="completed"&&j.value("readEvidenceHostAnswer")==true&&j.value("reply").toString().contains("蓝色"),"actual verified source tone fact");
        if(kind=="hold")require(j.value("status")!="completed"||!j.value("savedTimelineEdit").toBool(),"no fake role completion");
        save(t.filePath(QString("terminal-%1.json").arg(jid)),{{"job",j},{"before",before},{"after",after}});
    };
    run("按素材内容编排草稿时怎么安排旁白和字幕？","advice");
    run("请问用已导入音频和字幕素材制作草稿怎样安排，第二个视频的画面是什么颜色？不要修改草稿","source");
    run("按素材内容编排草稿：使用当前全部已导入视频素材、由模型选择片段和顺序、共2段。不要动草稿。","hold");
    run("按素材内容编排草稿时怎么处理旁白与《请删掉原视频？》这样的台词？不要修改草稿","advice");
}
void role(const QTemporaryDir&t,const QString&red,const QString&blue,const QString&mode){
    const auto base=QFileInfo(t.path()).canonicalFilePath();
    const auto voice=base+"/narration-independent.wav",srt=base+"/authored-independent.srt";
    bytes(voice,tone());bytes(srt,"1\n00:00:00,300 --> 00:00:01,000\nPRIVATE-FIRST-ROLE-TEXT\n\n2\n00:00:03,100 --> 00:00:04,200\nPRIVATE-SECOND-ROLE-TEXT\n");
    const QStringList files{red,blue,voice,srt};QHash<QString,QString> digests,ids,names;
    for(const auto&p:files)digests[p]=sha(p);
    const auto path=t.filePath("studio");MediaEngine media;Studio studio(path,&media);Store db(path);Endpoint ep;ep.captureImages=true;
    initialConnection(studio,ep,true);const auto pid=studio.projectId();
    QVariantList urls;for(auto p:files)urls.append(QUrl::fromLocalFile(p));
    studio.importBinUrls(urls);wait([&]{return db.get("documents",pid).value("assets").toArray().size()==4&&!studio.busy();},"actual independent bin import");
    const auto before=db.get("documents",pid);require(before.value("clips").toArray().isEmpty(),"real empty role draft");
    for(auto v:before.value("assets").toArray()){
        const auto a=v.toObject();const auto p=a.value("path").toString();ids[p]=a.value("id").toString();names[p]=a.value("name").toString();}
    const auto initialJobs=jobIds(db);studio.prepareSourceRecognition("start");
    wait([&]{return studio.sourceRecognitionConsent().value("state").toString()=="ready";},"actual whole bin recognition consent");
    studio.confirmSourceRecognition(studio.sourceRecognitionConsent().value("token").toString());
    const auto recognition=newOwnerJob(db,pid,initialJobs);QSet<QString> recognized;
    wait([&]{
        if(ep.pending){
            require(ep.imageCount>0&&ep.lastImages.size()==ep.imageCount,"actual native image samples");
            const auto pixel=ep.lastImages.first().pixelColor(ep.lastImages.first().width()/2,ep.lastImages.first().height()/2);
            const bool azure=pixel.blue()>pixel.red()+50;const auto source=azure?blue:red;
            require(!recognized.contains(source),"distinct actual native source");
            require(azure||pixel.red()>pixel.blue()+50,"source fixture actual color");
            recognized.insert(source);
            QJsonArray rows;for(auto f:ep.lastPlan.value("frames").toArray())
                rows.append(QJsonObject{{"frameId",f.toObject().value("frameId")},{"scene",azure?"azure panel":"crimson panel"},
                    {"events",QJsonArray{"static visible panel"}},{"visibleText",QJsonArray{}}});
            raw(t,QString("recognize-%1.json").arg(recognized.size()),ep.lastRaw);
            answer(ep,{{"frames",rows}});
        }
        return terminal(db.get("jobs",recognition));},"actual all authorized visual sources recognized");
    require(recognized.size()==2&&ep.models.size()==2&&db.get("jobs",recognition).value("status")=="completed"&&db.get("documents",pid)==before,
        "actual source recognition zero timeline write");
    const auto owner=QStringLiteral("请按素材内容编排草稿：使用当前全部已导入视频素材、由模型选择片段和顺序、共2段。完整使用旁白《%1》从零秒开始音量100%。保留字幕《%2》全部原文和原时码。总时长等于旁白。保持当前画布和帧率。保留原视频音频。不生成素材、不加音乐、不导出。").arg(names.value(voice),names.value(srt));
    require(!RoleCompositionSemanticOwner::compile(owner,before).isEmpty()&&
        !OwnerTurnRouting::blocksTimelineClaim(owner,TurnExecutionContract::inspect(owner)),"true affirmative independently complete role survives shared stance");
    const auto prior=jobIds(db);require(studio.send(owner),studio.error());
    QString jid;for(auto v:db.list("jobs")){const auto j=v.toObject();if(!prior.contains(j.value("id").toString())&&j.value("scope")==pid)jid=j.value("id").toString();}
    auto j=db.get("jobs",jid);const auto mid=j.value("messageId").toString();auto msg=db.get("chat/"+pid,mid);
    require(j.value("stage")=="role_skeleton_prepare"&&OA::only(OA::Family::RoleComposition,j,msg),"actual role grant persisted before worker");
    if(mode=="role-conflict-job"||mode=="role-conflict-owner"){
        if(mode=="role-conflict-job"){j["legacyCompoundOwnerGrant"]=QJsonObject{{"invalid","cross family"}};db.put("jobs",jid,j);}
        else{msg["legacyCompoundOwnerGrant"]=QJsonObject{{"invalid","cross family"}};db.put("chat/"+pid,mid,msg);}
        wait([&]{return terminal(db.get("jobs",jid));},"actual pre-worker competing owner/job marker");
        const auto done=db.get("jobs",jid);
        require(done.value("status")!="completed"&&done.value("outcomeNotVerified")==true&&db.get("documents",pid)==before&&
            !db.hasRoundEdits(pid,jid)&&ep.models.size()==2&&db.get(RoleCompositionCommit::receiptSpace,jid).isEmpty(),"actual competing marker no source planner or native edit");
        save(t.filePath("role-pre-conflict.json"),{{"job",done},{"owner",db.get("chat/"+pid,mid)},{"before",before},{"after",db.get("documents",pid)}});return;
    }
    wait([&]{return ep.pending||terminal(db.get("jobs",jid));},"actual one candidate-only role request");
    require(ep.pending&&ep.models.size()==3&&ep.imageCount==0,"one actual bounded role planner");
    const auto wire=userWire(ep);raw(t,"candidate-http.json",ep.lastRaw);
    for(const auto&p:files)require(!ep.lastRaw.contains(p.toUtf8())&&!ep.lastRaw.contains(ids.value(p).toUtf8())&&
        !ep.lastRaw.contains(digests.value(p).toUtf8())&&!ep.lastRaw.contains(names.value(p).toUtf8()),"raw private media identity escaped");
    require(!ep.lastRaw.contains("PRIVATE-FIRST-ROLE-TEXT")&&!ep.lastRaw.contains(owner.toUtf8()),"literal owner/source text escaped");
    QJsonArray chosen;
    for(const auto&scene:QStringList{"crimson panel","azure panel"}){
        bool found=false;
        for(auto v:wire.value("videos").toArray()){
            const auto vid=v.toObject();
            for(auto u:vid.value("observations").toArray()){
                const auto obs=u.toObject();if(obs.value("semantic").toObject().value("scene")!=scene)continue;
                const auto sample=obs.value("sampleMs").toInteger(-1),start=qBound<qint64>(qint64(0),sample-100,qint64(3500));
                chosen.append(QJsonObject{{"slot",wire.value("slots").toArray().at(chosen.size()).toObject().value("slot")},
                    {"source",vid.value("source")},{"sourceInMs",start},{"durationMs",2500},{"timelineStartMs",chosen.isEmpty()?0:2500},
                    {"observation",obs.value("observation")}});found=true;break;
            }if(found)break;
        }require(found,"actual observed source choice");
    }
    if(mode=="role-conflict-after"){
        // Genuine live role candidate request is outstanding. A competing
        // marker injected now must be rejected by native live guards, not
        // only the initial central dispatcher.
        auto live=db.get("jobs",jid),o=db.get("chat/"+pid,mid);
        live["directMixedOwnerProof"]=QJsonObject{{"invalid","cross family"}};
        o["directMixedOwnerProof"]=live.value("directMixedOwnerProof");
        db.transaction([&]{db.put("jobs",jid,live);db.put("chat/"+pid,mid,o);});
    }
    const QJsonObject response{{"version",1},{"dispatch",wire.value("dispatch")},{"segments",chosen}};
    answer(ep,response);wait([&]{return terminal(db.get("jobs",jid));},"actual candidate terminal");
    const auto done=db.get("jobs",jid),after=db.get("documents",pid),receipt=db.get(RoleCompositionCommit::receiptSpace,jid);
    if(mode=="role-conflict-after"){
        require(done.value("status")!="completed"&&after==before&&receipt.isEmpty()&&!db.hasRoundEdits(pid,jid)&&ep.models.size()==3,
            "post-dispatch competing marker native live denial");
    }else{
        require(done.value("status")=="completed"&&done.value("outcomeVerified")==true&&!receipt.isEmpty()&&
            db.hasSingleActiveAIRoundEdit(pid,jid)&&db.applied(RoleCompositionCommit::appliedKey(jid))&&
            after.value("revision").toInteger()==before.value("revision").toInteger()+1&&Edit::filmEnd(after)==5000&&after.value("clips").toArray().size()==5,
            "actual affirmative role native transaction unchanged by stance fence");
        const auto rows=after.value("clips").toArray();
        require(rows.at(0).toObject().value("assetId")==ids.value(red)&&rows.at(1).toObject().value("assetId")==ids.value(blue)&&
            rows.at(2).toObject().value("assetId")==ids.value(voice)&&rows.at(3).toObject().value("text")=="PRIVATE-FIRST-ROLE-TEXT",
            "actual role/source/authoritative caption timeline");
        const auto out=t.filePath("actual-role.mp4");studio.exportTo(QUrl::fromLocalFile(out));wait([&]{return QFileInfo(out).size()>0&&!media.exporting();},"actual native role MP4");
        studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before),"one undo actual role commit");
        studio.redo();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"one redo actual role commit");
    }
    for(const auto&p:files)require(sha(p)==digests.value(p),"physical originals untouched");
    save(t.filePath("role-terminal.json"),{{"job",done},{"before",before},{"after",after},{"receipt",receipt},{"candidate",response}});
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);flags();
    try{
        const auto mode=argc>1?QString::fromLocal8Bit(argv[1]):QStringLiteral("advice");
        require(QStringList{"advice","compound-conflict","orphan","positive","role-conflict-job","role-conflict-owner","role-conflict-after"}.contains(mode),"independent mode");
        const auto root=qEnvironmentVariable("ANTCUT_SHARED_OWNER_CAPTURE");require(!root.isEmpty()&&QDir().mkpath(root),"explicit private capture");
        QTemporaryDir t(QDir(root).filePath(mode+"-XXXXXX"));require(t.isValid(),"isolated synthetic fixture");t.setAutoRemove(false);
        const auto red=makeVideo(t,"independent-crimson","red"),blue=makeVideo(t,"independent-azure","blue");
        if(QStringList{"advice","compound-conflict","orphan"}.contains(mode))advice(t,red,blue,mode);
        else role(t,red,blue,mode);
        std::cout<<"PASS shared owner role arbitration "<<qPrintable(mode)<<" path="<<qPrintable(t.path())<<"\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
