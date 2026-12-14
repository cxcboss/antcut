// Source-only diagnostic; intentionally not registered in CMake.
// Synthetic document and synthetic observation structure: no media claim.
#include "providerfinalegressguard.h"
#include "providerturnaliascodec.h"
#include <QCoreApplication>
#include <QTemporaryFile>
#include <cstdio>

namespace {
using namespace ProviderFinalEgressGuard;
struct Finding { Failure failure = Failure::None; QString path; };
// Only these complete static paths may leave the process. Unknown field
// names (including maliciously constructed object keys) are never printed.
QString pathTag(const QString &p) {
    static const QSet<QString> allowed{
        "$","$.prompt","$.project","$.project.id","$.project.revision",
        "$.project.clips","$.project.clips[]","$.project.clips[].id",
        "$.project.clips[].assetId","$.project.clips[].editRef",
        "$.project.assets","$.project.assets[]","$.project.assets[].id",
        "$.project.assets[].editRef","$.analysis","$.analysis[]",
        "$.analysis[].assetId","$.readEvidence","$.readEvidence.turnId",
        "$.readEvidence.observations","$.readEvidence.observations[]",
        "$.readEvidence.observations[].id","$.readEvidence.observations[].source",
        "$.readEvidence.observations[].literal"
    };
    return allowed.contains(p) ? p : QStringLiteral("<unknown-field>");
}
bool check(bool ok, const char *label) {
    if (!ok) std::fprintf(stderr, "FAIL %s\n", label);
    return ok;
}
// Mirrors production traversal order, depth and key folding. Path is
// diagnostic only: use actual guard predicates, never interpolate input.
Finding locate(const QJsonValue &v, const Markers &markers, qsizetype &budget,
               int depth=0, const QString &key={}, const QString &p="$") {
    if(depth>32||--budget<0) return {Failure::Budget,pathTag(p)};
    if(v.isString()) {
        const auto f=inspectString(v.toString(),markers,identityKey(key));
        return {f,pathTag(p)};
    }
    if(v.isArray()) {
        for(auto item:v.toArray()) {
            const auto hit=locate(item,markers,budget,depth+1,key,p+"[]");
            if(hit.failure!=Failure::None)return hit;
        }
        return {};
    }
    if(!v.isObject())return {};
    const auto o=v.toObject();
    for(auto it=o.constBegin();it!=o.constEnd();++it) {
        const auto folded=it.key().toCaseFolded();
        const auto child=pathTag(p+"."+it.key());
        if(forbiddenFields().contains(folded))return {Failure::ForbiddenField,child};
        const auto f=inspectString(it.key(),markers,true);
        if(f!=Failure::None)return {f,QStringLiteral("<object-key>")};
        const auto hit=locate(it.value(),markers,budget,depth+1,folded,child);
        if(hit.failure!=Failure::None)return hit;
    }
    return {};
}
Finding diagnose(const QJsonObject &envelope,const QJsonObject &doc,const QJsonObject &job) {
    if(envelope.size()!=3||envelope.value("version")!=1||
       !envelope.value("payloadJson").isString()||!envelope.value("sha256").isString())
        return {Failure::MalformedEnvelope,"<envelope>"};
    const auto bytes=envelope.value("payloadJson").toString().toUtf8();
    if(bytes.isEmpty()||bytes.size()>32*1024*1024||
       QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex())!=envelope.value("sha256").toString())
        return {Failure::MalformedEnvelope,"<envelope>"};
    QJsonParseError parse;const auto payload=QJsonDocument::fromJson(bytes,&parse);
    if(parse.error!=QJsonParseError::NoError||!payload.isObject()||payload.toJson(QJsonDocument::Compact)!=bytes)
        return {Failure::MalformedEnvelope,"<envelope>"};
    const auto markers=nativeMarkers(doc,job);
    if(!markers.bounded)return {Failure::Budget,"<marker-budget>"};
    qsizetype budget=250000;
    return locate(payload.object(),markers,budget);
}
bool expect(const char *name,const QJsonObject &envelope,const QJsonObject &doc,
            const QJsonObject &job,Failure expected,const QString &path={}) {
    const auto original=validate(envelope,doc,job);
    const auto diagnostic=diagnose(envelope,doc,job);
    // Only static label, failure class and allowlisted location.
    std::fprintf(stdout,"%s class=%d path=%s\n",name,int(diagnostic.failure),
                 diagnostic.path.toUtf8().constData());
    return check(original.failure==diagnostic.failure,name)&&
           check(original.failure==expected,name)&&
           check(path.isEmpty()||diagnostic.path==path,name);
}
QJsonObject unpack(const ProviderRequest::Result &r) {
    return QJsonDocument::fromJson(r.envelope.value("payloadJson").toString().toUtf8()).object();
}
}
int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    const QString pid="ca000001-0000-4000-8000-000000000001";
    const QString aid="ca000002-0000-4000-8000-000000000002";
    const QString first="ca000003-0000-4000-8000-000000000003";
    const QString second="ca000004-0000-4000-8000-000000000004";
    const QString owner="ca000005-0000-4000-8000-000000000005";
    const QString jid="ca000006-0000-4000-8000-000000000006";
    QTemporaryFile backing;
    if(!check(backing.open(),"fixture-file"))return 1;
    backing.write("synthetic bytes, no media"); backing.flush();
    const QJsonObject asset{{"id",aid},{"kind","video"},{"durationMs",8000},
                            {"path",backing.fileName()},{"name","Pebble"}};
    const QJsonObject row1{{"id",first},{"assetId",aid},{"track","video"},{"startMs",0},
                           {"inMs",1000},{"durationMs",2000},{"speed",1},{"sourceDurationMs",2000}};
    auto row2=row1;row2["id"]=second;row2["startMs"]=4000;
    const QJsonObject doc{{"id",pid},{"revision",7},{"fps",25},
                          {"clips",QJsonArray{row1,row2}},{"assets",QJsonArray{asset}}};
    const QString prompt=QStringLiteral("把第二段视频剪短一点");
    const auto binding=ScopeEvidence::bind(pid,owner,prompt,doc);
    // A synthetic directional certificate tests the purpose projector's
    // exact contract; it is not an assertion of jobs routing or real bytes.
    QJsonObject turn{{"version",1},{"kind","edit"},{"projectId",pid},{"turnId",owner},
                     {"ownerHash",ScopeEvidence::promptHash(prompt)},{"revision",7},
                     {"snapshotHash",ScopeEvidence::snapshotHash(doc)},
                     {"geometry",false},{"directionalShorten",true}};
    const QJsonArray range{QJsonObject{{"startMs",1000},{"endMs",3000}}};
    const QJsonObject ranges{{aid,range}};
    const QJsonObject cert{{"version",1},{"kind","finite_visual"},{"projectId",pid},
                            {"turnHash",ScopeEvidence::snapshotHash(turn)},{"directionalShorten",true},
                            {"rowId",second},{"rowHash",ScopeEvidence::snapshotHash(row2)},
                            {"assetHash",ScopeEvidence::referenceAssetHash(doc,row2)},
                            {"ranges",ranges},{"assetModes",QJsonObject{{aid,QJsonObject{{"visual",true},{"speech",false}}}}}};
    const QJsonObject frame{{"startMs",1000},{"endMs",3000},{"sampleMs",1800},
                            {"tone",QStringLiteral("绿色")},{"localDescription",QStringLiteral("合成测试画面")}};
    const QJsonObject measurement{{"nativeVisualEvidenceVersion",1},{"nativeVisualRanges",range},
                                  {"source",QStringLiteral("Apple Vision · 本地抽帧")},
                                  {"segments",QJsonArray{frame}}};
    const QJsonObject ref{{"assetId",aid},{"sourceRanges",range},{"analysis",measurement}};
    QJsonObject job{{"id",jid},{"scope",pid},{"projectId",pid},{"messageId",owner},
                    {"scopeAtSend",binding},{"turnExecutionContract",turn},{"sourceScopeCertificate",cert}};
    ProviderRequest::Context ctx;ctx.job=job;ctx.document=doc;
    ctx.authorizedRanges=ranges;ctx.currentBinding=true;ctx.sourceAuthorized=true;ctx.ownerProjectVerified=true;
    const QJsonObject request{{"prompt",prompt},{"project",doc},{"executionMode","plan"},
                              {"analysis",QJsonArray{ref}}};
    bool ok=true;
    const auto directional=ProviderRequest::directionalProject(request,ctx,turn,cert);
    if(!check(bool(directional),"directional-projection"))return 1;
    ok &= expect("directional-native",directional.envelope,doc,job,Failure::StableIdentity,"$.analysis[].assetId");
    // Exact codec supports bounded analysis structure. This only proves
    // codec/guard compatibility, not helper admission or native write scope.
    const ProviderTurnAliasCodec::Binding b{pid,owner,jid,ScopeEvidence::snapshotHash(doc),7,1};
    auto codec=ProviderTurnAliasCodec::Codec::freeze(unpack(directional),doc,b,[b](){return std::optional{b};});
    if(!check(codec.ready(),"opaque-codec"))return 1;
    const auto opaque=ProviderRequest::envelope(codec.providerPayload());
    ok &= expect("directional-opaque-control",opaque.envelope,doc,job,Failure::None);
    // Synthetic strict-read catalog projection (not a real catalog receipt).
    const QJsonObject catalog{{"turnId",owner},{"modes",QJsonObject{{"strict",true},{"visualTone",true}}},
      {"rows",QJsonArray{QJsonObject{{"id","O1"},{"assetId",aid},{"source","A1"},{"modality","visual_tone"},
                    {"startMs",1000},{"endMs",3000},{"literal",QStringLiteral("绿色")}}}}};
    const auto evidence=ProviderRequest::readEvidence(ReadEvidence::projection(catalog));
    if(!check(!evidence.isEmpty(),"read-projection"))return 1;
    const QString readPrompt=QStringLiteral("所选片段画面色调是什么？");
    const QJsonObject readRequest{{"prompt",readPrompt},{"project",doc},
                                  {"creativeAuthority",true},{"creativeStudyOnly",true},
                                  {"readEvidence",ReadEvidence::projection(catalog)}};
    ProviderRequest::Context readCtx;
    readCtx.job=QJsonObject{{"id",jid},{"scope",pid},{"projectId",pid},{"messageId",owner},
                            {"turnExecutionContract",TurnExecutionContract::freeze(readPrompt,doc,owner)}};
    readCtx.document=doc;readCtx.authorizedRanges=ranges;readCtx.sealedCreative=true;
    readCtx.sourceAuthorized=true;readCtx.ownerProjectVerified=true;
    const auto readProjected=ProviderRequest::project(readRequest,readCtx);
    if(!check(bool(readProjected),"read-purpose-projection"))return 1;
    const auto readPayload=unpack(readProjected);
    if(!check(readPayload.value("readEvidence")==evidence,"read-evidence-shape"))return 1;
    ok &= expect("read-native",readProjected.envelope,doc,readCtx.job,
                 Failure::StableIdentity,"$.project.id");
    auto noProject=readPayload;
    noProject["project"]=QJsonObject{{"revision",7}};
    ok &= expect("read-turn-only",ProviderRequest::envelope(noProject).envelope,doc,job,
                 Failure::StableIdentity,"$.readEvidence.turnId");
    auto noTurn=evidence;noTurn["turnId"]="dispatch-test-read";
    noProject["readEvidence"]=noTurn;
    ok &= expect("read-alias-shape-only",ProviderRequest::envelope(noProject).envelope,doc,job,Failure::None);
    ok &= expect("unknown-value",ProviderRequest::envelope(QJsonObject{{"unknownPrivateField",aid}}).envelope,
                 doc,job,Failure::StableIdentity,"<unknown-field>");
    ok &= expect("unknown-key",ProviderRequest::envelope(QJsonObject{{aid,0}}).envelope,
                 doc,job,Failure::StableIdentity,"<object-key>");
    ok &= expect("forbidden-key",ProviderRequest::envelope(QJsonObject{{"path","synthetic"}}).envelope,
                 doc,job,Failure::ForbiddenField,"<unknown-field>");
    auto malformed=opaque.envelope;malformed["sha256"]="bad";
    ok &= expect("bad-envelope",malformed,doc,job,Failure::MalformedEnvelope,"<envelope>");
    return ok?0:1;
}
