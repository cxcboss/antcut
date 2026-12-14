// Independent synthetic structural test; no fake recognition rows or
// producer receipts. The actual source fixture is specified separately.
#include "rolecompositionuniverse.h"
#include "projectroute.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <cstdio>
namespace {
namespace V=SourceUnderstandingMultiRoleDiscovery::RoleUniverse;
bool check(bool value,const char*tag){if(!value)std::fprintf(stderr,"FAIL %s\n",tag);return value;}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    auto doc=Edit::newDocument("Private fixture");
    const auto pid=doc.value("id").toString(),owner=newId(),jid=newId(),vid1=newId(),vid2=newId(),voice=newId(),caption=newId(),excluded=newId();
    const QJsonObject video{{"id",vid1},{"kind","video"},{"imported",true},{"durationMs",6000},{"contentId",QString(64,u'a')}};
    auto second=video;second["id"]=vid2;second["contentId"]=QString(64,u'b');
    auto ignored=video;ignored["id"]=excluded;ignored["contentId"]=QString(64,u'c');
    const QJsonObject audio{{"id",voice},{"kind","audio"},{"imported",true},{"durationMs",4000},
        {"libraryAudioKind","voice"},{"contentId",QString(64,u'd')}};
    const QJsonObject srt{{"id",caption},{"kind","subtitle"},{"imported",true},{"contentId",QString(64,u'e')}};
    // These rows intentionally have no real file or recognition evidence.
    doc["assets"]=QJsonArray{video,second,ignored,audio,srt};doc["revision"]=7;
    const QString prompt=QStringLiteral("由我确定旁白和字幕，仅让你挑选两组视频画面。");
    const QString cid=newId();
    const QJsonObject connection{{"id",cid},{"kind","api"},{"endpoint","https://example.invalid/v1"}};
    const auto destination=V::destination(connection,"fixture");
    if(!check(!destination.isEmpty(),"valid-exact-route"))return 1;
    const QJsonArray range1{QJsonObject{{"startMs",500},{"endMs",2500}}};
    const QJsonArray range2{QJsonObject{{"startMs",2000},{"endMs",5500}}};
    const QJsonObject authority{{"version",1},{"project",pid},{"owner",owner},{"job",jid},{"epoch","5"},
        {"revision",7},{"beforeHash",ScopeEvidence::snapshotHash(doc)},{"ownerHash",ScopeEvidence::promptHash(prompt)},
        {"queue",QString(64,u'f')},{"queueGeneration",2},{"routeHash",SourceUnderstanding::hash(destination)},
        {"total",QJsonObject{{"mode","voice_end"}}},
        {"audio",QJsonObject{{"assetId",voice},{"purpose","voice"},{"track","voice"},{"timelineStartMs",0},{"sourceInMs",0},{"durationMs",4000},{"gain",1}}},
        {"caption",QJsonObject{{"assetId",caption},{"timelineOffsetMs",0},{"preserveAll",true}}},
        {"videos",QJsonObject{{vid1,range1},{vid2,range2}}},
        {"slots",QJsonArray{QJsonObject{{"assets",QJsonArray{vid1,vid2}}},QJsonObject{{"assets",QJsonArray{vid1,vid2}}}}},
        {"canvas",QJsonObject{{"width",doc.value("width")},{"height",doc.value("height")},{"fps",doc.value("fps")},{"resizeDimensions",false},{"fixFPS",false}}},
        {"protections",QJsonObject{{"preserveSourceAudio",true},{"noGenerated",true},{"noMusic",true},{"noExport",true}}}};
    const auto shape=V::inspect(authority,doc);
    bool ok=check(shape.valid()&&shape.videos.size()==2&&!shape.videos.contains(excluded)&&shape.total==4000&&
        shape.voice==voice&&shape.caption==caption,"exact-disjoint-roles-and-scopes");
    const auto reject=[&](QJsonObject a,const char*tag){return check(!V::inspect(a,doc).valid(),tag);};
    auto wrong=authority;wrong["unknown"]=true;ok &= reject(wrong,"unknown-authority-field");
    wrong=authority;wrong["videos"]=QJsonObject{{vid1,QJsonArray{QJsonObject{{"startMs",0},{"endMs",6001}}}},{vid2,range2}};
    ok &= reject(wrong,"out-of-source-clock");
    wrong=authority;wrong["slots"]=QJsonArray{QJsonObject{{"assets",QJsonArray{vid1}}}};
    ok &= reject(wrong,"undisclosed-slot-universe");
    wrong=authority;wrong["slots"]=QJsonArray{QJsonObject{{"assets",QJsonArray{vid1,vid2,excluded}}}};
    ok &= reject(wrong,"ambient-bin-not-granted");
    auto a=authority.value("audio").toObject();a["assetId"]=vid1;wrong=authority;wrong["audio"]=a;
    ok &= reject(wrong,"cross-role-video-as-voice");
    a=authority.value("audio").toObject();a["durationMs"]=3900;wrong=authority;wrong["audio"]=a;
    ok &= reject(wrong,"not-full-fixed-voice");
    auto c=authority.value("caption").toObject();c["preserveAll"]=false;wrong=authority;wrong["caption"]=c;
    ok &= reject(wrong,"no-caption-rewrite");
    auto p=authority.value("protections").toObject();p["noMusic"]=false;wrong=authority;wrong["protections"]=p;
    ok &= reject(wrong,"no-extra-audio-role");
    wrong=authority;wrong["total"]=QJsonObject{{"mode","fixed"},{"ms",1000}};
    ok &= reject(wrong,"fixed-voice-outside-total");
    auto stale=doc;stale["revision"]=8;
    ok &= check(!V::inspect(authority,stale).valid(),"stale-document");
    // Real Store absence test: even a host-owned syntactically exact private
    // stage cannot qualify a fabricated/missing recognition pointer.
    QTemporaryDir tmp;if(!check(tmp.isValid(),"temporary-store"))return 1;
    Store store(tmp.path());store.saveDocument(doc);store.put("connections",cid,connection);
    const auto projectRoute=ProjectRoute::resolve(prompt,pid,store.list("projects"));
    if(!check(projectRoute.state==ProjectRoute::State::Active&&projectRoute.target==pid&&projectRoute.effective==prompt,"fixture-route"))return 1;
    const auto projectProof=ProjectRoute::certificate(projectRoute,pid,owner,prompt,doc);
    const QJsonObject ownerRow{{"id",owner},{"role","user"},{"text",prompt},{"status","running"},
        {"connectionId",cid},{"requestedModel","fixture"},{"ownerProjectRoute",projectProof},
        {V::authorityKey,authority},{V::routeKey,destination}};
    const QJsonObject job{{"id",jid},{"scope",pid},{"projectId",pid},{"messageId",owner},{"prompt",prompt},
        {"status","running"},{"stage",V::stage},{"requiresTimelineEdit",true},{"connectionId",cid},{"requestedModel","fixture"},
        {"ownerProjectRoute",projectProof},{V::authorityKey,authority},{V::routeKey,destination},{"commands",QJsonArray{}}};
    store.put("chat/"+pid,owner,ownerRow);store.put("jobs",jid,job);
    const auto monitor=std::make_shared<ProposalSourceProof::Monitor>();
    const auto lease=[&](const QJsonObject&current,const QJsonObject&document,const QJsonObject&actualOwner,const QJsonObject&actualJob){
        return current==authority&&document==doc&&actualOwner==ownerRow&&actualJob==job;
    };
    qunsetenv("ANTCUT_ROLE_COMPOSITION_UNIVERSE_ENABLE");
    ok &= check(!V::enabled()&&!V::freeze(store,authority,lease,monitor),"default-off");
    qputenv("ANTCUT_ROLE_COMPOSITION_UNIVERSE_ENABLE","1");
    qputenv("ANTCUT_ROLE_COMPOSITION_V2_ENABLE","1");
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE","1");
    ok &= check(V::enabled()&&!V::freeze(store,authority,lease,monitor),"missing-real-recognition-rejected");
    monitor->cancelled.store(true);
    ok &= check(!V::freeze(store,authority,lease,monitor),"canceled-before-discovery");
    ok &= check(store.get("documents",pid)==doc&&store.get("jobs",jid)==job&&
        store.get("chat/"+pid,owner)==ownerRow&&!store.hasRoundEdits(pid,jid),"zero-native-writes");
    return ok?0:1;
}
