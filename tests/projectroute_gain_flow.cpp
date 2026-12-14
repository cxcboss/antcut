// Independent synthetic W9 route + visible locator + gain-basis fixture.
// Actual native Store/Studio/import, private loopback, native receipts/MP4.
// No external provider, user files, or held-out evaluation data.
#define main owner_locator_prior_main
#include "owner_locator_flow.cpp"
#undef main
#include "projectroute.h"

namespace {
QJsonObject latestTurn(Studio&s,Store&db,const QString&raw){
    QSet<QString> before;for(auto v:db.list("jobs"))before.insert(v.toObject()["id"].toString());
    need(s.send(raw),"owner send: "+raw);
    QJsonObject found;
    need(wait([&]{for(auto v:db.list("jobs")){
        const auto j=v.toObject();
        if(!before.contains(j["id"].toString())&&terminal(j)){found=j;return true;}
    }return false;}),"owner terminal: "+raw);
    return found;
}
QString makeMovie(const QTemporaryDir&tmp,const QString&name,const QString&color,int hz){
    const auto path=tmp.filePath(name);
#ifdef Q_OS_WIN
    const QString encoder="libopenh264";
#else
    const QString encoder="libx264";
#endif
    need(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i",
        "color="+color+":s=160x90:r=25:d=3","-f","lavfi","-i",
        QString("sine=frequency=%1:sample_rate=48000:duration=3").arg(hz),
        "-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-t","3",path})==0,"native synthetic source");
    return path;
}
void mutateRow(Store&db,const QString&pid,const QString&id,const QString&key,const QJsonValue&value){
    auto doc=db.get("documents",pid);auto clips=doc["clips"].toArray();int count=0;
    for(qsizetype i=0;i<clips.size();++i){auto r=clips.at(i).toObject();if(r["id"]==id){
        ++count;if(value.isUndefined())r.remove(key);else r[key]=value;clips.replace(i,r);
    }}
    need(count==1,"synthetic unique row mutation");doc["clips"]=clips;doc["revision"]=doc["revision"].toInteger()+1;
    db.saveDocument(doc);
}
void unchanged(Store&db,const QJsonObject&doc,const QJsonObject&job){
    const auto pid=doc["id"].toString(),jid=job["id"].toString();
    need(ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(doc)&&
        !db.hasRoundEdits(pid,jid),"wrong/ambiguous route wrote a native document");
}
void actual(){
    QTemporaryDir tmp;need(tmp.isValid(),"private synthetic W9 fixture");
    const auto source=makeMovie(tmp,"bell-original.mp4","blue",700);
    const auto peer=makeMovie(tmp,"chime-peer.mp4","green",1100);
    const auto originSource=makeMovie(tmp,"origin-private.mp4","red",400);
    const auto firstHash=digest(source),peerHash=digest(peer),originHash=digest(originSource);
    const auto state=tmp.filePath("state");
    MediaEngine media;Studio studio(state,&media);Store db(state);Endpoint endpoint;
    need(studio.saveConnection({{"id","route-loopback"},{"name","Private route loopback"},{"kind","api"},
        {"model","model-alpha"},{"vision",false},{"endpoint",endpoint.url()}}),"synthetic loopback");
    studio.newProject("霜桥记录");const auto target=studio.projectId();
    studio.setActiveConnectionId("local");
    studio.importUrls({QUrl::fromLocalFile(source),QUrl::fromLocalFile(peer)});
    need(wait([&]{return studio.timelineClips().size()==2&&!studio.busy();}),"target real media");
    auto b=db.get("documents",target);
    const auto named=row(b,0)["id"].toString(),other=row(b,1)["id"].toString();
    need(!named.isEmpty()&&!other.isEmpty()&&named!=other,"target native IDs");
    studio.perform("volume",{{"clipId",named},{"volume",.8}});
    mutateRow(db,target,named,"text","晨钟背景");mutateRow(db,target,other,"text","风铃备用");
    studio.openProject(target);
    const auto output=qEnvironmentVariable("ANTCUT_W9_ROUTE_OUTPUT");
    const auto beforeMp4=output.isEmpty()?tmp.filePath("before.mp4"):QDir(output).filePath("before.mp4");
    const auto afterMp4=output.isEmpty()?tmp.filePath("after.mp4"):QDir(output).filePath("after.mp4");
    exportActual(studio,beforeMp4);
    studio.setDraft("target's unsent draft");
    studio.newProject("海边序曲");const auto origin=studio.projectId();studio.setActiveConnectionId("route-loopback");
    studio.importUrls({QUrl::fromLocalFile(originSource)});
    need(wait([&]{return studio.timelineClips().size()==1&&!studio.busy();}),"origin real media");
    studio.newProject("樱花归档");const auto third=studio.projectId();const auto c=db.get("documents",third);
    studio.openProject(origin);
    const auto a=db.get("documents",origin);
    studio.setSelectedClipId(row(a,0)["id"].toString());media.seek(523);
    const auto initialPosts=endpoint.posts;
    const QString p1="回到《霜桥记录》，把里面名为「晨钟背景」的视频音量设为原始音量的35%，别动名为「风铃备用」的视频，项目《海边序曲》保持不变。";
    auto before=db.get("documents",target);
    auto j=latestTurn(studio,db,p1),after=db.get("documents",target);
    proof(db,j,before,after,volume(named,.35));
    need(studio.projectId()==target&&endpoint.posts==initialPosts&&db.get("documents",origin)==a&&db.get("documents",third)==c,
        "switch must bind B only and protect full A/C documents");
    const auto route=j["ownerProjectRoute"].toObject(),exact=j["scopeAtSend"].toObject()["exactLegacyPlan"].toObject();
    const auto owner=db.get("chat/"+target,j["messageId"].toString());
    need(owner["projectRouteRawText"]==p1&&owner["text"]==j["prompt"]&&route["rawHash"]==ProjectRoute::hash(p1)&&
        route["effectiveHash"]==ProjectRoute::hash(j["prompt"].toString())&&route["contextOperands"].toArray().size()==1&&
        exact["gainBasis"].toObject()["kind"]=="original_source_nominal"&&exact["gainBasis"].toObject()["currentGain"]==.8&&
        j["prompt"].toString().contains("别动名为「风铃备用」的视频")&&studio.draft()=="target's unsent draft",
        "raw route, exact nominal basis and peer hold must persist");
    exportActual(studio,afterMp4);
    const auto native=amplitudes(source,.5,{700}).first(),beforeAudio=amplitudes(beforeMp4,.5,{700}).first(),
        afterAudio=amplitudes(afterMp4,.5,{700}).first();
    need(native>.005&&std::abs(beforeAudio/native-.8)<.12&&std::abs(afterAudio/native-.35)<.10,
        "actual MP4 must use nominal-source 35%, not 35% of prior .8 gain");
    const auto peerBefore=amplitudes(beforeMp4,3.5,{1100}).first(),peerAfter=amplitudes(afterMp4,3.5,{1100}).first();
    need(peerBefore>.005&&std::abs(peerAfter/peerBefore-1)<.12,"protected peer PCM");
    std::cout<<"W9 actual PCM nominal source ratio="<<afterAudio/native<<" prior="<<beforeAudio/native<<" peer="<<peerAfter/peerBefore<<std::endl;

    // Alternate grammar and current multiplier: .35 * .5 = .175, not .5.
    studio.openProject(origin);before=db.get("documents",target);
    const QString p2="返回《霜桥记录》，在那里把名为「晨钟背景」的视频音量设为当前音量的50%，不要动《海边序曲》。";
    j=latestTurn(studio,db,p2);after=db.get("documents",target);proof(db,j,before,after,volume(named,.175));
    need(!j["scopeAtSend"].toObject()["exactLegacyPlan"].toObject().contains("gainBasis")&&endpoint.posts==initialPosts&&
        j["ownerProjectRoute"].toObject()["contextOperands"].toArray().size()==2,"current gain distinct and bare origin hold verified");
    // Possessive anaphora without 把: exact quoted visible label still required.
    studio.openProject(origin);before=db.get("documents",target);
    const QString p3="打开《霜桥记录》，里面的「晨钟背景」音量调为未经调整的原始音量的60%，《海边序曲》不要修改。";
    j=latestTurn(studio,db,p3);after=db.get("documents",target);proof(db,j,before,after,volume(named,.6));
    need(endpoint.posts==initialPosts&&j["ownerProjectRoute"].toObject()["contextOperands"].toArray().size()==2&&
        j["scopeAtSend"].toObject()["exactLegacyPlan"].toObject()["gainBasis"].toObject()["unitGain"]==1.,
        "absolute nominal .6 with independently resolved possessive label");

    // B selects a remote provider. Unsafe named/direct/third-project turns
    // must be local refusals before actual outbound request or native edit.
    studio.setActiveConnectionId("route-loopback");
    const auto reject=[&](const QString&raw){
        studio.openProject(origin);
        const auto aa=db.get("documents",origin),bb=db.get("documents",target),cc=db.get("documents",third);
        const auto count=endpoint.posts;
        const auto denied=latestTurn(studio,db,raw);
        need(denied["status"]!="completed"&&endpoint.posts==count,"unsafe route reached provider or completed: "+raw);
        unchanged(db,aa,denied);unchanged(db,bb,denied);unchanged(db,cc,denied);
    };
    reject("回到《霜桥记录》，在里面把名为「不存在录音」的视频音量设为原始音量的20%，项目《海边序曲》保持不变。");
    reject("回到《霜桥记录》，在项目《樱花归档》里把第一段视频静音，项目《海边序曲》别动。");
    reject("在里面把「晨钟背景」音量设为50%，回到《霜桥记录》，项目《海边序曲》别动。");
    reject("回到《霜桥记录》，把里面名为「晨钟背景」的视频音量设为原来音量的50%，项目《海边序曲》别动。");
    // Source audible gain is not original unity if actual mixing modifies it.
    mutateRow(db,target,named,"mixDb",-3);
    reject("回到《霜桥记录》，在那里把名为「晨钟背景」的视频音量设为原始音量的30%，项目《海边序曲》别动。");
    mutateRow(db,target,named,"mixDb",QJsonValue(QJsonValue::Undefined));
    mutateRow(db,target,other,"text","晨钟背景");
    reject("回到《霜桥记录》，在里面把名为「晨钟背景」的视频音量设为原始音量的32%，项目《海边序曲》别动。");
    mutateRow(db,target,other,"text","海边序曲");
    // Bare project-title hold collides with a visible target clip; no guessing.
    reject("回到《霜桥记录》，把里面名为「晨钟背景」的视频音量设为原始音量的31%，不要动《海边序曲》。");
    mutateRow(db,target,other,"text","风铃备用");
    need(digest(source)==firstHash&&digest(peer)==peerHash&&digest(originSource)==originHash,
        "original source bytes must never change");
    std::cout<<"W9 project route/gain native exact, original and current basis distinct, all ambiguous/refusal paths no POST/write"<<std::endl;
}
void syntax(){
    using S=ProjectRoute::State;
    const QJsonArray dir{QJsonObject{{"id","a"},{"name","海边序曲"}},QJsonObject{{"id","b"},{"name","霜桥记录"}},QJsonObject{{"id","c"},{"name","樱花归档"}}};
    auto check=[&](QString raw,S state,QString effective={}){
        const auto r=ProjectRoute::resolve(raw,"a",dir);
        need(r.state==state&&(effective.isEmpty()||r.effective==effective),"route syntax: "+raw+" -> "+r.effective);
        return r;
    };
    auto r=check("返回《霜桥记录》，在那里把名为「晨钟背景」的视频音量设为原始音量的35%，项目《海边序曲》不动。",S::Switch,
        "把名为「晨钟背景」的视频音量设为原始音量的35%");
    need(r.contextOperands.size()==1&&LegacyGrammar::parse(r.effective).valid&&LegacyGrammar::parse(r.effective).originalNominalGain,"source-basis native grammar");
    r=check("切回《霜桥记录》，在该项目里把第2段视频音量设为44%，项目《海边序曲》不动。",S::Switch,"把第2段视频音量设为44%");
    need(LegacyGrammar::parse(r.effective).valid,"old ordinal preserved with contextual wrapper");
    r=check("返回《霜桥记录》然后  在那里把第2段视频音量设为44%，项目《海边序曲》不动。",S::Switch,"把第2段视频音量设为44%");
    need(r.contextOperands.size()==1&&LegacyGrammar::parse(r.effective).valid,"navigation connector and whitespace retain exact contextual operand");
    check("返回《霜桥记录》，在那里把名为「晨钟背景」的视频音量设为30%，项目《樱花归档》不动。",S::Clarify);
    check("在里面把『晨钟背景』音量设为30%，返回《霜桥记录》，项目《海边序曲》不动。",S::Clarify);
    check("返回《霜桥记录》，在这里把所选片段静音，项目《海边序曲》不动。",S::Clarify);
    check("字幕写成“在那里把项目霜桥记录静音”。",S::Active);
    const auto current=LegacyGrammar::parse("把名为「晨钟背景」的视频音量设为当前音量的50%");
    need(current.valid&&!current.originalNominalGain&&current.gainMode==LegacyGrammar::GainMode::Scale,"old current gain");
    need(!LegacyGrammar::parse("把名为「晨钟背景」的视频音量设为之前音量的50%").valid,"ambiguous historical original gain");
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto f:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_TYPED_SESSION_ENABLE"})qputenv(f,"0");
    try{syntax();if(!app.arguments().contains("--syntax-only"))actual();return 0;}catch(const std::exception&e){std::cerr<<e.what()<<std::endl;return 1;}
}
