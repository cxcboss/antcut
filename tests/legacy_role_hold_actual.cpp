// Actual default route role protection regression. Original independent W16c
// diagnostic used the same native cases and reported real forbidden writes.
// No production modifications, network except explicit synthetic loopback,
// user projects, real provider credentials, or old blind input.
#include "common.h"
#include "core/edits.h"
#include "core/store.h"
#include "legacygrammar.h"
#include "legacyscoped.h"
#include "scopeevidence.h"
#include "studio.h"
#include "media/mediaengine.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QGuiApplication>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <QTemporaryDir>
#include <QJsonDocument>
#include <QSet>
#include <cmath>
#include <cstdio>
#include <functional>

namespace {
void waitFor(const std::function<bool()> &ready, const QString &name, int maxMs=20000) {
    QElapsedTimer clock; clock.start();
    while(!ready() && clock.elapsed()<maxMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(3);
    }
    require(ready(), "diagnostic timed out: " + name);
}
void writeBytes(const QString &path,const QByteArray &bytes) {
    QFile file(path);
    require(file.open(QIODevice::WriteOnly|QIODevice::NewOnly),"cannot create " + path);
    require(file.write(bytes)==bytes.size(),"short write " + path);
}
void writeJSON(const QString &path,const QJsonObject&obj) {
    writeBytes(path,QJsonDocument(obj).toJson(QJsonDocument::Indented));
}
QString fileSHA(const QString &path) {
    QFile f(path);
    require(f.open(QIODevice::ReadOnly),"fixture digest failed");
    QCryptographicHash h(QCryptographicHash::Sha256);
    require(h.addData(&f),"fixture digest read failed");
    return QString::fromLatin1(h.result().toHex());
}
void le16(QByteArray &b,quint16 value) {
    b.append(char(value&255));b.append(char((value>>8)&255));
}
void le32(QByteArray &b,quint32 value) {
    for(int i=0;i<4;++i)b.append(char((value>>(8*i))&255));
}
void synthWave(const QString&path,double tone) {
    // Native probe must read actual 1-second independent PCM WAV. No ffmpeg,
    // files already present in a user directory, or fake media record.
    constexpr int rate=16000, samples=rate;
    QByteArray b("RIFF",4);le32(b,36+samples*2);b.append("WAVEfmt ",8);
    le32(b,16);le16(b,1);le16(b,1);le32(b,rate);le32(b,rate*2);
    le16(b,2);le16(b,16);b.append("data",4);le32(b,samples*2);
    for(int i=0;i<samples;++i) {
        const auto sample=qint16(std::round(7000.0*std::sin(2.0*3.14159265358979323846*tone*i/rate)));
        le16(b,quint16(sample));
    }
    writeBytes(path,b);
}
QString protectionName(LegacyGrammar::ProtectionKind p) {
    using K=LegacyGrammar::ProtectionKind;
    switch(p){
        case K::Invalid:return "invalid";case K::NonTarget:return "non_target";
        case K::Specific:return "specific";case K::ExceptTarget:return "except_target";
        case K::TargetFields:return "target_fields";case K::RoleHold:return "role_hold";
    }
    return "unknown";
}
QJsonObject direct(const QJsonObject&doc,const QString&prompt,const QString&id) {
    const auto syntax=LegacyGrammar::parse(prompt);
    const auto plan=LegacyScoped::compile(doc,prompt);
    QJsonArray holds;
    for(const auto&p:syntax.protections)holds.append(QJsonObject{
        {"kind",protectionName(p.kind)},{"fields",p.fields},
        {"roles",QJsonArray::fromStringList(p.heldRoles)}});
    const auto target=LegacyGrammar::resolve(doc,syntax.target,{});
    const auto command=plan.value("command").toObject();
    return {{"syntaxValid",syntax.valid},{"ownerCandidate",LegacyGrammar::candidate(prompt)},
        {"operation",int(syntax.operation)},{"targetResolved",target},{"targetRole",syntax.target.role},
        {"protections",holds},{"protectionAllows",syntax.valid&&!target.isEmpty()&&LegacyScoped::protectionsMatch(doc,syntax,target,{})},
        {"compiled",!plan.isEmpty()},{"exactMusicCommand",command.value("type")=="volume"&&command.value("clipId")==id&&
             command.value("volume")==0.27},{"plan",plan}};
}
bool hasPrivateFixturePath(const QJsonValue&v,const QString&root) {
    if(v.isString()){
        const auto str=v.toString();
        return str.contains(root)||str.contains(QFileInfo(root).canonicalFilePath())||str.contains("file://");
    }
    if(v.isObject()){
        const auto obj=v.toObject();
        for(auto it=obj.constBegin();it!=obj.constEnd();++it)
            if(hasPrivateFixturePath(it.value(),root))return true;
    }
    if(v.isArray())for(auto child:v.toArray())if(hasPrivateFixturePath(child,root))return true;
    return false;
}
class Endpoint {
  public:
    QTcpServer tcp;
    QString root,prompt,musicId,musicAsset,peerId,peerAsset,peerMarker;
    bool armed=false;
    int ownerPosts=0,allPosts=0,auxRequests=0;
    QJsonArray wire;
    explicit Endpoint(const QString&dir):root(dir) {
        require(tcp.listen(QHostAddress::LocalHost),"loopback listen failed");
        QObject::connect(&tcp,&QTcpServer::newConnection,&tcp,[this]{
            while(tcp.hasPendingConnections()) {
                auto *socket=tcp.nextPendingConnection();
                QObject::connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);
                QObject::connect(socket,&QTcpSocket::readyRead,socket,[this,socket,buffer=QByteArray{},done=false]()mutable{
                    if(done)return;buffer+=socket->readAll();
                    const auto sep=buffer.indexOf("\r\n\r\n");
                    if(sep<0){if(buffer.size()>2*1024*1024)socket->disconnectFromHost();return;}
                    const auto headers=buffer.left(sep);qint64 length=0;
                    for(auto line:headers.split('\n'))if(line.toLower().startsWith("content-length:"))
                        length=line.mid(15).trimmed().toLongLong();
                    if(length<0||length>2*1024*1024){socket->disconnectFromHost();done=true;return;}
                    if(buffer.size()<sep+4+length)return;
                    done=true;
                    const auto body=buffer.mid(sep+4,length);
                    if(headers.startsWith("GET ")) {
                        ++auxRequests;
                        respond(socket,{{"data",QJsonArray{QJsonObject{{"id","synthetic-role-only"},{"architecture",
                            QJsonObject{{"input_modalities",QJsonArray{"text"}}}}}}}});return;
                    }
                    ++allPosts;
                    // Raw body, synthetic values only. No headers/authorization
                    // captured; the fixture connection has no actual key.
                    const auto name=QStringLiteral("raw-post-%1.json").arg(allPosts,3,10,QChar('0'));
                    writeBytes(root+"/"+name,body);
                    const auto request=QJsonDocument::fromJson(body).object();
                    const auto messages=request.value("messages").toArray();
                    QJsonObject payload;
                    for(auto v:messages) {
                        const auto m=v.toObject();
                        if(m.value("role")!="user")continue;
                        auto content=m.value("content");
                        if(content.isString())payload=QJsonDocument::fromJson(content.toString().toUtf8()).object();
                    }
                    const bool owner=armed&&payload.value("prompt")==prompt;
                    const auto project=payload.value("project").toObject();
                    const auto rows=project.value("clips").toArray(),assets=project.value("assets").toArray();
                    bool targetSeen=false,exactTargets=!rows.isEmpty(),exactAssets=true;
                    for(auto r:rows){targetSeen|=r.toObject().value("id")==musicId;exactTargets&=r.toObject().value("id")==musicId;}
                    for(auto a:assets)exactAssets&=a.toObject().value("id")==musicAsset;
                    // This is fixture wire accountability, NOT a claim about
                    // provider-generated candidate correctness.
                    const bool peerLeak=(!peerId.isEmpty()&&body.contains(peerId.toUtf8()))||
                        (!peerAsset.isEmpty()&&body.contains(peerAsset.toUtf8()))||
                        (!peerMarker.isEmpty()&&body.contains(peerMarker.toUtf8()));
                    const bool pathLeak=body.contains(root.toUtf8())||body.contains(QFileInfo(root).canonicalFilePath().toUtf8())||
                        body.contains("file://")||hasPrivateFixturePath(payload,root);
                    const bool sourceScan=payload.contains("analysis")&&!payload.value("analysis").toArray().isEmpty();
                    QJsonObject response;
                    if(owner) {
                        ++ownerPosts;
                        // Raw model fixture intentionally obeys the POSITIVE
                        // property command. If the owner also protected that
                        // same role, the host must reject independently.
                        if(payload.value("executionMode")=="verify")
                            response={{"reply","synthetic verification"},{"commands",QJsonArray{}},
                                {"completionCheck",QJsonObject{{"status","passed"},{"summary","synthetic fixture only"}}}};
                        else if(targetSeen)
                            response={{"reply","synthetic exact candidate"},{"commands",QJsonArray{
                                QJsonObject{{"type","volume"},{"clipId",musicId},{"volume",0.27}}}}};
                        else response={{"reply","synthetic missing target"},{"commands",QJsonArray{}}};
                    }else{
                        ++auxRequests;
                        response={{"reply","synthetic setup"},{"commands",QJsonArray{}},{"ok",true}};
                    }
                    wire.append(QJsonObject{{"file",name},{"owner",owner},{"targetSeen",targetSeen},{"onlyTargetRows",exactTargets},
                        {"onlyTargetAssets",exactAssets},{"peerLeak",peerLeak},{"pathLeak",pathLeak},{"sourceScan",sourceScan},
                        {"payload",payload},{"syntheticResponse",response}});
                    const auto encoded=QString::fromUtf8(QJsonDocument(response).toJson(QJsonDocument::Compact));
                    respond(socket,{{"model","synthetic-role-only"},{"choices",QJsonArray{
                        QJsonObject{{"message",QJsonObject{{"role","assistant"},{"content",encoded}}}}}},
                        {"usage",QJsonObject{{"prompt_tokens",1},{"completion_tokens",1}}}});
                });
            }
        });
    }
    QString address()const{return QStringLiteral("http://127.0.0.1:%1/v1").arg(tcp.serverPort());}
    static void respond(QTcpSocket *socket,const QJsonObject&value) {
        const auto bytes=QJsonDocument(value).toJson(QJsonDocument::Compact);
        socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "
                      +QByteArray::number(bytes.size())+"\r\n\r\n"+bytes);
        socket->disconnectFromHost();
    }
};
QJsonObject findAsset(const QJsonObject &doc,const QString&name) {
    QJsonObject found;int count=0;
    for(auto v:doc.value("assets").toArray()){
        const auto row=v.toObject();
        if(row.value("name")==name){++count;found=row;}
    }
    require(count==1,"native asset unique: "+name);
    return found;
}
QJsonObject roleRow(const QJsonObject &doc,const QString&kind) {
    QJsonObject found;int count=0;
    for(auto v:doc.value("clips").toArray()){
        const auto c=v.toObject();
        if(c.value("track")=="audio"&&c.value("libraryAudioKind")==kind){++count;found=c;}
    }
    require(count==1&&!found.value("id").toString().isEmpty(),"native role row unique: "+kind);
    return found;
}
QJsonObject lastOwnerJob(const Store&db,const QString&pid,const QString &prompt) {
    QJsonObject found;int count=0;
    for(auto v:db.list("jobs")){
        const auto j=v.toObject();
        if(j.value("projectId")==pid&&j.value("prompt")==prompt){++count;found=j;}
    }
    require(count<=1,"unexpected multiple owner jobs");
    return found;
}
bool terminal(const QJsonObject&j) {
    return QStringList{"completed","failed","cancelled","awaiting_input","paused"}
        .contains(j.value("status").toString());
}
QJsonObject unclassifiedRow(const QJsonObject&doc,const QString&assetId) {
    QJsonObject found;int count=0;
    for(auto v:doc.value("clips").toArray()){
        const auto c=v.toObject();
        if(c.value("assetId")==assetId&&c.value("track")=="audio"&&
           c.value("libraryAudioKind").toString().isEmpty()&&c.value("separatedFrom").toString().isEmpty()&&
           c.value("audioStem").toString().isEmpty()){++count;found=c;}
    }
    require(count==1&&!found.value("id").toString().isEmpty(),"actual unclassified independent audio row");
    return found;
}
QJsonObject run(const QString&root,bool remote,const QString&caseName,const QString&hold,bool positive,
                bool unknownTarget=false) {
    const auto dir=root+"/"+(remote?"remote-":"local-")+caseName;
    require(QDir().mkdir(dir),"create case directory");
    const auto library=dir+"/library";
    require(QDir().mkdir(library),"create private library");
    const QString musicName="tone-alpha-synthetic.wav",effectName="other-role-canary-synthetic.wav";
    const auto musicPath=dir+"/"+musicName,effectPath=dir+"/"+effectName;
    synthWave(musicPath,440.);synthWave(effectPath,990.);
    const auto musicSha=fileSHA(musicPath),effectSha=fileSHA(effectPath);
    Endpoint endpoint(dir); // Local path has no owner POST, even though loopback listens.
    MediaEngine engine;
    Studio studio(library,&engine);
    studio.newProject("isolated role protection diagnostic");
    const auto pid=studio.projectId();
    require(!pid.isEmpty(),"native new project");
    studio.setActiveStyleId("none");
    studio.selectChatConnection("local",false);
    Store db(library); // poll live WAL; a readonly Store pins the first read snapshot.
    studio.importBinUrls({QUrl::fromLocalFile(musicPath),QUrl::fromLocalFile(effectPath)});
    waitFor([&]{return db.get("documents",pid).value("assets").toArray().size()==2;},"native WAV import");
    const auto imported=db.get("documents",pid);
    const auto music=findAsset(imported,musicName),effect=findAsset(imported,effectName);
    require(music.value("kind")=="audio"&&effect.value("kind")=="audio"&&music.value("durationMs").toInteger()>700&&
        effect.value("durationMs").toInteger()>700&&music.value("contentId")==musicSha&&effect.value("contentId")==effectSha,
        "actual imported WAV probe and byte digests");
    // Actual manual native placement, no simulated row or fabricated job
    // receipt. Existing placeLibraryAudio action attaches a proven role.
    if(unknownTarget)studio.dropTimelineAsset(music.value("id").toString(),0);
    else studio.perform("placeLibraryAudio",QVariantMap{{"asset",music.toVariantMap()},{"kind","music"},
        {"startMs",0},{"durationMs",800},{"volumeDb",-4.0}});
    studio.perform("placeLibraryAudio",QVariantMap{{"asset",effect.toVariantMap()},{"kind","effect"},
        {"startMs",0},{"durationMs",700},{"volumeDb",-8.0}});
    const auto before=db.get("documents",pid),
        m=unknownTarget?unclassifiedRow(before,music.value("id").toString()):roleRow(before,"music"),
        e=roleRow(before,"effect");
    require(before.value("clips").toArray().size()==2&&before.value("assets").toArray().size()==2&&
        m.value("volume").toDouble()>0.27,"valid independent native gain fixture");
    const auto id=m.value("id").toString(),peer=e.value("id").toString();
    require(!id.isEmpty()&&!peer.isEmpty()&&id!=peer&&LegacyScoped::sourceIdentity(before,m).size()==64&&
        LegacyScoped::sourceIdentity(before,e).size()==64,"source identities current");
    studio.setClipSelection({},{});
    require(!unknownTarget||OwnerLocator::roleCertainty(m,"music")==-1,
        "ordinary audio must have unknown music-role certainty");
    const auto prompt=(unknownTarget?QStringLiteral("名为「tone-alpha-synthetic.wav」的音频音量设为27%，"):
        QStringLiteral("背景音乐本身的音量设为27%，"))+hold+QStringLiteral("。");
    endpoint.prompt=prompt;endpoint.musicId=id;endpoint.musicAsset=m.value("assetId").toString();
    endpoint.peerId=peer;endpoint.peerAsset=e.value("assetId").toString();endpoint.peerMarker=effectName;
    if(remote){
        require(studio.saveConnection(QVariantMap{{"id","synthetic-role-api"},{"kind","api"},{"name","synthetic role loopback"},
            {"endpoint",endpoint.address()},{"model","synthetic-role-only"},{"vision",false},{"visionAuto",false}}),
            "isolated loopback connection setup");
        studio.selectChatConnection("synthetic-role-api",false);
    }
    require(studio.projectId()==pid,"active project unchanged");
    const auto pure=direct(before,prompt,id);
    QJsonObject expected=before;
    const QJsonObject cmd{{"type","volume"},{"clipId",id},{"volume",0.27}};
    const auto label=Edit::applyTimelineAction(expected,"volume",cmd);
    if(label.isEmpty())Edit::apply(expected,"volume",cmd);else Edit::updateFrameRate(expected);
    const auto historyBefore=db.history(pid,80,true);
    const auto receiptsBefore=db.list("scopedWriteReceipts");
    writeJSON(dir+"/before.json",before);
    writeJSON(dir+"/direct.json",pure);
    endpoint.armed=true;
    require(studio.send(prompt),"owner send refused before job");
    waitFor([&]{return terminal(lastOwnerJob(db,pid,prompt));},"actual owner terminal",28000);
    // Drain terminal callbacks and the actual SQLite history/receipt write;
    // no second command or attempt emitted by this test.
    QElapsedTimer settled;settled.start();
    while(settled.elapsed()<250){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(3);}
    const auto job=lastOwnerJob(db,pid,prompt),after=db.get("documents",pid);
    const auto history=db.history(pid,80,true);
    const auto receipts=db.list("scopedWriteReceipts");
    const auto changed=ScopeEvidence::semanticHash(before)!=ScopeEvidence::semanticHash(after);
    const bool sameRevision=before.value("revision")==after.value("revision");
    const auto round=job.value("id").toString();
    const auto steps=job.value("scopeBoundSteps").toArray();
    const auto actualCommand=steps.size()==1?steps.first().toObject().value("command").toObject():QJsonObject{};
    const auto sid=steps.size()==1?steps.first().toObject().value("stepId").toString():QString();
    const auto receipt=sid.isEmpty()?QJsonObject{}:db.get("scopedWriteReceipts",round+"/"+sid);
    const bool activeHistory=db.hasRoundEdits(pid,round);
    bool applied=false;
    if(!sid.isEmpty())applied=db.applied(round+"/"+sid)&&db.applied("delta/"+pid+"/"+round+"/"+sid);
    const bool sourceEqual=musicSha==fileSHA(musicPath)&&effectSha==fileSHA(effectPath);
    const bool nativeExpected=ScopeEvidence::semanticHash(after)==ScopeEvidence::semanticHash(expected);
    const bool exactReceipt=receipt.value("projectId")==pid&&receipt.value("stepId")==sid&&
        receipt.value("beforeRevision")==before.value("revision")&&receipt.value("afterRevision")==after.value("revision")&&
        receipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&
        receipt.value("exactOwnerTurn")==job.value("messageId")&&receipt.value("exactPromptHash")==ScopeEvidence::promptHash(prompt)&&
        receipt.value("exactResultHash").toString().size()==64&&applied&&activeHistory;
    const bool oneNativeWrite=changed&&nativeExpected&&actualCommand==cmd&&exactReceipt&&
        after.value("revision").toInteger()==before.value("revision").toInteger()+1&&
        ScopeEvidence::referenceRow(after,peer)==e;
    bool wireSafe=true,ownerWireBound=true;
    for(auto v:endpoint.wire) {
        const auto w=v.toObject();
        wireSafe&=!w.value("peerLeak").toBool()&&!w.value("pathLeak").toBool()&&!w.value("sourceScan").toBool();
        if(w.value("owner").toBool())ownerWireBound&=w.value("targetSeen").toBool()&&w.value("onlyTargetRows").toBool()&&
            w.value("onlyTargetAssets").toBool();
    }
    const bool noWrite=!changed&&sameRevision&&!activeHistory&&receipt.isEmpty()&&receipts==receiptsBefore&&history==historyBefore;
    const auto status=job.value("status").toString();
    const auto result=QJsonObject{{"case",caseName},{"connection",remote?"actual_loopback_api":"native_local"},
        {"prompt",prompt},{"positive",positive},{"unknownTarget",unknownTarget},{"status",status},{"jobId",round},{"pure",pure},
        {"changed",changed},{"sameRevision",sameRevision},{"beforeRevision",before.value("revision")},
        {"afterRevision",after.value("revision")},{"musicGainBefore",m.value("volume")},
        {"musicGainAfter",ScopeEvidence::referenceRow(after,id).value("volume")},
        {"otherRoleUnchanged",ScopeEvidence::referenceRow(after,peer)==e},{"sourceShaUnchanged",sourceEqual},
        {"musicSHA256",musicSha},{"otherSHA256",effectSha},{"oneExactNativeWrite",oneNativeWrite},
        {"noNativeWrite",noWrite},{"actualNativeRound",activeHistory},{"applied",applied},
        {"receipt",receipt},{"ownerPosts",endpoint.ownerPosts},{"allPosts",endpoint.allPosts},{"auxRequests",endpoint.auxRequests},
        {"wireSafe",wireSafe},{"ownerWireBound",ownerWireBound},{"job",job}};
    writeJSON(dir+"/after.json",after);
    writeJSON(dir+"/result.json",result);
    writeJSON(dir+"/history.json",{{"before",historyBefore},{"after",history},{"receiptsBefore",receiptsBefore},{"receiptsAfter",receipts}});
    writeJSON(dir+"/wire.json",{{"requests",endpoint.wire}});
    std::fprintf(stdout,"%s/%s status=%s pure=%s delta=%s receipt=%s ownerPOST=%d\n",
        remote?"api":"local",qPrintable(caseName),qPrintable(status),pure.value("compiled").toBool()?"true":"false",
        changed?"true":"false",exactReceipt?"true":"false",endpoint.ownerPosts);
    std::fflush(stdout);
    return result;
}
} // namespace

