// Native differential/transactional SHADOW proof. This custom harness is not
// part of shipping Studio::send, never opens the real user's data or calls AI.
#include "studio.h"
#include "media/mediaengine.h"
#include "core/edits.h"
#include "core/store.h"
#include <QGuiApplication>
#include <QTemporaryDir>
#include <QProcess>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QThread>
#include <QFile>
#include <QDir>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QFileInfo>
#include <QUrl>
#include <iostream>
#include <stdexcept>
#include <functional>
#ifdef ANTCUT_TYPED_FFI
#include "antcut_intent_v1.h"
#include <memory>
#endif

static void ck(bool condition, const QString &message) {
    if (!condition) throw std::runtime_error(message.toStdString());
}
static QJsonDocument readJson(const QString &file) {
    QFile f(file);ck(f.open(QIODevice::ReadOnly),"unable to read fixture "+file);
    return QJsonDocument::fromJson(f.readAll());
}
static void writeJson(const QString &file,QJsonDocument doc) {
    QFile f(file);ck(f.open(QIODevice::NewOnly|QIODevice::WriteOnly),"would overwrite "+file);
    ck(f.write(doc.toJson())>0,"could not write evidence");
}
static void waitFor(const std::function<bool()> &predicate,int maxMs=60000) {
    QElapsedTimer t;t.start();
    while (!predicate() && t.elapsed()<maxMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents,10);QThread::msleep(4);
    }
    ck(predicate(),"native wait timeout");
}
static QString sha(const QString &file) {
    QFile f(file);ck(f.open(QIODevice::ReadOnly),"source not readable");
    QCryptographicHash hash(QCryptographicHash::Sha256);ck(hash.addData(&f),"hash fail");
    return QString::fromLatin1(hash.result().toHex());
}
static QJsonObject entity(const QJsonArray &a,QString id) {
    for (auto v:a) if(v.toObject()["id"].toString()==id) return v.toObject();
    throw std::runtime_error("missing stable entity");
}
static QJsonObject jsonCall(const QString &cli,QJsonDocument req,QStringList args={}) {
#ifdef ANTCUT_TYPED_FFI
    Q_UNUSED(cli);
    const auto request=req.toJson(QJsonDocument::Compact);
    std::unique_ptr<AntCutIntentReplyV1,decltype(&antcut_intent_reply_free_v1)> reply(
       antcut_intent_request_v1(reinterpret_cast<const uint8_t*>(request.constData()),size_t(request.size()),args.contains("--hash-document")),antcut_intent_reply_free_v1);
    ck(bool(reply),"Rust FFI internal error");
    size_t length=0;const auto ptr=antcut_intent_reply_bytes_v1(reply.get(),&length);
    ck(ptr&&length<=64*1024*1024,"invalid Rust FFI reply");
    const auto doc=QJsonDocument::fromJson(QByteArray(reinterpret_cast<const char*>(ptr),qsizetype(length)));
    ck(doc.object()["ok"].isBool(),"invalid Rust FFI schema");return doc.object();
#else
    QProcess p;p.start(cli,args);ck(p.waitForStarted(10000),"Rust helper did not start");
    const auto body=req.toJson(QJsonDocument::Compact);
    ck(p.write(body)==body.size(),"write helper stdin");p.closeWriteChannel();
    ck(p.waitForFinished(30000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,"Rust helper failed");
    auto out=QJsonDocument::fromJson(p.readAllStandardOutput()).object();
    ck(out["ok"].isBool(),"invalid helper reply: "+QString::fromUtf8(p.readAllStandardError()));return out;
#endif
}
static QJsonValue result(const QJsonObject &reply) {
    ck(reply["ok"].toBool(),"Rust rejected: "+QString::fromUtf8(QJsonDocument(reply).toJson(QJsonDocument::Compact)));return reply["result"];
}
static QString fingerprint(const QString &cli,const QJsonObject &doc) {
    return result(jsonCall(cli,QJsonDocument(doc),{"--hash-document"})).toString();
}
static QJsonValue rebind(const QJsonValue &v,const QHash<QString,QString> &map) {
    if (v.isString()) {const auto s=v.toString();return map.contains(s)?QJsonValue(map[s]):v;}
    if(v.isArray()){QJsonArray a;for(auto e:v.toArray())a.append(rebind(e,map));return a;}
    if(v.isObject()){auto o=v.toObject();QJsonObject a;for(auto it=o.begin();it!=o.end();++it)a[it.key()]=rebind(it.value(),map);return a;}
    return v;
}
static QJsonObject clipFields(QString id,QJsonObject fields){return {{"kind","clip_fields"},{"clip_id",id},{"fields",fields}};}
static QJsonObject lane(const QJsonObject &clip){return {{"track",clip["track"]},{"lane",clip["videoLane"].toString()}};}
static void uniqueAppend(QJsonArray &a,QJsonValue v){if(!a.contains(v))a.append(v);}
struct OwnerPlan {
    QString cli;
    QJsonObject base,guard,intent;
    QJsonObject request(QJsonObject action) const {
        return jsonCall(cli,QJsonDocument(QJsonObject{{"document",base},{"guard",guard},{"intent",intent},{"action",action}}));
    }
    QJsonObject journal(Store &store) const {
        auto j=store.get("typedIntentJournal",turn());
        if(j.isEmpty())j={{"verified",QJsonArray{}},{"legacy_applied",QJsonArray{}},{"artifact",QJsonValue::Null}};
        QJsonArray legacy;
        for(int i=0;i<intent["commands"].toArray().size();++i){
            const auto step=turn()+"/"+QString::number(i+1);
            bool hasReceipt=false;
            for(auto v:j["verified"].toArray())if(v.toObject()["step_id"]==step)hasReceipt=true;
            if(!hasReceipt&&store.applied(base["id"].toString()+"/"+step))legacy.append(step);
        }
        j["legacy_applied"]=legacy;
        return j;
    }
    QString turn() const {return guard["binding"].toObject()["turn_id"].toString();}
};
static OwnerPlan bind(QString cli,QJsonObject d,QString prompt,QJsonArray targets,QJsonArray ops,QJsonArray required,QJsonArray commands,QString kind="edit",
                      QJsonObject evidence={},QJsonArray sourceSpans={},QJsonObject protectedFields={}) {
    const auto turn=newId(),id=d["id"].toString();
    QJsonObject binding{{"project_id",id},{"revision",d["revision"]},{"turn_id",turn}};
    QJsonArray clips,assets,lanes,protectedIds;
    for(auto v:d["clips"].toArray()){
        const auto c=v.toObject();const auto cid=c["id"];
        if(!targets.contains(cid)){protectedIds.append(cid);continue;}
        uniqueAppend(clips,cid);uniqueAppend(lanes,lane(c));
        auto asset=c["assetId"].toString();if(!asset.isEmpty())uniqueAppend(assets,asset);
    }
    ck(clips.size()==targets.size(),"fixture refers to nonexistent target");
    QJsonObject preserve{{"clips",protectedIds},{"fields",protectedFields},{"project_fields",QJsonArray{}},{"lanes",QJsonArray{}},{"source_spans",sourceSpans}};
    QJsonObject ticket{{"ticket_id",newId()},{"format","mp4"}};
    const bool exportRequested=kind=="export"||kind=="edit_and_export";
    const auto selected=d["clips"].toArray().isEmpty()?QJsonArray{}:QJsonArray{d["clips"].toArray().first().toObject()["id"]};
    QJsonObject guard{{"schema_version",1},{"binding",binding},{"snapshot_hash",fingerprint(cli,d)},{"authorized_kind",kind},
        {"selected_ids",selected},{"playhead_ms",0},{"allowed_clips",clips},{"allowed_assets",assets},{"allowed_lanes",lanes},{"allowed_ops",ops},
        {"preserve",preserve},{"required_conditions",required},{"caption_evidence",evidence},{"allow_proven_noop",false},
        {"export",exportRequested?QJsonValue(ticket):QJsonValue::Null}};
    QJsonObject intent{{"schema_version",1},{"binding",binding},{"kind",kind},{"objective",prompt},{"target_ids",targets},{"commands",commands},
        {"postconditions",required},{"export_ticket_id",exportRequested?QJsonValue(ticket["ticket_id"]):QJsonValue(QJsonValue::Null)},{"clarification",QJsonValue::Null}};
    return {cli,d,guard,intent};
}
static QJsonObject persisted(const OwnerPlan &p,Store &store){
    return store.get("documents",p.base["id"].toString());
}
static QJsonObject decision(const OwnerPlan &p,Store &store,QJsonObject journal,bool cancelled=false){
    return result(p.request({{"kind","next"},{"actual",persisted(p,store)},{"journal",journal},{"cancelled",cancelled}})).toObject();
}
static QJsonObject execute(const OwnerPlan &p,Store &store,int limit=120) {
    auto validation=result(p.request({{"kind","validate"}})).toObject();
    auto steps=validation["steps"].toArray();
    int performed=0;
    for (auto stepEntry:steps) {
        // Derive from durable journal even after independent Store reopen.
        const int n=p.journal(store)["verified"].toArray().size();
        if(performed>=limit||n>=steps.size())break;
        const auto current=decision(p,store,p.journal(store));
        ck(current["kind"]=="apply"&&current["index"].toInt()==n,"unexpected resume decision");
        auto step=steps[n].toObject(),cmd=step["native_command"].toObject();
        auto before=persisted(p,store),after=before;
        auto label=Edit::applyTimelineAction(after,cmd["type"].toString(),cmd);
        if(label.isEmpty())label=Edit::apply(after,cmd["type"].toString(),cmd);else Edit::updateFrameRate(after);
        const auto patch=Edit::diff(before,after);
        ck(!patch.isEmpty(),"validated edit had no native delta");
        after["revision"]=before["revision"].toInteger()+1;after["updatedAt"]=nowISO();
        const auto prior=p.journal(store);
        // Native independently simulated after-state must match Rust before writing.
        const auto verified=p.request({{"kind","verify_step"},{"before",before},{"after",after},{"journal",prior},{"index",n}});
        if(!verified["ok"].toBool()){
          const auto debug=qEnvironmentVariable("ANTCUT_TYPED_PROOF_DEBUG");
          if(!debug.isEmpty())writeJson(debug,QJsonDocument(QJsonObject{{"before",before},{"actual",after},{"expectedFinal",validation["planned_document"]},{"step",step},{"prompt",p.intent["objective"]},{"failure",verified["failure"]}}));
        }
        const auto receipt=result(verified).toObject();
        const auto key=before["id"].toString()+"/"+step["step_id"].toString();
        store.transaction([&] {
            ck(persisted(p,store)==before,"CAS failed: project changed");
            ck(!store.applied(key),"step already applied");
            store.saveDocument(after);
            store.record(before["id"].toString(),"AI",label,p.turn(),patch);
            store.markApplied(key);
            auto j=prior;auto list=j["verified"].toArray();list.append(receipt);j["verified"]=list;
            store.put("typedIntentJournal",p.turn(),j);
        });
        ck(persisted(p,store)==after&&store.applied(key),"lost real SQLite transaction");
        ++performed;
    }
    return validation;
}
static QJsonObject newCopy(QJsonObject imported,QString name,Store &db) {
    imported["id"]=newId();imported["name"]=name;imported["revision"]=0;imported["formatManual"]=true;imported["fpsAutomatic"]=false;
    // Deterministic fixture presentation, independent of first imported clip.
    imported["width"]=480;imported["height"]=270;imported["fps"]=24;
    db.saveDocument(imported);return db.get("documents",imported["id"].toString());
}
static QString idForAssetFile(const QJsonObject &doc,const QString &name) {
    QString asset;
    for(auto v:doc["assets"].toArray()) {
        auto a=v.toObject();
        if(QFileInfo(a["path"].toString()).fileName()==name||QFileInfo(a["name"].toString()).fileName()==name){asset=a["id"].toString();break;}
    }
    ck(!asset.isEmpty(),"source asset not found: "+name);
    for(auto v:doc["clips"].toArray()) {
        auto c=v.toObject();
        if(c["track"]=="video"&&c["assetId"].toString()==asset)return c["id"].toString();
    }
    throw std::runtime_error("no native clip for source");
}
static QJsonObject exportCheck(MediaEngine &media,Store &db,const OwnerPlan &p,const QString &output) {
    ck(decision(p,db,p.journal(db))["kind"]=="export","export authorization not ready");
    auto doc=persisted(p,db);
    ck(!QFileInfo::exists(output),"cannot overwrite export");
    bool done=false;QString error;
    auto conn=QObject::connect(&media,&MediaEngine::exportFinished,[&](QString actual,QString e){if(actual==output){done=true;error=e;}});
    media.exportProject(doc,output);waitFor([&]{return done;},180000);QObject::disconnect(conn);
    ck(error.isEmpty()&&QFileInfo(output).size()>0,"native export failed: "+error);
    QProcess decode;decode.start("ffmpeg",{"-nostdin","-v","error","-threads","1","-i",output,"-map","0:v:0","-map","0:a:0","-f","null","-"});
    ck(decode.waitForFinished(120000)&&decode.exitStatus()==QProcess::NormalExit&&decode.exitCode()==0,"independent media decode failed");
    auto evidence=QJsonObject{{"project_id",doc["id"]},{"revision",doc["revision"]},{"document_hash",fingerprint(p.cli,doc)},
        {"ticket_id",p.intent["export_ticket_id"]},{"format","mp4"},{"bytes",QFileInfo(output).size()},
        {"plan_hash",result(p.request({{"kind","validate"}})).toObject()["plan_hash"]},
        {"duration_ms",MediaEngine::probe(output)["durationMs"]},{"sha256",sha(output)},{"decoded_ok",true}};
    const auto confirmed=result(p.request({{"kind","confirm_export"},{"actual",doc},{"journal",p.journal(db)},{"artifact",evidence}})).toObject();
    ck(confirmed["kind"]=="verified","artifact not verified");
    auto j=p.journal(db);j["artifact"]=evidence;db.put("typedIntentJournal",p.turn(),j);
    ck(decision(p,db,j)["kind"]=="verified","repeat would export twice");
    return evidence;
}
int main(int argc,char **argv) {
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    const auto ar=app.arguments();if(ar.size()!=9){std::cerr<<"typed_native CLI COMPLEX_CASES STORY_DIR BLIND_STORE_PLAN BLIND_STORE_SNAPSHOT BLIND_CRAFT_PLAN BLIND_CRAFT_SNAPSHOT OUT_DIR\n";return 2;}
    try {
        const auto cli=ar[1];QDir sources(ar[3]),out(ar[8]);ck(out.exists(),"output directory missing");
        QStringList allHashes;QStringList allPaths;
        const auto truth=readJson(sources.filePath("truth.json")).object()["families"].toObject();
        QTemporaryDir tmp;ck(tmp.isValid(),"scratch db unavailable");
        MediaEngine media;Studio studio(tmp.path(),&media);Store db(tmp.path());
        auto importFamily=[&](QString family){
            studio.newProject("isolated typed intent source "+family);
            QVariantList paths;
            const auto def=truth[family].toObject()["assets"].toObject();
            QStringList keys=def.keys();
            for(auto name:keys){const auto path=sources.filePath(family+"/"+def[name].toObject()["file"].toString());
                paths.append(QUrl::fromLocalFile(path));allPaths.append(path);allHashes.append(sha(path));}
            studio.importUrls(paths);waitFor([&]{return studio.timelineClips().size()==paths.size();});
            auto d=db.get("documents",studio.project()["id"].toString());ck(d["clips"].toArray().size()==paths.size(),"native import incomplete");
            return d;
        };
        auto imported=importFamily("store");
        const QString untouchedId=imported["id"].toString();
        const auto untouchedFingerprint=fingerprint(cli,imported);
        QJsonObject templateDoc=imported;
        auto rawClips=imported["clips"].toArray();QJsonArray normalized;
        for(int i=0;i<4;++i){auto c=rawClips[i].toObject();c["startMs"]=i*2000;c["durationMs"]=2000;c["inMs"]=0;normalized.append(c);}
        templateDoc["clips"]=normalized;
        QJsonArray cases;int positive=0,clarify=0,comparisons=0;
        for(auto v:readJson(ar[2]).array()){
            auto c=v.toObject();
            auto d=newCopy(templateDoc,c["prompt"].toString(),db);QHash<QString,QString> aliases;
            for(int i=0;i<4;++i) aliases[QString("s%1").arg(i+1)]=d["clips"].toArray()[i].toObject()["id"].toString();
            auto p=bind(cli,d,c["prompt"].toString(),rebind(c["targets"],aliases).toArray(),c["ops"].toArray(),
                rebind(c["required"],aliases).toArray(),rebind(c["commands"],aliases).toArray());
            if(c["result"]=="clarify"){
                p.intent["kind"]="clarify";p.intent["clarification"]="请确认区间或对象";
                const auto done=decision(p,db,p.journal(db));
                ck(done["kind"]=="needs_clarification"&&persisted(p,db)==d,"unsafe clarification");++clarify;
            }else{
                const auto val=execute(p,db);
                ck(decision(p,db,p.journal(db))["kind"]=="verified","not verified");
                ck(fingerprint(cli,persisted(p,db))==val["final_hash"].toString(),"inexact native after-state");
                ++positive;comparisons+=val["steps"].toArray().size();
            }
            ck(fingerprint(cli,db.get("documents",untouchedId))==untouchedFingerprint,"cross-project contamination");
            cases.append(QJsonObject{{"prompt",c["prompt"]},{"result",c["result"]},{"native_equal",true}});
        }
        // A genuine two-step partial edit, receipt-driven retry across Store
        // reopen, and a stale manual edit that cannot be auto-overwritten.
        auto multi=newCopy(templateDoc,"real prefix and retry",db);
        const auto m1=multi["clips"].toArray()[1].toObject()["id"].toString(),m2=multi["clips"].toArray()[2].toObject()["id"].toString();
        auto prefix=bind(cli,multi,"第二段静音，第三段保留1.2秒，不要修改其他片段",{m1,m2},{"volume","trim"},
            {clipFields(m1,{{"volume",0}}),clipFields(m2,{{"inMs",0},{"durationMs",1200}})},
            {QJsonObject{{"op","volume"},{"clip_id",m1},{"gain",0}},QJsonObject{{"op","trim"},{"clip_id",m2},{"in_ms",0},{"duration_ms",1200}}});
        execute(prefix,db,1);
        ck(decision(prefix,db,prefix.journal(db),true)["kind"]=="partial","partial cancel false success");
        {Store reopen(tmp.path());
         ck(decision(prefix,reopen,prefix.journal(reopen))["kind"]=="apply","durable prefix not resumable");
         execute(prefix,reopen);
         ck(decision(prefix,reopen,prefix.journal(reopen))["kind"]=="verified","durable retry incomplete");}
        comparisons+=2;
        auto old=newCopy(templateDoc,"historical ambiguous applied flag",db);
        const auto oid=old["clips"].toArray()[1].toObject()["id"].toString();
        auto legacy=bind(cli,old,"第二段静音",{oid},{"volume"},{clipFields(oid,{{"volume",0}})},
            {QJsonObject{{"op","volume"},{"clip_id",oid},{"gain",0}}});
        db.markApplied(old["id"].toString()+"/"+legacy.turn()+"/1");
        auto blocked=legacy.request({{"kind","next"},{"actual",old},{"journal",legacy.journal(db)},{"cancelled",false}});
        ck(!blocked["ok"].toBool()&&blocked["failure"]=="uncertain_journal"&&persisted(legacy,db)==old,"legacy receipt was rerun");
        // Actual Studio manual edit supersedes a pending typed plan.
        auto stale=newCopy(templateDoc,"real user adjustment",db);
        const auto staleId=stale["id"].toString(),target=stale["clips"].toArray()[2].toObject()["id"].toString(),human=stale["clips"].toArray()[0].toObject()["id"].toString();
        auto replay=bind(cli,stale,"第三段裁成一秒",{target},{"trim"},{clipFields(target,{{"durationMs",1000}})},
            {QJsonObject{{"op","trim"},{"clip_id",target},{"in_ms",0},{"duration_ms",1000}}});
        result(replay.request({{"kind","validate"}})); studio.openProject(staleId);
        studio.perform("volume",{{"clipId",human},{"volume",0.6}});
        ck(db.get("documents",staleId)["revision"].toInteger()==stale["revision"].toInteger()+1,"manual actual revision failed");
        const auto rejected=replay.request({{"kind","next"},{"actual",db.get("documents",staleId)},{"journal",replay.journal(db)},{"cancelled",false}});
        ck(!rejected["ok"].toBool()&&rejected["failure"]=="stale","late plan was allowed");

        auto audioSetup=newCopy(templateDoc,"real multitrack",db);
        const auto soundA=audioSetup["clips"].toArray()[0].toObject()["id"].toString();
        const auto soundB=audioSetup["clips"].toArray()[1].toObject()["id"].toString();
        Edit::apply(audioSetup,"detachAudio",{{"clipId",soundA}});
        Edit::apply(audioSetup,"detachAudio",{{"clipId",soundB}});
        db.saveDocument(audioSetup);
        QJsonArray audioTargets,audioConditions;
        for(auto v:audioSetup["clips"].toArray()){
            auto c=v.toObject();if(c["track"]=="audio"){audioTargets.append(c["id"]);audioConditions.append(clipFields(c["id"].toString(),{{"disabled",true}}));}
        }
        ck(audioTargets.size()==2,"real separated audio setup");
        auto audioPlan=bind(cli,audioSetup,"只隐藏独立音频轨，两段画面和时间位置都不动",audioTargets,{"track_enabled"},audioConditions,
           {QJsonObject{{"op","track_enabled"},{"lane",QJsonObject{{"track","audio"},{"lane",""}}},{"enabled",false}}});
        execute(audioPlan,db);ck(decision(audioPlan,db,audioPlan.journal(db))["kind"]=="verified","real audio scope failed");++comparisons;

        // Pull the prior independently authored, blind editing plan from
        // frozen opaque source references, not a newly invented golden result.
        auto story=[&](QString family,QJsonObject storyImported,QString planPath,QString snapshotPath,QString focus,QString initialCaption){
        const auto blind=readJson(planPath).object();const auto snapshot=readJson(snapshotPath).object();
        QHash<QString,QString> actualForAlias;QJsonArray snapshot2;
        for(auto v:snapshot["assets"].toArray()){
            auto a=v.toObject();const auto clipId=idForAssetFile(storyImported,a["file"].toString());actualForAlias[a["assetId"].toString()]=clipId;
            a["assetId"]=entity(storyImported["clips"].toArray(),clipId)["assetId"];snapshot2.append(a);
        }
        auto montage=newCopy(storyImported,"independent "+family+" narrative",db);QJsonArray targets,segs,order,required,retained,assemblyNative;
        const auto sourcesDef=truth[family].toObject()["assets"].toObject();
        for(auto v:montage["clips"].toArray())targets.append(v.toObject()["id"]);
        const auto nativeOriginal=blind["initial_plan"].toArray().first().toObject();
        for(auto v:nativeOriginal["segments"].toArray()){
            auto s=v.toObject();const auto clipId=actualForAlias[s["assetId"].toString()];const auto clip=entity(montage["clips"].toArray(),clipId);
            QJsonObject seg{{"clip_id",clipId},{"asset_id",clip["assetId"]},{"in_ms",s["inMs"]},{"duration_ms",s["durationMs"]}};
            segs.append(seg);order.append(clipId);s["assetId"]=clip["assetId"];assemblyNative.append(s);
        }
        // Independently check same required source SEMANTICS, exact factual
        // content, no decoys and continuity before native application.
        QString factClip=idForAssetFile(montage,sourcesDef[focus].toObject()["file"].toString());
        QJsonArray expectedIds;for(auto v:truth[family].toObject()["required"].toArray()){const QString id=idForAssetFile(montage,sourcesDef[v.toString()].toObject()["file"].toString());expectedIds.append(id);}
        for(auto id:expectedIds)ck(order.contains(id)&&order.size()==expectedIds.size(),"blind plan missing expected content");
        if(family=="craft")ck(order==expectedIds,"causal order wrong");
        const auto fact=entity(montage["clips"].toArray(),factClip);
        const auto timing=sourcesDef[focus].toObject();
        QJsonObject factSpan{{"clip_id",factClip},{"asset_id",fact["assetId"]},{"in_ms",timing["spoken_from_ms"]},{"out_ms",timing["spoken_to_ms"]}};
        retained.append(factSpan);
        required.append(QJsonObject{{"kind","film_duration"},{"min_ms",20000},{"max_ms",20000}});
        required.append(QJsonObject{{"kind","primary_order"},{"clip_ids",order}});required.append(QJsonObject{{"kind","primary_continuous"}});
        auto roughPlan=bind(cli,montage,truth[family].toObject()["prompt"].toString()+"，并导出",targets,{"assemble_primary"},required,
            {QJsonObject{{"op","assemble_primary"},{"segments",segs}}},"edit_and_export",{},retained);
        execute(roughPlan,db);++comparisons;
        const auto roughFile=out.filePath(family+"-rough.mp4");
        auto roughEvidence=exportCheck(media,db,roughPlan,roughFile);
        // User manually adds an incorrect ASR-like caption in actual Studio.
        // This is not a real ASR failure; deliberately authored correction fixture.
        const auto followup=blind["followup_plan"].toArray().first().toObject();
        const auto mid=montage["id"].toString();studio.openProject(mid);
        studio.perform("subtitle",{{"text",initialCaption},{"startMs",followup["startMs"].toInt()},{"durationMs",followup["durationMs"].toInt()}});
        auto beforeCorrection=db.get("documents",mid);
        const auto captions=beforeCorrection["clips"].toArray();auto caption=captions.last().toObject();
        ck(caption["track"]=="subtitle"&&caption["text"]==initialCaption,"native manual caption is missing");
        const QString captionId=caption["id"].toString();
        QJsonObject factEvidence{{captionId,QJsonObject{{"exact_text",followup["text"]},{"provenance",QJsonObject{{"origin","verified_source"},{"source",factSpan},{"sha256",sha(sources.filePath(family+"/"+timing["file"].toString()))}}}}}};
        QJsonObject protectFields{{captionId,QJsonArray{"startMs","durationMs","inMs","color","outlineColor","outlineWidth"}}};
        auto corrected=bind(cli,beforeCorrection,"只把指定字幕改为「"+followup["text"].toString()+"」，其它都不动，并导出",{captionId},{"caption_text"},
          {clipFields(captionId,{{"text",followup["text"]},{"startMs",caption["startMs"]},{"durationMs",caption["durationMs"]}})},
          {QJsonObject{{"op","caption_text"},{"clip_id",captionId},{"text",followup["text"]}}},"edit_and_export",factEvidence,retained,protectFields);
        auto uncertain=corrected;auto ce=uncertain.guard["caption_evidence"].toObject();
        auto rec=ce[captionId].toObject();rec["provenance"]=QJsonObject{{"origin","unverified_asr"}};ce[captionId]=rec;uncertain.guard["caption_evidence"]=ce;
        const auto uncertainReply=uncertain.request({{"kind","validate"}});
        ck(!uncertainReply["ok"].toBool()&&uncertainReply["failure"]=="unverified_fact","ASR guess was accepted");
        execute(corrected,db);++comparisons;
        const auto capFile=out.filePath(family+"-captioned.mp4");auto capEvidence=exportCheck(media,db,corrected,capFile);
        const auto current=db.get("documents",mid);
        // The application itself opens the portable persisted JSON, edits and
        // undoes the typed bridge's real native history entry on synthetic data.
        { MediaEngine second;Studio reopen(tmp.path(),&second);reopen.openProject(mid);
          ck(QJsonArray::fromVariantList(reopen.timelineClips())==current["clips"].toArray(),"typed document not reopenable");
          reopen.undo();ck(entity(db.get("documents",mid)["clips"].toArray(),captionId)["text"]==initialCaption,"undo did not respect prior human caption");
          reopen.redo();ck(entity(db.get("documents",mid)["clips"].toArray(),captionId)["text"]==followup["text"],"redo lost typed change");
        }
        writeJson(out.filePath(family+"-snapshot.json"),QJsonDocument(QJsonObject{{"assets",snapshot2}}));
        writeJson(out.filePath(family+"-report.json"),QJsonDocument(QJsonObject{{"family",family},{"exports",QJsonArray{family+"-rough.mp4",family+"-captioned.mp4"}},
            {"subtitle_start_ms",followup["startMs"]},{"subtitle_length_ms",followup["durationMs"]},{"subtitle",followup["text"]},
            {"initial_commands",QJsonArray{QJsonObject{{"type","assembleVideo"},{"segments",assemblyNative}}}},
            {"rough_artifact",roughEvidence},{"captioned_artifact",capEvidence},{"native_transaction",true}}));
        };
        story("store",imported,ar[4],ar[5],"fact","实际售价 28 元");
        auto craftImported=importFamily("craft");
        story("craft",craftImported,ar[6],ar[7],"detail","第2步：打开三角，整理翅膀");
        for(int i=0;i<allPaths.size();++i)ck(sha(allPaths[i])==allHashes[i],"source file was modified");
        writeJson(out.filePath("native-summary.json"),QJsonDocument(QJsonObject{{"native_exact_step_comparisons",comparisons},{"compound_language_positive",positive},
            {"clarified",clarify},{"source_files_unchanged",allPaths.size()},{"native_exports",4},{"native_multitrack",true},{"cross_project_unchanged",true},
            {"true_partial_and_receipt_resume",true},{"old_applied_without_receipt_blocked",true},{"stale_after_actual_user_edit_rejected",true},{"unverified_fact_rejected",true},
            {"cold_reopen_undo_redo",true},{"cases",cases},{"native_core","2ad8b70edc55470b522445a09c99afc173f83747"},
            {"scope","isolated custom host bridge using actual native Store/Edit/Studio/renderer; correct plans offline fixtures; not shipping planner integration"}}));
        std::cout<<"Native typed replay passed: "<<positive<<" edits, "<<clarify<<" clarification, "<<comparisons<<" exact steps; 4 actual exports\n";
        return 0;
    }catch(const std::exception &e){std::cerr<<e.what()<<"\n";return 1;}
}
