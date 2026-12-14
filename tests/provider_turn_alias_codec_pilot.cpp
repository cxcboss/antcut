// Independent synthetic schema/identity fixture. No provider, media, Store
// writes or actual native command execution; these belong to later host gates.
#include "providerturnaliascodec.h"
#include "providergenericaliaspilot.h"
#include <QDebug>
#include <cstdlib>
namespace A=ProviderTurnAliasCodec;
namespace {
int assertions=0;
void check(bool ok,const char*why){++assertions;if(!ok){qCritical()<<why;std::exit(1);}}
QByteArray raw(const QJsonObject&o){return QJsonDocument(o).toJson(QJsonDocument::Compact);}
QJsonObject assetRow(QString id,QString kind,QString name,QString path){
    return {{"id",id},{"kind",kind},{"name",name},{"path",path},{"durationMs",6000},{"contentId",QString(64,'a')}};
}
QJsonObject span(qint64 start,qint64 end){return {{"startMs",start},{"endMs",end}};}
QJsonObject answer(const A::Codec&c,QJsonArray commands){
    return {{"version",1},{"dispatch",c.providerPayload().value("dispatch")},{"reply","候选操作"},
        {"commands",commands},{"planSummary","保留用户叙事"}};
}
}
int main(){
    const QString pid="native-project-private",clip="native-clip-visual",voice="native-clip-voice",
        caption="native-clip-caption",asset="private-asset-video",audio="private-asset-audio",lane="private-lane-overlay",
        peer="private-ungranted-peer",pair="private-pair-link",mark="private-marker-id",exp="private-export-id",guide="private-guide-id",
        style="private-caption-style",voicePreset="private-voice-preset";
    QJsonObject d=Edit::newDocument("private project title");
    d["id"]=pid;d["revision"]=5;
    d["assets"]=QJsonArray{assetRow(asset,"video","海景片段","/fixture/media/sea.mov"),
        assetRow(audio,"audio","旁白素材","/fixture/media/narration.wav"),assetRow(peer,"video","hidden peer label","/fixture/media/hidden-peer.mov")};
    const QJsonObject v{{"id",clip},{"assetId",asset},{"track","video"},{"videoLane",lane},{"startMs",0},{"inMs",1000},{"durationMs",3000},
        {"volume",.8}};
    const QJsonObject a{{"id",voice},{"assetId",audio},{"track","voice"},{"startMs",0},{"durationMs",3000},{"pairId",pair},{"voicePreset",voicePreset}};
    const QJsonObject s{{"id",caption},{"track","subtitle"},{"startMs",250},{"durationMs",1000},{"text","真实字幕"},
        {"paragraphVoiceId",voice},{"pairId",pair},{"captionStyleId",style}};
    d["clips"]=QJsonArray{v,a,s};
    d["markers"]=QJsonArray{QJsonObject{{"id",mark},{"atMs",500},{"label","切点"}}};
    d["exportSegments"]=QJsonArray{QJsonObject{{"id",exp},{"name","片段输出"},{"startMs",0},{"endMs",2000}}};
    auto pv=v,pa=a,ps=s;pv["editRef"]="C1";pa["editRef"]="C2";ps["editRef"]="C3";
    QJsonObject projection{{"id",pid},{"revision",5},{"clips",QJsonArray{pv,pa,ps}},
        {"assets",QJsonArray{QJsonObject{{"id",asset},{"editRef","A1"},{"kind","video"},{"name","海景片段"},{"durationMs",6000}},
                            QJsonObject{{"id",audio},{"editRef","A2"},{"kind","audio"},{"durationMs",6000}}}},
        {"markers",d.value("markers")},{"exportSegments",d.value("exportSegments")},{"workRange",span(0,3000)}};
    const QJsonObject request{{"prompt","调整 C1 的音量，保留旁白与真实字幕"},{"project",projection},
        {"selectedClipId",clip},{"selectedClipIds",QJsonArray{clip,caption}},{"requiresTimelineEdit",true},
        {"executionMode","plan"},{"analysis",QJsonArray{QJsonObject{{"assetId",asset},{"sourceRanges",QJsonArray{span(1000,4000)}},
            {"analysis",QJsonObject{{"segments",QJsonArray{QJsonObject{{"startMs",1000},{"endMs",2000},{"sampleMs",1500},{"description","海面"}}}}}}}}},
        {"sourceVoiceReference",QJsonObject{{"assetId",audio},{"startMs",0},{"endMs",3000}}},
        {"editingTargets",QJsonObject{{"sourceOrder",QJsonArray{asset,audio}},{"minimumPictureMs",3000}}},
        {"remainingCommands",QJsonArray{QJsonObject{{"type","trim"},{"clipId",clip},{"inMs",1500},{"durationMs",2000}}}},
        {"guidance",QJsonArray{QJsonObject{{"id",guide},{"text","保留字幕"},{"selectedClipId",caption}}}},
        {"verifiedSteps",QJsonArray{QJsonObject{{"clipId",voice},{"index",0},{"command",QJsonObject{{"type","volume"},{"clipId",voice},{"volume",1}}}}}}};
    A::Binding binding{pid,"native-user-turn","native-job-owner",ScopeEvidence::snapshotHash(d),5,0};
    auto live=std::optional<A::Binding>(binding);
    auto freeze=[&](const QJsonObject&payload){return A::Codec::freeze(payload,d,binding,[&]{return live;});};
    auto codec=freeze(request);check(codec.ready(),"authorized synthetic generic projection");
    auto wire=codec.providerPayload();const auto bytes=raw(wire);
    for(const auto&privateValue:{pid,clip,voice,caption,asset,audio,lane,peer,pair,mark,exp,guide,
        style,voicePreset,binding.owner,binding.job,binding.snapshot,QString("hidden peer label"),QString("hidden-peer.mov")})
        check(!bytes.contains(privateValue.toUtf8()),"stable native identity and omitted peer hidden");
    const auto p=wire.value("project").toObject();const auto clips=p.value("clips").toArray(),assets=p.value("assets").toArray();
    const auto pc=clips.at(0).toObject(),vo=clips.at(1).toObject(),sc=clips.at(2).toObject();
    const auto cid=pc.value("id").toString(),vid=vo.value("id").toString(),sid=sc.value("id").toString(),
        aid=assets.at(0).toObject().value("id").toString(),audioAlias=assets.at(1).toObject().value("id").toString(),
        laneAlias=pc.value("videoLane").toString();
    check(pc.value("editRef")==cid&&pc.value("displayRef")=="C1"&&!vo.contains("displayRef"),"explicit short locator remains display-only");
    check(pc.value("assetId")==aid&&sc.value("paragraphVoiceId")==vid&&sc.value("pairId")==vo.value("pairId"),
        "asset and caption/voice link aliases consistent");
    check(sc.value("captionStyleId")!=style&&vo.value("voicePreset")!=voicePreset,"authorized existing resource refs are metadata-only aliases");
    check(wire.value("selectedClipId")==cid&&wire.value("selectedClipIds").toArray()==QJsonArray{cid,sid},"selection uses exact aliases");
    check(wire.value("analysis").toArray().first().toObject().value("assetId")==aid&&
        wire.value("sourceVoiceReference").toObject().value("assetId")==audioAlias,"source evidence references aliased");
    check(wire.value("remainingCommands").toArray().first().toObject().value("clipId")==cid&&
        wire.value("verifiedSteps").toArray().first().toObject().value("command").toObject().value("clipId")==vid,
        "continuation and verified refs use same map");
    check(p.value("assets").toArray().first().toObject().value("name")=="海景片段"&&sc.value("text")=="真实字幕"&&pc.value("volume")==.8,
        "authorized display name, caption and scalar data unchanged");
    const QJsonArray commands{QJsonObject{{"type","volume"},{"clipId",cid},{"volume",.4}},
        QJsonObject{{"type","setTrackEnabled"},{"track","video"},{"videoLane",laneAlias},{"enabled",false}},
        QJsonObject{{"type","narrate"},{"startMs",0},{"durationMs",2000},{"text","新旁白内容"},{"caption",true},
            {"captionLines",QJsonArray{"甲","乙"}},{"replaceVoiceClipIds",QJsonArray{vid}},
            {"sourceVoice",QJsonObject{{"assetId",audioAlias},{"startMs",0},{"endMs",2000}}}},
        QJsonObject{{"type","assembleVideo"},{"segments",QJsonArray{QJsonObject{{"assetId",aid},{"inMs",1000},{"durationMs",2000},{"volume",.7}}}}}};
    const auto reply=answer(codec,commands);
    const auto decoded=codec.decode(raw(reply));
    check(!decoded.isEmpty()&&!decoded.contains("dispatch")&&decoded.value("planSummary")==reply.value("planSummary"),"native proposal result only");
    const auto native=decoded.value("commands").toArray();
    check(native.at(0).toObject().value("clipId")==clip&&native.at(0).toObject().value("volume")==.4&&
        native.at(1).toObject().value("videoLane")==lane&&native.at(1).toObject().value("enabled")==false,"native clip/lane decode");
    check(native.at(2).toObject().value("replaceVoiceClipIds").toArray()==QJsonArray{voice}&&
        native.at(2).toObject().value("sourceVoice").toObject().value("assetId")==audio&&
        native.at(2).toObject().value("captionLines").toArray()==QJsonArray{"甲","乙"},"nested refs and authorized literal unchanged");
    check(native.at(3).toObject().value("segments").toArray().first().toObject().value("assetId")==asset,"asset selection native decode");
    check(codec.decode(raw(reply)).isEmpty()&&codec.failure()==A::Failure::Replayed,"one-shot replay denied");
    auto next=freeze(request);check(next.ready()&&next.providerPayload().value("dispatch")!=wire.value("dispatch"),"fresh namespace");
    check(next.decode(raw(reply)).isEmpty(),"previous dispatch rejected");
    auto bad=[&](auto transform){
        auto fresh=freeze(request);check(fresh.ready(),"independent fixture grant");
        const auto local=fresh.providerPayload().value("selectedClipId").toString();
        auto r=answer(fresh,{QJsonObject{{"type","volume"},{"clipId",local},{"volume",1}}});
        transform(r,fresh);check(fresh.decode(raw(r)).isEmpty(),"invalid candidate rejected");
    };
    const auto change=[](QJsonObject&r,const QString&key,const QJsonValue&value){auto a=r.value("commands").toArray();
        auto c=a.first().toObject();c[key]=value;a[0]=c;r["commands"]=a;};
    bad([&](QJsonObject&r,const auto&){change(r,"clipId",clip);});
    bad([&](QJsonObject&r,const auto&){change(r,"clipId",cid);});
    bad([&](QJsonObject&r,const auto&c){change(r,"clipId",c.providerPayload().value("selectedClipId").toString().toUpper());});
    bad([&](QJsonObject&r,const auto&c){change(r,"clipId",c.providerPayload().value("project").toObject().value("id"));});
    bad([&](QJsonObject&r,const auto&){change(r,"clipId","C1");});
    bad([&](QJsonObject&r,const auto&){change(r,"clipId","unknown");});
    bad([&](QJsonObject&r,const auto&){change(r,"unexpected",true);});
    bad([&](QJsonObject&r,const auto&){change(r,"volume","not-a-number");});
    bad([&](QJsonObject&r,const auto&){change(r,"type","unknownOperation");});
    bad([&](QJsonObject&r,const auto&){r["reply"]="hidden "+peer;});
    bad([&](QJsonObject&r,const auto&){r["commands"]=QJsonArray{QJsonObject{{"type","import"},{"path","/tmp/hidden"}}};});
    auto dup=freeze(request);auto duplicate=raw(answer(dup,{}));duplicate.insert(1,"\"commands\":[],");
    check(dup.decode(duplicate).isEmpty()&&A::strictRaw("{\"a\":1,\"\\u0061\":2}").isEmpty(),"duplicate raw JSON keys denied");
    auto stale=freeze(request);const auto staleReply=raw(answer(stale,{}));live->epoch=1;
    check(stale.decode(staleReply).isEmpty()&&!freeze(request).ready(),"stale epoch denied");live=binding;
    auto invalid=request;auto badProject=projection;auto badClips=badProject.value("clips").toArray();auto row=badClips.first().toObject();
    row["assetId"]=peer;badClips[0]=row;badProject["clips"]=badClips;invalid["project"]=badProject;
    check(!freeze(invalid).ready(),"projection cannot invent actual cross-reference");
    invalid=request;invalid["selectedClipId"]=peer;check(!freeze(invalid).ready(),"dangling selected reference denied");
    invalid=request;badProject=projection;auto badAssets=badProject.value("assets").toArray();row=badAssets.first().toObject();
    row["name"]="invented display label";badAssets[0]=row;badProject["assets"]=badAssets;invalid["project"]=badProject;
    check(!freeze(invalid).ready(),"invented authorized display label rejected");
    invalid=request;invalid["prompt"]="read hidden peer label";check(!freeze(invalid).ready(),"omitted peer label egress blocked");
    invalid=request;invalid["prompt"]="path /tmp/hidden";check(!freeze(invalid).ready(),"path egress blocked");
    invalid=request;invalid["typedIntentContract"]=QJsonObject{};check(freeze(invalid).failure()==A::Failure::Unsupported,"typed route marked unsupported");
    invalid=request;invalid["library"]=QJsonObject{};check(freeze(invalid).failure()==A::Failure::Unsupported,"local resources need distinct schema");
    // Cross-module input is the real ProviderRequest authorization projection,
    // not the simplified handcrafted shape above. Keep an unplaced private
    // video as a negative and observe the actual aliased output shape.
    QJsonObject actual=Edit::newDocument("native projection bridge project");
    const QString bp="projection-project-private",bc="projection-clip-private",ba="projection-asset-private",
        bpeer="projection-peer-private";
    actual["id"]=bp;actual["revision"]=7;
    actual["assets"]=QJsonArray{
        assetRow(ba,"video","bridge visible.mov","/fixture/media/bridge.mov"),
        assetRow(bpeer,"video","bridge omitted peer.mp4","/fixture/media/bridge-omitted-peer.mp4")};
    actual["clips"]=QJsonArray{QJsonObject{{"id",bc},{"assetId",ba},{"track","video"},
        {"startMs",0},{"inMs",200},{"durationMs",2800},{"volume",.75}}};
    auto proposed=actual;
    auto realClips=actual.value("clips").toArray();auto realClip=realClips.first().toObject();
    realClip["editRef"]="C1";realClips[0]=realClip;proposed["clips"]=realClips;
    auto realAssets=actual.value("assets").toArray();auto realAsset=realAssets.first().toObject();
    realAsset["editRef"]="A1";realAssets[0]=realAsset;proposed["assets"]=realAssets;
    const auto original=actual;
    ProviderRequest::Context ctx{{},actual,{},false,true,false};ctx.ownerProjectVerified=true;
    const QJsonObject actualRequest{{"op","plan"},{"prompt","把第一段视频的音量调到60%，其他不动。"},
        {"project",proposed},{"executionMode","plan"},{"requiresTimelineEdit",true},
        {"selectedClipId",bc},{"history",QJsonArray{"private unrelated history"}},
        {"manualEdits",QJsonArray{"private unrelated human edit"}}};
    const auto projected=ProviderRequest::project(actualRequest,ctx);
    check(bool(projected),qPrintable(QString("real authorization projection: ")+projected.error));
    const auto projectionBytes=projected.envelope.value("payloadJson").toString().toUtf8();
    check(QString::fromLatin1(QCryptographicHash::hash(projectionBytes,QCryptographicHash::Sha256).toHex())==
        projected.envelope.value("sha256"),"real projected envelope digest");
    const auto payload=QJsonDocument::fromJson(projectionBytes).object();
    check(!projectionBytes.contains(bpeer.toUtf8())&&!projectionBytes.contains("bridge omitted peer")&&
        !projectionBytes.contains("/fixture")&&!projectionBytes.contains("private unrelated"),"real projection excludes peer/history/path");
    A::Binding bridgeBinding{bp,"projection-owner-private","projection-job-private",ScopeEvidence::snapshotHash(actual),7,12};
    auto bridge=A::Codec::freeze(payload,actual,bridgeBinding,[&]{return std::optional<A::Binding>(bridgeBinding);});
    if(!bridge.ready())qInfo()<<"real projection shape"<<payload<<int(bridge.failure());
    check(bridge.ready(),"real projection feeds generic alias codec without hand rewriting");
    const auto bridgeWire=bridge.providerPayload();const auto bridgeRaw=raw(bridgeWire);
    for(const auto&privateValue:{bp,bc,ba,bpeer,bridgeBinding.owner,bridgeBinding.job,bridgeBinding.snapshot})
        check(!bridgeRaw.contains(privateValue.toUtf8()),"real bridge native identity removed");
    const auto bridgeRef=bridgeWire.value("project").toObject().value("clips").toArray().first().toObject().value("id");
    const auto reversed=bridge.decode(raw(answer(bridge,{QJsonObject{{"type","volume"},{"clipId",bridgeRef},{"volume",.6}}})));
    check(reversed.value("commands").toArray().size()==1&&
        reversed.value("commands").toArray().first().toObject().value("clipId")==bc&&actual==original,
        "real scoped projection decodes only a proposal, no mutation");
    // The first native transport chooses only independent bounded
    // current-scope approvals, never grants from alias membership.
    auto multiDoc=actual;auto multiRows=multiDoc.value("clips").toArray();
    auto second=multiRows.first().toObject();second["id"]="projection-clip-second";second["startMs"]=2800;
    second["inMs"]=300;multiRows.append(second);multiDoc["clips"]=multiRows;
    const QString multiPrompt="把第一段视频静音，把第二段视频静音。",turnId="projection-multi-turn",jobId="projection-multi-job";
    const auto multiTurn=TurnExecutionContract::freeze(multiPrompt,multiDoc,turnId);
    const auto multiScope=ScopeEvidence::bind(bp,turnId,multiPrompt,multiDoc);
    const QJsonObject multiOwner{{"id",turnId},{"role","user"},{"text",multiPrompt},{"turnExecutionContract",multiTurn}};
    const QJsonObject multiJob{{"id",jobId},{"scope",bp},{"projectId",bp},{"messageId",turnId},{"prompt",multiPrompt},
        {"stage","plan"},{"requiresTimelineEdit",true},{"turnExecutionContract",multiTurn},{"scopeAtSend",multiScope}};
    const auto nativeAuthority=ProviderGenericAliasPilot::authority(multiJob,multiDoc,multiOwner);
    if(nativeAuthority.size()!=2)qInfo()<<"multi owner certificate"<<multiTurn<<"scope"<<multiScope;
    check(nativeAuthority.size()==2&&nativeAuthority[0].clipId==bc&&nativeAuthority[1].clipId==second.value("id").toString(),
        "qualified multi-clause owner cert yields independent two-target authority");
    const QJsonArray authorisedCommands{QJsonObject{{"type","volume"},{"clipId",bc},{"volume",0}},
        QJsonObject{{"type","volume"},{"clipId",second.value("id")},{"volume",0}}};
    auto nativeCandidate=QJsonObject{{"reply","候选"},{"commands",authorisedCommands}};
    check(ProviderGenericAliasPilot::allows(nativeCandidate,nativeAuthority,multiDoc),"two independently authorized commands accepted");
    auto wrongOrder=authorisedCommands;wrongOrder[0]=authorisedCommands[1];wrongOrder[1]=authorisedCommands[0];
    check(!ProviderGenericAliasPilot::allows(QJsonObject{{"commands",wrongOrder}},nativeAuthority,multiDoc),
        "actual owner allowance ordered, not model-selected");
    auto wrongGain=authorisedCommands;auto badGain=wrongGain.first().toObject();badGain["volume"]=.1;wrongGain[0]=badGain;
    check(!ProviderGenericAliasPilot::allows(QJsonObject{{"commands",wrongGain}},nativeAuthority,multiDoc),
        "valid alias and wrong value cannot mint owner authority");
    auto staleDoc=multiDoc;staleDoc["revision"]=8;
    check(ProviderGenericAliasPilot::authority(multiJob,staleDoc,multiOwner).isEmpty(),"changed authoritative doc rejects transport");
    auto foreignOwner=multiOwner;foreignOwner["role"]="assistant";
    check(ProviderGenericAliasPilot::authority(multiJob,multiDoc,foreignOwner).isEmpty(),"model cannot supply owner certificate");
    check(!ProviderGenericAliasPilot::allows(QJsonObject{{"commands",authorisedCommands},{"completionCheck",QJsonObject{}}},
        nativeAuthority,multiDoc),"model completion claim rejected");
    const QJsonObject safeConn{{"id","persistent-local-connection"},{"kind","api"},{"endpoint","http://127.0.0.1:32112/v1"},
        {"model","unit-model"},{"apiKey","synthetic-unreal-key"},{"sessionId","native-session-private"}};
    const auto helper=ProviderGenericAliasPilot::helperRequest(bridgeWire,safeConn,"progress-local-random");
    check(!helper.isEmpty()&&helper.value("connection").toObject().size()==4&&
        !raw(helper).contains("native-session-private")&&!raw(helper).contains("persistent-local-connection")&&
        helper.value("plannerRoute").toObject().value("dispatch")==bridgeWire.value("dispatch"),
        "strict generic helper request strips stable native local session and binds ephemeral route");
    qInfo()<<assertions<<"synthetic generic alias codec assertions; not a native write or provider runtime test";
}