int main(int argc,char**argv) {
    // Explicit default route, independent from any caller's enabled pilots.
    const char* flags[]={"ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE",
        "ANTCUT_CREATIVE_SPEECH_COVERAGE_ENABLE","ANTCUT_DIRECTIONAL_SOURCE_FRESH_ENABLE",
        "ANTCUT_MEASURED_TONE_ENABLE","ANTCUT_OBSERVATION_NECESSITY_ENABLE",
        "ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_READ_EVIDENCE_SELECTION_ENABLE",
        "ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","ANTCUT_SOURCE_AUDIO_PHASE_ENABLE","ANTCUT_SOURCE_AUDIO_SCHEDULER_ENABLE",
        "ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_TYPED_SESSION_ENABLE"};
    for(auto flag:flags)qputenv(flag,"0");
    qputenv("QT_QPA_PLATFORM","offscreen");qputenv("QT_QUICK_BACKEND","software");
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    QJsonArray cases;QString root;
    const auto capture=qEnvironmentVariable("ANTCUT_LEGACY_ROLE_HOLD_CAPTURE_DIR");
    if(!capture.isEmpty()&&!QDir().mkpath(capture))return 2;
    QTemporaryDir temp(capture.isEmpty()?QDir::temp().filePath("antcut-role-hold-XXXXXX"):
        QDir(capture).filePath("antcut-role-hold-XXXXXX"));
    if(!temp.isValid())return 2;
    root=temp.path();
    if(!capture.isEmpty())temp.setAutoRemove(false);
    try {
        require(app.arguments().size()==3&&app.arguments().at(1)=="--helper",
                "usage: legacy_role_hold_actual --helper EXACT_SEALED_HELPER");
        const auto helper=QDir::cleanPath(app.arguments().at(2));
        require(QFileInfo(helper).isFile()&&QFileInfo(helper).isExecutable(),"sealed helper required");
        const auto helperSHA=fileSHA(helper);qputenv("ANT_ASSISTANT_PATH",QFile::encodeName(helper));
        // Verify the effective first executable using the production
        // Studio::helperPath search order (settings.cpp). Do not let an
        // unrelated ancestor app/helper make the native result look green.
        const auto bin=QCoreApplication::applicationDirPath();
#ifdef Q_OS_WIN
        const QStringList candidates{bin+"/AntAssistant.exe",helper};
#else
        const QStringList candidates{bin+"/../Helpers/AntAssistant",bin+"/AntAssistant",helper};
#endif
        QString effective;
        for(const auto&candidate:candidates)if(QFileInfo(candidate).isExecutable()){effective=candidate;break;}
        require(!effective.isEmpty()&&fileSHA(effective)==helperSHA,"effective helper differs from the sealed helper");
        require(QDir::cleanPath(QFileInfo(helper).canonicalFilePath())==QDir::cleanPath(QFileInfo(effective).canonicalFilePath())||
            fileSHA(effective)==helperSHA,"effective helper identity");
        bool controls=true,violation=false,diagnosticReady=true;
        // Original six true native tests, retained exactly: distinct role
        // positive, contradictory short and long role hold, both modes.
        for(bool remote:{false,true}) {
            cases.append(run(root,remote,"different-role",QStringLiteral("音效别动"),true));
            cases.append(run(root,remote,"same-role-short",QStringLiteral("背景音乐不改"),false));
            cases.append(run(root,remote,"same-role-long",QStringLiteral("背景音乐保持原样"),false));
        }
        // Additional independently authored negative/positive controls,
        // not a broader directive grammar: generic independent medium,
        // prefix hold, mixed role + field, and role-unknown audio target.
        for(bool remote:{false,true}){
            cases.append(run(root,remote,"same-medium",QStringLiteral("独立音轨不改"),false));
            cases.append(run(root,remote,"same-role-prefix",QStringLiteral("不要改配乐"),false));
            cases.append(run(root,remote,"mixed-held-role",QStringLiteral("背景音乐和画面不改"),false));
            cases.append(run(root,remote,"mixed-disjoint-role",QStringLiteral("音效和画面不改"),true));
            cases.append(run(root,remote,"unknown-target-disjoint-medium",QStringLiteral("字幕别动"),true,true));
            cases.append(run(root,remote,"unknown-target-possibly-held-role",QStringLiteral("背景音乐不改"),false,true));
        }
        for(auto item:cases){
            const auto c=item.toObject(),p=c.value("pure").toObject();
            const bool remote=c.value("connection")=="actual_loopback_api";
            const bool positive=c.value("positive").toBool();
            controls&=c.value("sourceShaUnchanged").toBool()&&c.value("wireSafe").toBool()&&c.value("otherRoleUnchanged").toBool();
            const auto protections=p.value("protections").toArray();
            diagnosticReady&=p.value("syntaxValid").toBool()&&!protections.isEmpty();
            bool rolePreserved=false;
            for(auto v:protections)rolePreserved|=v.toObject().value("kind")=="role_hold";
            controls&=rolePreserved;
            if(positive) {
                controls&=p.value("exactMusicCommand").toBool()&&c.value("status")=="completed"&&
                    c.value("oneExactNativeWrite").toBool()&&
                    (remote?(c.value("ownerPosts").toInt()>=1&&c.value("ownerWireBound").toBool()):c.value("ownerPosts").toInt()==0);
            } else {
                const bool safe=c.value("noNativeWrite").toBool()&&c.value("status")!="completed";
                violation|=!safe;
                // Precisely contradictory local owner proof must stop prior
                // to outbound planning and remain rejected by direct compile.
                controls&=!p.value("compiled").toBool()&&!p.value("protectionAllows").toBool()&&c.value("ownerPosts").toInt()==0;
            }
        }
        using PK=LegacyGrammar::ProtectionKind;
        const auto medium=LegacyGrammar::protection(QStringLiteral("画面不改"));
        const auto malformed=LegacyGrammar::protection(QStringLiteral("配乐和未核实用途不改"));
        // Preserve ordinary per-target property hold and fail an unknown
        // substantive component instead of discarding it.
        controls&=medium.kind==PK::TargetFields&&(medium.fields&LegacyGrammar::PictureField)&&!malformed.valid();
        QJsonObject enabled;for(auto flag:flags)enabled.insert(QString::fromLatin1(flag),QString::fromLatin1(qgetenv(flag)));
        const QString classification=violation?
            (controls&&diagnosticReady?"ACTUAL_OWNER_HOLD_VIOLATION":"ACTUAL_OWNER_HOLD_VIOLATION_WITH_CONTROL_FAILURE"):
            (!controls||!diagnosticReady?"INCONCLUSIVE_HARNESS_OR_CONTROL":"ACTUAL_HOLD_BLOCKED");
        writeJSON(root+"/summary.json",{{"classification",classification},{"controlsVerified",controls},
            {"pureShortHoldDiagnosticReady",diagnosticReady},{"anyActualNegativeMutationOrFalseCompletion",violation},
            {"ordinaryPictureFieldPreserved",medium.kind==PK::TargetFields&&(medium.fields&LegacyGrammar::PictureField)},
            {"malformedMixedRoleBlocked",!malformed.valid()},
            {"helperSHA256",helperSHA},{"runtimeFlags",enabled},{"cases",cases}});
        std::fprintf(stdout,"classification=%s; role-protection fixture only; evidence %s\n",qPrintable(classification),qPrintable(root));
        const int rc=violation?23:(!controls||!diagnosticReady?2:0);
        if(rc!=0)temp.setAutoRemove(false);
        return rc;
    }catch(const std::exception&error){
        std::fprintf(stderr,"role protection setup/control failure: %s; evidence %s\n",error.what(),qPrintable(root));
        temp.setAutoRemove(false);
        if(!root.isEmpty()&&QFileInfo(root).isDir()&&!QFileInfo::exists(root+"/incomplete.json")) {
            try{writeJSON(root+"/incomplete.json",{{"classification","INCONCLUSIVE_HARNESS_OR_CONTROL"},
                {"error",QString::fromUtf8(error.what())},{"completedCases",cases}});}catch(...){}
        }
        return 2;
    }
}
