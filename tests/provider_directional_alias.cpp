// Standalone test-only fixture. Synthetic sources/certificates attest
// schema and binding behavior, not actual source analysis or native edits.
// Later actual host/helper fixture: generate two distinct small video assets;
// place one source twice and a peer at another time. Obtain true native
// observations then issue explicit owner ordinal and one trim, capture API
// exact body/request count (no IDs/path/history/peer), verify one native
// receipt and preserved peer+original bytes. Cancel/revise while a response
// is pending; wrong dispatch/kind/range/unknown fields must cause zero writes.
// Run both Mac and Windows helper with valid/invalid sealed payloads and
// verify reject-before-POST for invalid shapes. Retain original controls.
#include "providerdirectionalalias.h"
#include <QCoreApplication>
#include <QTemporaryFile>
#include <cstdio>

using namespace ProviderDirectionalAlias;
using Codec=ProviderTurnAliasCodec::Codec;
using Binding=ProviderTurnAliasCodec::Binding;
namespace {
bool check(bool ok,const char *tag){
    if(!ok)std::fprintf(stderr,"FAIL %s\n",tag);
    return ok;
}
QJsonObject response(const QJsonObject&wire,QJsonArray commands){
    return {{"version",1},{"dispatch",wire.value("dispatch")},{"reply","candidate"},{"commands",commands}};
}
QByteArray raw(const QJsonObject&obj){return QJsonDocument(obj).toJson(QJsonDocument::Compact);}
}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    const QString pid="ac000001-0000-4000-8000-000000000001",aid="ac000002-0000-4000-8000-000000000002";
    const QString cid="ac000003-0000-4000-8000-000000000003",peer="ac000004-0000-4000-8000-000000000004";
    const QString owner="ac000005-0000-4000-8000-000000000005",jid="ac000006-0000-4000-8000-000000000006";
    const QString prompt=QStringLiteral("把第二段视频剪短一点");
    QTemporaryFile file;if(!check(file.open(),"synthetic-file"))return 1;file.write("not media");file.flush();
    const QJsonObject asset{{"id",aid},{"kind","video"},{"durationMs",8000},{"name","Pebble"},{"path",file.fileName()}};
    const QJsonObject clip{{"id",cid},{"assetId",aid},{"track","video"},{"startMs",4000},{"inMs",1000},
                            {"durationMs",2000},{"speed",1},{"sourceDurationMs",2000}};
    auto other=clip; other["id"]=peer;other["startMs"]=0;
    const QJsonObject doc{{"id",pid},{"revision",9},{"clips",QJsonArray{other,clip}},{"assets",QJsonArray{asset}}};
    const auto turn=TurnExecutionContract::freeze(prompt,doc,owner);
    if(!check(TurnExecutionContract::directional(turn),"owner-directional-grammar"))return 1;
    const auto scope=ScopeEvidence::bind(pid,owner,prompt,doc);
    const QJsonArray range{QJsonObject{{"startMs",1000},{"endMs",3000}}};
    const QJsonObject ranges{{aid,range}};
    const QJsonObject cert{{"version",1},{"kind","finite_visual"},{"projectId",pid},{"directionalShorten",true},
        {"turnHash",ScopeEvidence::snapshotHash(turn)},{"rowId",cid},{"rowHash",ScopeEvidence::snapshotHash(clip)},
        {"assetHash",ScopeEvidence::referenceAssetHash(doc,clip)},{"ranges",ranges},
        {"assetModes",QJsonObject{{aid,QJsonObject{{"visual",true},{"speech",false}}}}}};
    const QJsonObject data{{"source",QStringLiteral("Apple Vision · 本地抽帧")},{"nativeVisualEvidenceVersion",1},
        {"nativeVisualRanges",range},{"segments",QJsonArray{QJsonObject{{"startMs",1000},{"endMs",3000},
            {"sampleMs",1800},{"tone",QStringLiteral("绿色")},{"localDescription",QStringLiteral("模拟测试画面")}}}}};
    const QJsonObject job{{"id",jid},{"scope",pid},{"projectId",pid},{"messageId",owner},{"scopeAtSend",scope},
        {"turnExecutionContract",turn},{"sourceScopeCertificate",cert}};
    ProviderRequest::Context ctx;ctx.job=job;ctx.document=doc;ctx.authorizedRanges=ranges;
    ctx.currentBinding=true;ctx.sourceAuthorized=true;ctx.ownerProjectVerified=true;
    const QJsonObject request{{"prompt",prompt},{"project",doc},{"executionMode","plan"},
        {"analysis",QJsonArray{QJsonObject{{"assetId",aid},{"sourceRanges",range},{"analysis",data}}}}};
    const auto projected=ProviderRequest::directionalProject(request,ctx,turn,cert);
    if(!check(bool(projected),"purpose-projection"))return 1;
    const auto authorized=QJsonDocument::fromJson(projected.envelope.value("payloadJson").toString().toUtf8()).object();
    const auto minimal=only(authorized,doc,cert);
    if(!check(!minimal.isEmpty(),"narrow-purpose"))return 1;
    bool ok=true;
    // Mutation of authorized ranges or reintroduction of unknown root keys
    // must not broaden the profile.
    auto invalid=authorized;invalid["unexpected"]=true;
    ok &= check(only(invalid,doc,cert).isEmpty(),"unknown-root");
    invalid=authorized;
    auto observation=invalid.value("analysis").toArray().first().toObject();
    observation["sourceRanges"]=QJsonArray{QJsonObject{{"startMs",0},{"endMs",3000}}};
    invalid["analysis"]=QJsonArray{observation};
    ok &= check(only(invalid,doc,cert).isEmpty(),"range-widening");
    const Binding initial{pid,owner,jid,ScopeEvidence::snapshotHash(doc),9,1};
    auto live=std::optional<Binding>{initial};
    const auto freeze=[&](){return Codec::freeze(minimal,doc,initial,[&](){return live;});};
    auto grant=freeze();
    if(!check(grant.ready(),"codec"))return 1;
    const auto wire=grant.providerPayload();
    const auto project=wire.value("project").toObject();
    const auto target=project.value("clips").toArray().first().toObject().value("id");
    const auto source=project.value("assets").toArray().first().toObject().value("id");
    ok &= check(project.value("clips").toArray().size()==1&&project.value("assets").toArray().size()==1&&
        target!=source&&target!=cid&&source!=aid,"separate-aliases");
    const auto transport=helperRequest(wire,{{"kind","api"},{"endpoint","https://example.invalid/v1"},{"model","synthetic"}},"test");
    ok &= check(transport.value("op")=="opaqueDirectionalPlan"&&
        ProviderFinalEgressGuard::validate(transport.value("providerEnvelope").toObject(),doc,job).allowed(),"wire-guard");
    auto trim=QJsonObject{{"type","trim"},{"clipId",target},{"inMs",1200},{"durationMs",1300}};
    auto decoded=grant.decode(raw(response(wire,QJsonArray{trim})));
    ok &= check(!decoded.isEmpty()&&allows(decoded,cert,doc)&&
        decoded.value("commands").toArray().first().toObject().value("clipId")==cid,"finite-rebind");
    ok &= check(grant.decode(raw(response(wire,QJsonArray{trim}))).isEmpty(),"one-use");
    // Fresh alias sets for independent tests.
    auto wrong=freeze();auto w=wrong.providerPayload();auto badTrim=trim;
    badTrim["clipId"]=w.value("project").toObject().value("assets").toArray().first().toObject().value("id");
    ok &= check(wrong.decode(raw(response(w,QJsonArray{badTrim}))).isEmpty(),"wrong-kind");
    auto previous=freeze();auto foreign=response(previous.providerPayload(),QJsonArray{});
    foreign["dispatch"]=wire.value("dispatch");
    ok &= check(previous.decode(raw(foreign)).isEmpty(),"wrong-dispatch");
    auto stale=freeze();auto staleWire=stale.providerPayload();live->revision=10;
    ok &= check(stale.decode(raw(response(staleWire,QJsonArray{}))).isEmpty(),"stale-revision");
    live=initial;
    auto canceled=freeze();auto canceledWire=canceled.providerPayload();live.reset();
    ok &= check(canceled.decode(raw(response(canceledWire,QJsonArray{}))).isEmpty(),"cancelled");
    live=initial;
    auto out=freeze();w=out.providerPayload();
    badTrim=trim;badTrim["clipId"]=w.value("project").toObject().value("clips").toArray().first().toObject().value("id");
    badTrim["inMs"]=0;
    decoded=out.decode(raw(response(w,QJsonArray{badTrim})));
    ok &= check(!decoded.isEmpty()&&!allows(decoded,cert,doc),"out-of-range");
    auto unrelated=freeze();w=unrelated.providerPayload();
    const auto alias=w.value("project").toObject().value("clips").toArray().first().toObject().value("id");
    decoded=unrelated.decode(raw(response(w,QJsonArray{QJsonObject{{"type","remove"},{"clipId",alias}}})));
    ok &= check(!decoded.isEmpty()&&!allows(decoded,cert,doc),"unrelated-operation");
    auto extra=freeze();w=extra.providerPayload();auto extraResponse=response(w,QJsonArray{});
    extraResponse["unknown"]=true;
    ok &= check(extra.decode(raw(extraResponse)).isEmpty(),"unknown-reply");
    auto empty=freeze();w=empty.providerPayload();
    decoded=empty.decode(raw(response(w,QJsonArray{})));
    ok &= check(!decoded.isEmpty()&&allows(decoded,cert,doc)&&decoded.value("commands").toArray().isEmpty(),"commandless-clarify");
    return ok?0:1;
}
