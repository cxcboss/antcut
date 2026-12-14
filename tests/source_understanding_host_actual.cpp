// Independently authored native Studio manual-source fixture, not planner
// gold. Existing portable synthetic speech WAV must be explicitly supplied
// and verified by the supervisor (ANTCUT_OPTIONAL_VOICE_SYNTH_WAV/SHA).
// Requires actual v1 helper, local Whisper runtime/models, FFprobe/FFmpeg.
// No user files, online provider, or plan/commands are allowed.
#include "common.h"
#include "studio.h"
#include "core/analysisinput.h"
#include "core/sourceanalysis.h"
#include "core/sourceunderstanding.h"
#include "media/mediaengine.h"
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QProcess>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include "media/audiotiming.h"
#include "media/sourceaudiocache.h"
#include <iostream>

namespace {
// Dedicated raw capture fixture. The older chat_routing Endpoint reads
// mutable QJsonObject["timeline"] for planner routing, materializing null
// keys not seen on the actual visual wire. This endpoint never mutates
// parsed request objects and independently binds each native JPEG request.
class Endpoint {
public:
    QTcpServer server;
    QStringList models;
    QJsonObject lastPlan;
    QByteArray lastRaw;
    int imageCount=0,textCount=0;
    bool captureImages=false;
    QList<QImage> lastImages;
    QTcpSocket *pending=nullptr;
    // Opt-in synthetic fixture check; keep only bool, never a header/key.
    std::function<bool(const QByteArray&)> authorizationCheck;
    QList<bool> authorizationMatches;
    std::function<bool(const QByteArray&)> privateBodyCheck;
    Endpoint(){
        require(server.listen(QHostAddress::LocalHost),server.errorString());
        QObject::connect(&server,&QTcpServer::newConnection,&server,[this]{
            auto socket=server.nextPendingConnection();
            QObject::connect(socket,&QTcpSocket::readyRead,socket,[this,socket,buffer=QByteArray()]()mutable{
                buffer+=socket->readAll();const auto end=buffer.indexOf("\r\n\r\n");
                if(end<0)return;
                const auto headers=buffer.left(end).split('\n');int length=0;
                for(const auto &header:headers)if(header.toLower().startsWith("content-length:"))length=header.mid(15).trimmed().toInt();
                if(buffer.size()<end+4+length)return;
                if(headers.front().startsWith("GET ")){
                    const QJsonArray catalog{QJsonObject{{"id","image-model"},{"modalities",QJsonObject{{"input",QJsonArray{"text","image"}}}}}};
                    write(socket,{{"data",catalog}});return;
                }
                if(authorizationCheck){
                    int count=0;bool match=false;
                    for(const auto& header:headers)if(header.toLower().startsWith("authorization:")){
                        ++count;match=authorizationCheck(header.mid(14).trimmed());
                    }
                    authorizationMatches.append(count==1&&match);
                }
                lastRaw=buffer.mid(end+4,length);
                if(privateBodyCheck)require(privateBodyCheck(lastRaw),"private fixture credential excluded from capture");
                const auto payload=QJsonDocument::fromJson(lastRaw).object();
                models.append(payload.value("model").toString());
                const auto cap=qEnvironmentVariable("ANTCUT_SOURCE_UNDERSTANDING_CAPTURE");
                if(!cap.isEmpty()){
                    require(QDir().mkpath(cap),"cannot create private fixture capture");
                    QFile wire(QDir(cap).filePath(QString("post-%1.json").arg(models.size())));
                    require(wire.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&wire.write(lastRaw)==lastRaw.size(),"cannot preserve actual visual wire");
                }
                const auto messages=payload.value("messages").toArray();
                const auto content=messages.isEmpty()?QJsonArray{}:messages.last().toObject().value("content").toArray();
                lastPlan={};imageCount=0;textCount=0;lastImages.clear();
                for(auto part:content){
                    const auto piece=part.toObject();
                    if(piece.value("type")=="text"){
                        ++textCount;lastPlan=QJsonDocument::fromJson(piece.value("text").toString().toUtf8()).object();
                    }else if(piece.value("type")=="image_url"){
                        ++imageCount;
                        const auto uri=piece.value("image_url").toObject().value("url").toString().toLatin1();
                        if(captureImages)lastImages.append(QImage::fromData(QByteArray::fromBase64(uri.mid(uri.indexOf(',')+1)),"JPEG"));
                    }
                }
                pending=socket;
            });
        });
    }
    QString url()const{return QString("http://127.0.0.1:%1/v1/chat/completions?revision=2").arg(server.serverPort());}
    static void write(QTcpSocket *socket,const QJsonObject &value){
        const auto bytes=QJsonDocument(value).toJson(QJsonDocument::Compact);
        socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "+
            QByteArray::number(bytes.size())+"\r\n\r\n"+bytes);
        socket->disconnectFromHost();
    }
    void answer(int input,int cached,QString content){
        require(pending,"no pending native visual request");
        write(pending,{{"choices",QJsonArray{QJsonObject{{"message",QJsonObject{{"content",content}}}}}},
            {"usage",QJsonObject{{"prompt_tokens",input},{"completion_tokens",3},{"prompt_cache_hit_tokens",cached}}}});
        pending=nullptr;
    }
};
void wait(const std::function<bool()> &done,const QString &label,int limit=240000) {
    QElapsedTimer timer;timer.start();
    while(!done()){
        require(timer.elapsed()<limit,QStringLiteral("源理解等待超时 · ")+label);
        QCoreApplication::processEvents(QEventLoop::AllEvents,20);
        QThread::msleep(4);
    }
}
bool terminal(const QJsonObject &j) {
    return QStringList{"completed","failed","cancelled","paused","awaiting_input"}.contains(j.value("status").toString());
}
QString sha(const QString &path) {return SourceAudioCache::fileDigest(path);}
QSet<QString> jobIds(Store &db) {
    QSet<QString> out;
    for(auto value:db.list("jobs"))out.insert(value.toObject().value("id").toString());
    return out;
}
QString recognize(Studio &studio,Store &db,const QString &pid,const QString &aid) {
    const auto before=jobIds(db);
    studio.reidentifyAsset(aid);
    QString id;
    wait([&]{
        for(auto value:db.list("jobs")){
            const auto j=value.toObject();const auto candidate=j.value("id").toString();
            if(!before.contains(candidate)&&j.value("scope")==pid&&j.value("analysisOnly")==true&&
               j.value("analysisRequest").toObject().value("assetId")==aid){id=candidate;return true;}
        }
        return false;
    },"explicit native recognition job",30000);
    return id;
}
void answerVisual(Endpoint &ep,const QString &color,const QString &privateDigest,const QString &sourcePath) {
    require(ep.pending&&ep.imageCount>0&&ep.lastImages.size()==ep.imageCount,"actual nonempty JPEG upload required");
    const auto frames=ep.lastPlan.value("frames").toArray();
    require(ep.textCount==1&&ep.lastPlan.size()==1&&frames.size()==ep.imageCount,"visual payload must contain only current sample plan");
    const auto raw=QJsonDocument(ep.lastPlan).toJson(QJsonDocument::Compact);
    require(!ep.lastRaw.contains(privateDigest.toUtf8())&&!ep.lastRaw.contains(sourcePath.toUtf8())&&
        !raw.contains(privateDigest.toUtf8())&&!raw.contains(sourcePath.toUtf8())&&
        !raw.contains("speech")&&!raw.contains("transcript")&&!raw.contains("profile"),"private source/ASR crossed visual wire");
    QJsonArray observations;
    for(qsizetype k=0;k<frames.size();++k){
        const auto row=frames.at(k).toObject();
        const auto start=row.value("startMs").toInteger(-1),end=row.value("endMs").toInteger(-1),at=row.value("sampleMs").toInteger(-1);
        require(row.size()==4&&row.value("frameId").isString()&&start>=0&&at>=start&&at<end&&end<=6000,
            "outgoing frame not exact current source window");
        const auto img=ep.lastImages.at(k);
        require(!img.isNull(),"invalid actual visual input");
        const auto pixel=img.pixelColor(img.width()/2,img.height()/2);
        const auto correct=color=="blue"?pixel.blue()>pixel.red()+70&&pixel.blue()>pixel.green()+70:
            pixel.red()>pixel.blue()+70&&pixel.red()>pixel.green()+70;
        require(correct,"unselected peer pixels sent to vision");
        observations.prepend(QJsonObject{{"frameId",row.value("frameId")},{"scene",color+" frame"},
            {"events",QJsonArray{}},{"visibleText",QJsonArray{}}});
    }
    ep.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"frames",observations}}).toJson(QJsonDocument::Compact)));
}
QString makeVideo(const QTemporaryDir &tmp,const QString &name,const QString &color,const QString &wav={},bool twoAudio=false) {
    const auto output=tmp.filePath(name+".mp4"),tool=AudioTiming::executable("ffmpeg");
#ifdef Q_OS_WIN
    constexpr auto encoder="libopenh264";
#else
    constexpr auto encoder="libx264";
#endif
    QStringList args{"-nostdin","-v","error","-f","lavfi","-i",
        "color="+color+":s=160x90:r=25:d=6"};
    if(!wav.isEmpty())args+=QStringList{"-i",wav};
    args+=QStringList{"-map","0:v:0"};
    if(!wav.isEmpty()){
        args+=QStringList{"-map","1:a:0"};
        if(twoAudio)args+=QStringList{"-map","1:a:0"};
        args+=QStringList{"-af","apad","-c:a","aac"};
    }
    args+=QStringList{"-t","6","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p",output};
    require(!tool.isEmpty()&&QProcess::execute(tool,args)==0,"synthetic source generation failed");
    return QFileInfo(output).canonicalFilePath();
}
void checkNoWrite(Store &db,const QString &pid,const QString &id,const QJsonObject &original,
                  const QString &path,const QString &digest) {
    const auto now=db.get("documents",pid);
    require(now.value("revision")==original.value("revision")&&now.value("clips")==original.value("clips")&&
        now.value("assets")==original.value("assets")&&now.value("name")==original.value("name")&&
        !db.hasRoundEdits(pid,id)&&sha(path)==digest,"manual recognition modified project/source");
}
QJsonObject queryCurrent(Store &db,const QString &pid,const QJsonObject &job,const QString &aid,
    const QString &path,const QString &digest) {
    const auto stored=job.value("sourceUnderstanding").toObject();
    const auto ref=stored.value("rawRef").toString();
    const auto raw=db.get(SourceAnalysis::dataSpace,ref);
    require(ref==digest+"/"+SourceUnderstanding::hash(raw)&&stored.value("digest")==digest&&
        stored.value("assetId")==aid&&stored.value("pointQueryVerified")==true,
        "actual immutable source evidence link missing");
    const auto rawSpeech=raw.value("audio").toObject().value("speech").toArray();
    require(!rawSpeech.isEmpty(),"true local ASR receipt lost all cues");
    for(auto v:rawSpeech){const auto cue=v.toObject();
        require(cue.value("origin")=="local_asr"&&
            (!cue.contains("uncertain")||cue.value("uncertain").isBool()),"native optional uncertainty malformed");}
    const auto ranges=stored.value("ranges").toArray();
    const auto profile=stored.value("profile").toObject();
    const auto chunk=stored.value("chunk").toString();
    require(SourceUnderstanding::profileValid(profile)&&SourceUnderstanding::fingerprint(chunk)&&
        db.get(SourceUnderstanding::chunkSpace,chunk).value("rawRef")==ref,"persistent current chunk absent");
    // Fixture validates fresh actual source, current project asset and true
    // durable owner turn, before giving native Store any query authority.
    const auto owner=job.value("messageId").toString();
    auto current=[&]{
        const auto doc=db.get("documents",pid);const auto rows=doc.value("assets").toArray();
        int count=0;for(auto v:rows){const auto a=v.toObject();if(a.value("id")==aid&&QFileInfo(a.value("path").toString()).canonicalFilePath()==path)++count;}
        return doc.value("id")==pid&&count==1&&sha(path)==digest&&
            db.get("chat/"+pid,owner).value("role")=="user"&&
            db.get("jobs",job.value("id").toString()).value("sourceUnderstanding")==stored;
    };
    SourceUnderstanding::Grant grant{pid,owner,aid,digest,profile,ranges,{ref},current};
    const auto all=SourceUnderstanding::query(db,grant,{SourceUnderstanding::Mode::Range,0,6000,{},0});
    const auto frames=all.value("frames").toArray();
    require(all.value("status")=="observations_only"&&!frames.isEmpty()&&!all.value("speech").toArray().isEmpty(),
        "query did not return actual independent ASR and visual source observations");
    const auto time=frames.first().toObject().value("sampleMs").toInteger(-1);
    const auto point=SourceUnderstanding::query(db,grant,{SourceUnderstanding::Mode::Point,time,0,{},0});
    require(point.value("nearestVisual").toObject().value("sampleMs")==time,"point query not actual sample");
    const auto projected=QJsonDocument(all).toJson(QJsonDocument::Compact);
    require(!projected.contains(path.toUtf8())&&!projected.contains(digest.toUtf8())&&!projected.contains(ref.toUtf8()),
        "private source data escaped query");
    auto denied=grant;denied.currentRawRefs.clear();
    require(SourceUnderstanding::query(db,denied,{SourceUnderstanding::Mode::Range,0,6000,{},0}).value("status")=="unknown",
        "unauthorized raw reference returned evidence");
    denied=grant;denied.current=[] {return false;};
    require(SourceUnderstanding::query(db,denied,{SourceUnderstanding::Mode::Point,time,0,{},0}).value("status")=="unavailable",
        "stale grant returned evidence");
    return all;
}
}
int main(int argc,char **argv) {
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");
    qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","1");
    try{
        QTemporaryDir tmp;require(tmp.isValid(),"isolated fixture unavailable");
        const auto wav=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_WAV");
        const auto expectedWav=qEnvironmentVariable("ANTCUT_OPTIONAL_VOICE_SYNTH_SHA");
        require(SourceUnderstanding::fingerprint(expectedWav)&&sha(wav)==expectedWav,"verified synthetic speech fixture required");
        const auto selectedPath=makeVideo(tmp,"selected-blue","blue",wav),peerPath=makeVideo(tmp,"peer-red","red"),
            ambiguousPath=makeVideo(tmp,"two-audio","red",wav,true);
        const auto selectedDigest=sha(selectedPath),peerDigest=sha(peerPath),ambiguousDigest=sha(ambiguousPath);
        require(SourceUnderstanding::fingerprint(selectedDigest)&&SourceUnderstanding::fingerprint(peerDigest)&&
            SourceUnderstanding::fingerprint(ambiguousDigest),"synthetic source sha missing");
        const auto root=tmp.filePath("library");
        QString pid,aid,peer,ambiguous,positiveId;
        QJsonObject original,positive;
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);Endpoint ep;ep.captureImages=true;
            studio.newProject("source understanding native fixture");pid=studio.projectId();
            studio.importUrls({QUrl::fromLocalFile(selectedPath),QUrl::fromLocalFile(peerPath),QUrl::fromLocalFile(ambiguousPath)});
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==3;},"actual import");
            original=db.get("documents",pid);
            for(auto value:original.value("assets").toArray()){
                const auto a=value.toObject();const auto path=a.value("path").toString();
                if(QFileInfo(path).canonicalFilePath()==selectedPath)aid=a.value("id").toString();
                if(QFileInfo(path).canonicalFilePath()==peerPath)peer=a.value("id").toString();
                if(QFileInfo(path).canonicalFilePath()==ambiguousPath)ambiguous=a.value("id").toString();
            }
            require(!aid.isEmpty()&&!peer.isEmpty()&&!ambiguous.isEmpty(),"actual imported asset identity missing");
            require(studio.saveConnection({{"id","source-understanding-loopback"},{"name","isolated v1 fixture"},{"kind","api"},
                {"model","image-model"},{"visionModel","image-model"},{"vision",true},{"visionAuto",false},
                {"endpoint",ep.url().section('?',0,0)}}),studio.error());
            studio.setActiveConnectionId("source-understanding-loopback");
            const QJsonArray ranges{QJsonObject{{"startMs",0},{"endMs",6000}}};
            // Seed an immutable legacy observation in the fixture, proving a
            // v1 result doesn't replace the old current v2 path/index/facts.
            const QJsonObject legacy{{"segments",QJsonArray{QJsonObject{{"startMs",0},{"endMs",6000},
                {"sampleMs",1000},{"description","legacy fixture"}}}}};
            const auto legacyRef=SourceAnalysis::save(db,selectedDigest,ranges,legacy,"legacy-fixture",
                analysisFileSignature(selectedPath),true,false);
            const auto legacyLookup=SourceAnalysis::lookup(db,selectedDigest,ranges);
            const auto oldFacts=db.get(SourceAnalysis::factsSpace,selectedPath);
            const auto initialCount=db.count(SourceUnderstanding::chunkSpace);
            const auto sourceRows=original.value("assets").toArray();
            const auto targetIndex=indexOfId(sourceRows,aid);
            const auto persistedTarget=sourceRows.at(targetIndex).toObject();
            const auto visibleRows=QJsonArray::fromVariantList(studio.assets());
            const auto visibleTarget=visibleRows.at(indexOfId(visibleRows,aid)).toObject();
            auto normalized=visibleTarget;
            for(const auto &key:{"proxyPath","proxyError","proxyState"})normalized.remove(key);
            require(!visibleTarget.value("proxyState").toString().isEmpty()&&visibleTarget!=persistedTarget&&
                normalized==persistedTarget,"actual transient proxy difference not reproduced");
            // Same-revision current-target substitution in this synthetic DB
            // cannot be hidden by ignoring preview-only metadata.
            auto tampered=original;auto tamperedRows=sourceRows;auto changedTarget=persistedTarget;
            changedTarget["path"]=peerPath;tamperedRows[targetIndex]=changedTarget;tampered["assets"]=tamperedRows;
            db.put("documents",pid,tampered);
            const auto idsBefore=jobIds(db);const auto postsBefore=ep.models.size();
            studio.reidentifyAsset(aid);
            QCoreApplication::processEvents(QEventLoop::AllEvents,50);
            require(studio.error()==QStringLiteral("素材范围待核对，请重新选择。")&&jobIds(db)==idsBefore&&
                ep.models.size()==postsBefore&&db.get("documents",pid)==tampered&&
                db.count(SourceUnderstanding::chunkSpace)==initialCount&&sha(selectedPath)==selectedDigest&&sha(peerPath)==peerDigest,
                "same-revision target substitution escaped recognition fence");
            db.put("documents",pid,original);
            positiveId=recognize(studio,db,pid,aid);
            wait([&]{if(ep.pending)answerVisual(ep,"blue",selectedDigest,selectedPath);
                positive=db.get("jobs",positiveId);return terminal(positive);},"actual ASR→visual→durable source");
            require(positive.value("status")=="completed","manual recognition did not complete: "+positive.value("error").toString());
            require(db.count(SourceUnderstanding::chunkSpace)==initialCount+1&&
                SourceAnalysis::lookup(db,selectedDigest,ranges)==legacyLookup&&
                db.get(SourceAnalysis::dataSpace,legacyRef)==legacy&&db.get(SourceAnalysis::factsSpace,selectedPath)==oldFacts,
                "v1 polluted generic v2 recognition");
            checkNoWrite(db,pid,positiveId,original,selectedPath,selectedDigest);
            queryCurrent(db,pid,positive,aid,selectedPath,selectedDigest);
            // A real no-audio source can retain visual observations without
            // inventing a transcript or a stream selection.
            const auto noAudio=recognize(studio,db,pid,peer);
            wait([&]{if(ep.pending)answerVisual(ep,"red",peerDigest,peerPath);
                return terminal(db.get("jobs",noAudio));},"visual-only actual source");
            const auto noAudioJob=db.get("jobs",noAudio),noAudioStored=noAudioJob.value("sourceUnderstanding").toObject();
            require(noAudioJob.value("status")=="completed"&&noAudioStored.value("audioStatus")=="no_audio_track"&&
                noAudioStored.value("profile").toObject().value("audioStream").isNull()&&
                db.get(SourceAnalysis::dataSpace,noAudioStored.value("rawRef").toString()).value("audio").toObject().value("speech").toArray().isEmpty()&&
                db.count(SourceUnderstanding::chunkSpace)==initialCount+2,"visual-only source invented speech or lost visual evidence");
            checkNoWrite(db,pid,noAudio,original,peerPath,peerDigest);
            const auto count=db.count(SourceUnderstanding::chunkSpace);
            // Unsupported multiple audio tracks cannot make a visual upload
            // or a pretend single-stream ASR receipt.
            const auto posts=ep.models.size();const auto bad=recognize(studio,db,pid,ambiguous);
            wait([&]{return terminal(db.get("jobs",bad));},"ambiguous native source");
            require(db.get("jobs",bad).value("status")=="failed"&&ep.models.size()==posts&&
                db.count(SourceUnderstanding::chunkSpace)==count,"ambiguous track recognition escaped");
            checkNoWrite(db,pid,bad,original,ambiguousPath,ambiguousDigest);
            // Actual connection switch while selected-source visual HTTP
            // response is held; do not re-bind the old result to the new model.
            const auto switched=recognize(studio,db,pid,peer);
            wait([&]{return ep.pending!=nullptr;},"held provider before connection switch");
            studio.setActiveConnectionId("local");
            answerVisual(ep,"red",peerDigest,peerPath);
            wait([&]{return terminal(db.get("jobs",switched));},"stale model result");
            require(db.get("jobs",switched).value("status")=="failed"&&db.count(SourceUnderstanding::chunkSpace)==count,
                "changed model result published");
            checkNoWrite(db,pid,switched,original,peerPath,peerDigest);
            studio.setActiveConnectionId("source-understanding-loopback");
            // Project switch must not silently turn the previous explicit asset
            // permission into a current-project observation.
            const auto staleProject=recognize(studio,db,pid,peer);
            wait([&]{return ep.pending!=nullptr;},"held source before project switch");
            studio.newProject("independent unrelated project");
            require(studio.projectId()!=pid,"actual project switch failed");
            if(ep.pending)answerVisual(ep,"red",peerDigest,peerPath);
            wait([&]{return terminal(db.get("jobs",staleProject));},"stale project result");
            require(db.get("jobs",staleProject).value("status")!="completed"&&
                db.count(SourceUnderstanding::chunkSpace)==count,"other project accepted old source result");
            studio.openProject(pid);
            checkNoWrite(db,pid,staleProject,original,peerPath,peerDigest);
            // Existing local native fallback stays on the legacy path, with no
            // opt-in v1 record or remote request even while feature flag is on.
            studio.setActiveConnectionId("local");
            const auto legacyPosts=ep.models.size();const auto local=recognize(studio,db,pid,peer);
            wait([&]{return terminal(db.get("jobs",local));},"legacy local re-recognition");
            const auto localJob=db.get("jobs",local);
            require(localJob.value("status")=="completed"&&!localJob.contains("manualSourceUnderstanding")&&
                !localJob.contains("sourceUnderstanding")&&ep.models.size()==legacyPosts&&
                db.count(SourceUnderstanding::chunkSpace)==count,"legacy local fallback changed");
            checkNoWrite(db,pid,local,original,peerPath,peerDigest);
            studio.setActiveConnectionId("source-understanding-loopback");
            // Real in-flight cancellation with an actual JPEG request
            // held open on the local HTTP server.
            const auto canceled=recognize(studio,db,pid,peer);
            wait([&]{return ep.pending!=nullptr;},"held actual source POST");
            studio.cancelJob(canceled);
            if(ep.pending){ep.pending->disconnectFromHost();ep.pending=nullptr;}
            wait([&]{return terminal(db.get("jobs",canceled));},"real cancellation");
            require(db.get("jobs",canceled).value("status")=="cancelled"&&
                db.count(SourceUnderstanding::chunkSpace)==count,"cancelled source published");
            checkNoWrite(db,pid,canceled,original,peerPath,peerDigest);
            // Actual source drift after visual transmission: staging must
            // preserve the authorized old bytes, but no fresh evidence is
            // published after the original changes.
            const auto changed=recognize(studio,db,pid,peer);
            wait([&]{return ep.pending!=nullptr;},"held source POST before actual mutation");
            QFile mutableSource(peerPath);
            require(mutableSource.open(QIODevice::Append)&&mutableSource.write("owned synthetic drift")==QByteArray("owned synthetic drift").size(),
                "actual synthetic source mutation failed");mutableSource.close();
            require(sha(peerPath)!=peerDigest,"synthetic source did not actually change");
            answerVisual(ep,"red",peerDigest,peerPath);
            wait([&]{return terminal(db.get("jobs",changed));},"stale source result");
            require(db.get("jobs",changed).value("status")=="failed"&&db.count(SourceUnderstanding::chunkSpace)==count&&
                db.get("documents",pid).value("clips")==original.value("clips")&&sha(selectedPath)==selectedDigest&&
                sha(ambiguousPath)==ambiguousDigest,"stale input published or changed non-target");
        }
        // Cold Studio/Store objects, not a simulated model or a claim of
        // full external process restart. All evidence read from durable DB.
        {
            MediaEngine media;Studio reopened(root,&media);Store db(root);
            reopened.openProject(pid);
            wait([&]{return reopened.projectId()==pid;},"cold current project");
            const auto job=db.get("jobs",positiveId);
            require(job.value("status")=="completed"&&job.value("sourceUnderstanding")==positive.value("sourceUnderstanding"),
                "cold durable evidence receipt lost");
            queryCurrent(db,pid,job,aid,selectedPath,selectedDigest);
            checkNoWrite(db,pid,positiveId,original,selectedPath,selectedDigest);
        }
        std::cerr<<"SOURCE_UNDERSTANDING_NATIVE_ACTUAL manual scoped visual, independent ASR, durable point query, cold, cancel, stale, multi-audio rejected\n";
        return 0;
    }catch(const std::exception &e){std::cerr<<e.what()<<"\n";return 1;}
}
