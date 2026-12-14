// Standalone synthetic large-project experiment. Link exact release antcore
// and either the original v1 library or independent session candidate.
// Real native Edit + Store transaction; no Studio dispatcher, provider,
// user source, production DB, or application packaging.
#include "typedintent.h"
#include "core/edits.h"
#include "core/store.h"
#include "core/analysisinput.h"
#include "antcut_intent_v1.h"
#ifdef INDEX_SESSION_PILOT
#include "antcut_index_v1.h"
#endif
#include <QCoreApplication>
#include <QJsonDocument>
#include <QFile>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QTemporaryDir>
#include <QTimer>
#include <QEventLoop>
#include <QElapsedTimer>
#include <QFutureWatcher>
#include <QtConcurrent>
#include <iostream>
#include <memory>
#include <limits>
#include <cmath>
#include <stdexcept>
#include <sys/resource.h>
namespace {
void check(bool b,const char*m){if(!b)throw std::runtime_error(m);}
QByteArray bytes(const QJsonObject&o){return QJsonDocument(o).toJson(QJsonDocument::Compact);}
qint64 size(const QJsonObject&o){return bytes(o).size();}
QString fileHash(const QString &path){QFile f(path);check(f.open(QIODevice::ReadOnly),"file");QCryptographicHash h(QCryptographicHash::Sha256);check(h.addData(&f),"source hash");return QString::fromLatin1(h.result().toHex());}
QJsonObject fixture(int n,const QString&path,const QString &pid="big-fixture-A"){
    auto d=Edit::newDocument("Synthetic local large project");
    d["id"]=pid;d["revision"]=10;d["fps"]=30;d["fpsAutomatic"]=false;d["formatManual"]=true;
    d["createdAt"]="fixed";d["updatedAt"]="fixed";d["openedAt"]="fixed";
    d["width"]=1920;d["height"]=1080;d["unknown"]=QJsonObject{{"openedAt","nested-preserve"},{"nil",QJsonValue::Null},{"num",1.125}};
    auto sig=analysisFileSignature(path);check(!sig.isEmpty(),"source signal");
    QJsonArray clips,assets;
    for(int i=0;i<n;i++){
        auto aid=QString("asset-%1").arg(i),cid=QString("clip-%1").arg(i);
        bool cap=i%5==1,audio=i%10==3,voice=i%10==8,sticker=i%10==4;
        QString track=cap?"subtitle":audio?"audio":voice?"voice":sticker?"sticker":"video";
        QJsonObject a{{"id",aid},{"kind","video"},{"name",QString("SYNTHETIC_PRIVATE_ASSET_TITLE_%1.mp4").arg(i)},{"path",path},
            {"durationMs",5000},{"width",320},{"height",180},{"fps",30},{"hasAudio",true},{"contentSignature",sig},
            {"unknownPluginData",QJsonObject{{"private","SYNTHETIC_PLUGIN_DO_NOT_PROJECT"},{"nested",QJsonArray{"甲","😀",QJsonValue::Null,1.25}}}}};
        if(sticker){a["kind"]="image";}
        assets.append(a);
        QJsonObject c{{"id",cid},{"assetId",cap?QString():aid},{"track",track},{"startMs",qint64(i)*1000},{"durationMs",900},
            {"inMs",sticker||cap?0:100},{"volume",1},{"unknownClipMetadata",QJsonObject{{"nil",QJsonValue::Null},{"opaque","SYNTHETIC_PLUGIN_DO_NOT_PROJECT"}}}};
        if(cap){c["text"]=QString("原始字幕 %1 私密无关文案 SYNTHETIC_UNRELATED_CAPTION_😀").arg(i);c["color"]="#ffffcc";c["fontSize"]=36;c["autoReadingMs"]=900;}
        if(audio){c["videoLane"]="music";}
        if(voice){c["videoLane"]="voice";}
        clips.append(c);
    }
    d["assets"]=assets;d["clips"]=clips;return d;
}
QJsonObject row(const QJsonObject &d,const QString&id){
    for(auto v:d["clips"].toArray()){auto x=v.toObject();if(x["id"]==id)return x;}
    return {};
}
QJsonObject patchRow(QJsonObject d,int i,const QString &key,const QJsonValue &value){
    auto cs=d["clips"].toArray();auto c=cs[i].toObject();c[key]=value;cs[i]=c;d["clips"]=cs;return d;
}
QJsonObject projectionOld(const QJsonObject&d){
    QJsonArray c,a;
    for(auto v:d["clips"].toArray()){auto x=v.toObject();QJsonObject y;
        for(auto k:{"id","editRef","assetId","track","videoLane","startMs","inMs","durationMs","volume","disabled","speed","sourceDurationMs","fadeInMs","fadeOutMs","audioFadeInMs","audioFadeOutMs","audioDetached","autoReadingMs"})if(x.contains(k))y[k]=x[k];
        if(x["track"]=="subtitle")y["text"]=x["text"];c.append(y);}
    for(auto v:d["assets"].toArray()){auto x=v.toObject();QJsonObject y;
        for(auto k:{"id","editRef","kind","durationMs","hasAudio","fps","width","height"})if(x.contains(k))y[k]=x[k];a.append(y);}
    return {{"id",d["id"]},{"revision",d["revision"]},{"clips",c},{"assets",a},{"width",d["width"]},{"height",d["height"]},{"fps",d["fps"]}};
}
QJsonObject plan(const QJsonObject &d,int nsteps){
    const auto clips=d["clips"].toArray();
    QJsonArray tids,assets,ops{"volume","caption_text"},conditions,commands,protect,lans;
    QJsonObject fields,evidence;QSet<QString> aseen,laneSeen,targets;
    // Deterministically select dispersed targets near the end, mixed manual
    // captions and original audio. Never touch linked or structural rows.
    for(qsizetype i=clips.size()-1;i>=0&&tids.size()<nsteps;--i){
        auto c=clips[i].toObject();auto id=c["id"].toString(),track=c["track"].toString();
        if(track!="video"&&track!="subtitle")continue;
        targets.insert(id);tids.append(id);const auto a=c["assetId"].toString();
        if(!a.isEmpty()&&!aseen.contains(a)){assets.append(a);aseen.insert(a);}
        if(!laneSeen.contains(track)){lans.append(QJsonObject{{"track",track},{"lane",""}});laneSeen.insert(track);}
        QJsonObject want;QSet<QString> allowed;
        if(track=="video"){
            want={{"volume",0.25}};
            commands.append(QJsonObject{{"op","volume"},{"clip_id",id},{"gain",0.25}});
            allowed={"volume","audioDetached"};
        }else{
            QString text=QString("人工确认售价23元 · %1").arg(id);
            want={{"text",text},{"startMs",c["startMs"]},{"durationMs",c["durationMs"]}};
            commands.append(QJsonObject{{"op","caption_text"},{"clip_id",id},{"text",text}});
            evidence[id]=QJsonObject{{"exact_text",text},{"provenance",QJsonObject{{"origin","user_supplied"}}}};
            allowed={"text","autoReadingMs"};
        }
        conditions.append(QJsonObject{{"kind","clip_fields"},{"clip_id",id},{"fields",want}});
        QJsonArray keep;for(auto it=c.begin();it!=c.end();++it)if(it.key()!="id"&&!allowed.contains(it.key()))keep.append(it.key());
        fields.insert(id,keep);
    }
    check(tids.size()==nsteps,"fixture targets");
    for(auto v:clips){auto id=v.toObject()["id"].toString();if(!targets.contains(id))protect.append(id);}
    auto binding=QJsonObject{{"project_id",d["id"]},{"revision",d["revision"]},{"turn_id","synthetic-turn"}};
    auto guard=QJsonObject{{"schema_version",1},{"binding",binding},{"snapshot_hash",TypedIntent::fingerprint(d)},
        {"authorized_kind","edit"},{"selected_ids",QJsonArray{}},{"playhead_ms",0},{"allowed_clips",tids},{"allowed_assets",assets},
        {"allowed_lanes",lans},{"allowed_ops",ops},{"preserve",QJsonObject{{"clips",protect},{"fields",fields},
             {"project_fields",QJsonArray{"name","fps","width","height","markers","workRange","exportSegments"}},{"lanes",QJsonArray{}},{"source_spans",QJsonArray{}}}},
        {"required_conditions",conditions},{"caption_evidence",evidence},{"allow_proven_noop",false},{"export",QJsonValue::Null}};
    auto intent=QJsonObject{{"schema_version",1},{"binding",binding},{"kind","edit"},{"objective","Isolated exact synthetic target plan"},
         {"target_ids",tids},{"commands",commands},{"postconditions",conditions},{"export_ticket_id",QJsonValue::Null},{"clarification",QJsonValue::Null}};
    return {{"guard",guard},{"intent",intent}};
}
QJsonObject oldRequest(const QJsonObject&d,const QJsonObject&params,QJsonObject action){
    return TypedIntent::request({{"document",d},{"guard",params["guard"]}},params["intent"].toObject(),action);
}
QJsonObject takeResult(AntCutIntentReplyV1 *raw){
    std::unique_ptr<AntCutIntentReplyV1,decltype(&antcut_intent_reply_free_v1)> r(raw,antcut_intent_reply_free_v1);
    size_t n=0;auto p=r?antcut_intent_reply_bytes_v1(r.get(),&n):nullptr;
    check(p&&n<=64*1024*1024,"ffi reply");
    return QJsonDocument::fromJson(QByteArray((const char*)p,qsizetype(n))).object();
}
#ifdef INDEX_SESSION_PILOT
struct Session {
    std::unique_ptr<AntCutIndexCancelV1,decltype(&antcut_index_cancel_free_v1)> cancel{antcut_index_cancel_new_v1(),antcut_index_cancel_free_v1};
    std::unique_ptr<AntCutIndexSnapshotV1,decltype(&antcut_index_snapshot_free_v1)> snap{nullptr,antcut_index_snapshot_free_v1};
    std::unique_ptr<AntCutIndexSessionV1,decltype(&antcut_index_session_free_v1)> session{nullptr,antcut_index_session_free_v1};
    explicit Session(const QJsonObject&d){auto b=bytes(d);snap.reset(antcut_index_snapshot_new_v1((const uint8_t*)b.data(),b.size(),cancel.get()));check(bool(snap),"snapshot");}
    QJsonObject project(const QJsonObject &scope){auto b=bytes(scope);return takeResult(antcut_index_project_v1(snap.get(),(const uint8_t*)b.data(),b.size()));}
    QJsonObject compile(const QJsonObject&p){auto b=bytes(p);session.reset(antcut_index_prepare_v1(snap.get(),(const uint8_t*)b.data(),b.size(),cancel.get()));check(bool(session),"session");return takeResult(antcut_index_describe_v1(session.get()));}
    QJsonObject action(const QJsonObject&q){auto b=bytes(q);return takeResult(antcut_index_action_v1(session.get(),(const uint8_t*)b.data(),b.size(),cancel.get()));}
    void stop(){antcut_index_cancel_signal_v1(cancel.get());}
};
#endif
QJsonObject journal(const QJsonArray&r={}){return {{"verified",r},{"legacy_applied",QJsonArray{}},{"artifact",QJsonValue::Null}};}
QJsonObject nextAction(const QJsonObject&d,const QJsonObject&j,bool cancel=false){return {{"kind","next"},{"actual",d},{"journal",j},{"cancelled",cancel}};}
QJsonObject verifyAction(const QJsonObject&before,const QJsonObject&after,const QJsonObject&j,int i){return {{"kind","verify_step"},{"before",before},{"after",after},{"journal",j},{"index",i}};}
QJsonObject checked(const QJsonObject&r){if(!r["ok"].toBool())throw std::runtime_error(QString("proof %1").arg(QString::fromUtf8(bytes(r))).toStdString());return r["result"].toObject();}
QJsonObject nativeStep(const QJsonObject&before,const QJsonObject&step){
    auto after=before;const auto cmd=step["native_command"].toObject();auto type=cmd["type"].toString();
    auto label=Edit::applyTimelineAction(after,type,cmd);if(label.isEmpty())Edit::apply(after,type,cmd);else Edit::updateFrameRate(after);
    after["revision"]=before["revision"].toInteger()+1;
    check(!Edit::diff(before,after).isEmpty(),"native no-op");
    check(TypedIntent::fingerprint(after)==step["after_hash"].toString(),"native differs from existing v1 SHA");
    return after;
}
double ms(QElapsedTimer &t){return t.nsecsElapsed()/1e6;}
template<class F> QJsonObject timed(F&&f){
    QElapsedTimer clock,last;clock.start();last.start();QTimer heartbeat;heartbeat.setTimerType(Qt::PreciseTimer);
    QList<double> gaps;QObject::connect(&heartbeat,&QTimer::timeout,[&]{gaps.append(last.nsecsElapsed()/1e6);last.restart();});heartbeat.start(10);
    QEventLoop settle;QTimer::singleShot(30,&settle,&QEventLoop::quit);settle.exec();
    QElapsedTimer action;action.start();auto result=f();const double elapsed=ms(action);
    QEventLoop after;QTimer::singleShot(30,&after,&QEventLoop::quit);after.exec();heartbeat.stop();std::sort(gaps.begin(),gaps.end());
    result["elapsedMs"]=elapsed;result["maxUiHeartbeatGapMs"]=gaps.isEmpty()?0:gaps.last();result["ticks"]=gaps.size();
    result["p95UiHeartbeatGapMs"]=gaps.isEmpty()?0:gaps.at(qMax<qsizetype>(0,qsizetype(std::ceil(gaps.size()*.95))-1));return result;
}
QJsonObject asynchronous(const std::function<QJsonObject()> &work){
    QFutureWatcher<QJsonObject> watcher;QEventLoop loop;
    QObject::connect(&watcher,&QFutureWatcher<QJsonObject>::finished,&loop,&QEventLoop::quit);
    watcher.setFuture(QtConcurrent::run(work));if(!watcher.isFinished())loop.exec();return watcher.result();
}
QJsonObject baselineCap(const QJsonObject&d){
    return timed([&]{
        auto basis=TypedIntent::freeze(QStringLiteral("不要去掉视频的画面，只让第2段无声"),d,"cap-turn",{},0,{},false);
        return QJsonObject{{"state",basis["state"]},{"reason",basis["reason"]},{"cap",TypedIntent::exceedsClipCap(d)}};
    });
}
QJsonObject benchmark(int n,int k,const QString&path,const QString&mode){
    auto d=fixture(n,path);auto p=plan(d,k);
    QJsonObject out{{"n",n},{"steps",k},{"mode",mode},{"bytes",size(d)},{"oldProjectionBytes",size(projectionOld(d))},{"snapshotHash",TypedIntent::fingerprint(d)}};
    if(mode=="cap"){out["freeze"]=baselineCap(d);return out;}
    QJsonObject validation;
    if(mode=="baseline"){
        out["prepare"]=timed([&]{auto r=oldRequest(d,p,{{"kind","validate"}});validation=checked(r);return QJsonObject{{"ok",true}};});
        const auto step=validation["steps"].toArray().first().toObject();
        auto after=nativeStep(d,step);
        out["next"]=timed([&]{auto r=oldRequest(d,p,nextAction(d,journal()));check(checked(r)["kind"]=="apply","old next");return QJsonObject{{"ok",true}};});
        out["verify"]=timed([&]{auto r=oldRequest(d,p,verifyAction(d,after,journal(),0));check(checked(r)["after_hash"]==step["after_hash"],"old proof");return QJsonObject{{"ok",true}};});
        out["finalHash"]=validation["final_hash"];out["planHash"]=validation["plan_hash"];
    }
#ifdef INDEX_SESSION_PILOT
    else if(mode=="candidate"||mode=="candidate-old-abi"){
        if(mode=="candidate-old-abi"){
            out["prepare"]=timed([&]{validation=checked(oldRequest(d,p,{{"kind","validate"}}));return QJsonObject{{"ok",true}};});
            out["finalHash"]=validation["final_hash"];out["planHash"]=validation["plan_hash"];return out;
        }
        std::unique_ptr<Session> s;
        QJsonObject compactProjection;
        out["prepare"]=timed([&]{return asynchronous([&]{
            s=std::make_unique<Session>(d);validation=checked(s->compile(p));
            const auto targets=p["intent"].toObject()["target_ids"].toArray();
            // For scope stress and context locality, a projection of one
            // precise target + two temporal neighbors (not entire batch).
            compactProjection=checked(s->project({{"targets",QJsonArray{targets.first()}},{"protected",QJsonArray{}},{"neighbor_radius",1},{"include_target_caption",true}}));
            return QJsonObject{{"ok",true}};
        });});
        auto q=bytes(compactProjection);check(!q.contains("SYNTHETIC_PLUGIN_DO_NOT_PROJECT")&&!q.contains("SYNTHETIC_PRIVATE_ASSET_TITLE")&&!q.contains(path.toUtf8()),"privacy projection");
        out["projectionBytes"]=q.size();out["omittedClips"]=compactProjection["omittedClips"];out["projectionRows"]=compactProjection["clipRowsIncluded"];
        const auto step=validation["steps"].toArray().first().toObject();auto after=nativeStep(d,step);
        out["next"]=timed([&]{return asynchronous([&]{check(checked(s->action(nextAction(d,journal())))["kind"]=="apply","index next");return QJsonObject{{"ok",true}};});});
        out["verify"]=timed([&]{return asynchronous([&]{check(checked(s->action(verifyAction(d,after,journal(),0)))["after_hash"]==step["after_hash"],"index proof");return QJsonObject{{"ok",true}};});});
        out["finalHash"]=validation["final_hash"];out["planHash"]=validation["plan_hash"];
    }
#endif
    else throw std::runtime_error("mode unsupported");
    return out;
}
#ifdef INDEX_SESSION_PILOT
QJsonObject nativeTransaction(int n,const QString&path){
    auto start=fixture(n,path),p=plan(start,3);const auto pid=start["id"].toString();const auto sourceHash=fileHash(path);
    Session s(start);auto v=checked(s.compile(p));const auto steps=v["steps"].toArray();
    auto targets=p["intent"].toObject()["target_ids"].toArray();
    auto protectedId=QString("clip-1");check(!targets.contains(protectedId),"untouched fixture");
    auto scope=checked(s.project({{"targets",QJsonArray{targets.first()}},{"protected",QJsonArray{protectedId}},{"neighbor_radius",1},{"include_target_caption",true}}));
    check(scope["omittedClips"].toInteger()>0&&!bytes(scope).contains("SYNTHETIC_UNRELATED_CAPTION_"),"unrelated protected caption leaked");
    auto unknown=checked(s.project({{"targets",QJsonArray{}},{"protected",QJsonArray{}},{"neighbor_radius",0},{"include_target_caption",false}}));
    check(unknown["scopeState"]=="needs_scope"&&unknown["clipRowsIncluded"]==0,"unknown scope falsely complete");
    check(!s.project({{"targets",QJsonArray{"missing"}},{"protected",QJsonArray{}},{"neighbor_radius",0},{"include_target_caption",false}})["ok"].toBool(),"unknown id resolved");
    auto wrongProject=start;wrongProject["id"]="big-fixture-B";
    check(!s.action(nextAction(wrongProject,journal()))["ok"].toBool(),"unrelated project accepted");
    auto sameRevisionAlter=patchRow(start,1,"text","human new caption");
    check(s.action(nextAction(sameRevisionAlter,journal()))["failure"]=="stale","whole-doc mutation ignored");
    QTemporaryDir root(QDir::tempPath()+"/antcut-large-test-XXXXXX");check(root.isValid(),"scratch");
    QJsonArray receipts,allPatches;QJsonObject current=start;
    auto commit=[&](Store&db,const QString&key,const QJsonObject&before,const QJsonObject&after,const QJsonObject&r,bool rollback){
        auto delta=Edit::diff(before,after);check(!delta.isEmpty(),"transaction delta");
        try{
            db.transaction([&]{
                check(db.get("documents",pid)==before&&!db.applied(key)&&db.get("typedIntentReceipts",key).isEmpty(),"CAS");
                check(fileHash(path)==sourceHash,"source changed");
                db.saveDocument(after);db.record(pid,"AI","synthetic indexed edit","round",delta);
                db.markApplied(key);db.markApplied("delta/"+pid+"/"+key);db.put("typedIntentReceipts",key,r);
                if(rollback)throw std::runtime_error("rollback sentinel");
            });
            check(!rollback,"rollback not thrown");
        }catch(const std::exception&e){if(!rollback||QString::fromUtf8(e.what())!="rollback sentinel")throw;}
        if(rollback)check(db.get("documents",pid)==before&&!db.applied(key)&&db.get("typedIntentReceipts",key).isEmpty(),"rollback failed");
        else{check(db.applied(key)&&db.applied("delta/"+pid+"/"+key)&&db.get("typedIntentReceipts",key)==r&&db.get("documents",pid)==after,"atomic receipt");allPatches.append(delta);}
    };
    {Store db(root.path());db.saveDocument(start);db.saveDocument(wrongProject);
        auto st=steps[0].toObject();auto after=nativeStep(current,st);auto r=checked(s.action(verifyAction(current,after,journal(receipts),0)));
        commit(db,"round/"+st["step_id"].toString(),current,after,r,true);commit(db,"round/"+st["step_id"].toString(),current,after,r,false);
        receipts.append(r);current=after;
        check(db.get("documents","big-fixture-B")==wrongProject,"cross project");
        // A cancelled or stale continuation cannot silently apply the next step.
        auto halted=checked(s.action(nextAction(current,journal(receipts),true)));check(halted["kind"]=="partial"&&halted["committed"]==1,"partial cancellation");
        auto altered=patchRow(current,1,"text","human correction");altered["revision"]=current["revision"].toInteger()+1;
        check(s.action(nextAction(altered,journal(receipts)))["failure"]=="stale","manual edit while model waiting");
    }
    // Simulate process reopen: discard volatile compiled plan, reconstruction
    // from exact immutable host params + receipt journal independently.
    Session resumed(start);auto resumeV=checked(resumed.compile(p));check(resumeV==v,"reopened plan identity");
    {Store db(root.path());auto st=steps[0].toObject();QJsonArray stored{db.get("typedIntentReceipts","round/"+st["step_id"].toString())};
        check(stored==receipts&&db.get("documents",pid)==current,"durable receipt");
        QJsonObject poison=journal(stored);poison["legacy_applied"]=QJsonArray{"old-unknown"};
        check(resumed.action(nextAction(current,poison))["failure"]=="uncertain_journal","unknown history accepted");
        for(int i=1;i<steps.size();++i){
            check(checked(resumed.action(nextAction(current,journal(receipts))))["index"]==i,"resume prefix");
            const auto step=steps[i].toObject();auto after=nativeStep(current,step);
            auto r=checked(resumed.action(verifyAction(current,after,journal(receipts),i)));
            commit(db,"round/"+step["step_id"].toString(),current,after,r,false);receipts.append(r);current=after;
        }
        check(checked(resumed.action(nextAction(current,journal(receipts))))["kind"]=="verified","not verified");
        check(TypedIntent::fingerprint(current)==v["final_hash"].toString(),"final full SHA");
        check(db.get("documents","big-fixture-B")==wrongProject,"other project changed");
        check(row(current,protectedId)==row(start,protectedId)&&current["assets"]==start["assets"],"outside scope");
        // Manual edit of one unrelated caption, then replay actual native
        // recorded patches backward/forward. Undo must not erase it.
        auto manual=patchRow(current,1,"text","人工后来修改 · 99 元");auto undo=manual;
        for(int i=allPatches.size()-1;i>=0;--i)check(Edit::replay(undo,allPatches[i].toArray(),true)==0,"undo conflict");
        check(row(undo,protectedId)["text"]=="人工后来修改 · 99 元","manual edit lost");
        check(row(undo,targets.first().toString())==row(start,targets.first().toString()),"target not undone");
        auto redo=undo;for(auto d:allPatches)check(Edit::replay(redo,d.toArray(),false)==0,"redo conflict");
        check(redo["clips"]==manual["clips"],"redo changed other rows");
        check(fileHash(path)==sourceHash,"source content altered");
    }
    Session stopped(start);stopped.stop();auto invalid=stopped.compile(p);check(invalid["failure"]=="cancelled","pre-cancel compile");
    resumed.stop();check(resumed.action(verifyAction(start,nativeStep(start,steps[0].toObject()),journal(),0))["failure"]=="cancelled","cancelled verify");
    auto dup=start;auto clips=dup["clips"].toArray();clips[clips.size()-1]=clips[0];dup["clips"]=clips;
    Session duplicate(dup);check(!duplicate.project({{"targets",QJsonArray{}},{"protected",QJsonArray{}},{"neighbor_radius",0},{"include_target_caption",false}})["ok"].toBool(),"duplicate id accepted");
    return {{"n",n},{"sourceHash",sourceHash},{"nativeStoreCommitted",receipts.size()},{"rollback",true},{"manualStale",true},{"sameRevisionMutation",true},{"crossProject",true},{"reopen",true},{"cancel",true},{"undoRedo",true},{"untargetedSourceAndCaptionPreserved",true},
      {"candidateHash",v["final_hash"]},{"projectionBytes",size(scope)}};
}
#endif
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    qputenv("ANTCUT_TYPED_INTENT_ENABLE","1");qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE","1");
    try{
        check(argc==5,"usage mode n k fixture");
        auto mode=QString::fromLocal8Bit(argv[1]);int n=QString(argv[2]).toInt(),k=QString(argv[3]).toInt();QString path=QString::fromLocal8Bit(argv[4]);
        check(n>=10&&n<=10001&&k>=1&&k<=121&&QFileInfo(path).isFile(),"fixture bounds");
        QJsonObject result;
#ifdef INDEX_SESSION_PILOT
        if(mode=="native")result=nativeTransaction(n,path);else
#endif
        result=benchmark(n,k,path,mode);
        struct rusage u{};getrusage(RUSAGE_SELF,&u);result["maxRSSRaw"]=qint64(u.ru_maxrss);result["rssUnit"]=QStringLiteral(
#ifdef __APPLE__
        "bytes"
#else
        "KiB"
#endif
        );
        result["cpuUserMs"]=u.ru_utime.tv_sec*1000.0+u.ru_utime.tv_usec/1000.0;result["cpuSysMs"]=u.ru_stime.tv_sec*1000.0+u.ru_stime.tv_usec/1000.0;
        std::cout<<bytes(result).constData()<<std::endl;return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<std::endl;return 1;}
}
