// Actual Studio/helper/loopback, self-created sources; no external provider.
#define ANTCUT_OPAQUE_FINITE_FIXTURE_LIBRARY
#include "provider_opaque_finite_actual.cpp"
#undef ANTCUT_OPAQUE_FINITE_FIXTURE_LIBRARY
#include "providergenericaliaspilot.h"
#include <cmath>

namespace {
QString sourceDigest(const QString&path){
    QFile f(path);require(f.open(QIODevice::ReadOnly),"original source open");
    QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"actual source SHA");
    return QString::fromLatin1(h.result().toHex());
}
void captureGeneric(const QString&name,const QJsonObject&payload){
    const auto path=qEnvironmentVariable("ANTCUT_GENERIC_ALIAS_CAPTURE");
    if(path.isEmpty())return;
    QDir d(path);require(d.exists(),"capture root must already exist");
    QFile f(d.filePath(name+".json"));require(!f.exists()&&f.open(QIODevice::WriteOnly),"unique capture file");
    const auto bytes=QJsonDocument(payload).toJson(QJsonDocument::Indented);
    require(f.write(bytes)==bytes.size(),"complete capture");
}
double decodedRms(const QString&path,const QString&at){
    QProcess dec;dec.start("ffmpeg",{"-nostdin","-v","error","-ss",at,"-i",path,"-t","0.4","-vn",
        "-ar","16000","-ac","1","-f","s16le","-"});
    require(dec.waitForFinished(15000)&&dec.exitCode()==0,"actual audio decoded");
    const auto b=dec.readAllStandardOutput();require(b.size()>=10000&&b.size()%2==0,"actual audio sample count");
    double sum=0;for(qsizetype i=0;i<b.size();i+=2){const int raw=uchar(b[i])|(uchar(b[i+1])<<8);
        const double x=(raw>=32768?raw-65536:raw)/32768.;sum+=x*x;}
    return std::sqrt(sum/(b.size()/2));
}
void genericActual(){
    QTemporaryDir tmp;require(tmp.isValid(),"temporary native fixture");
    const auto a=source(tmp,"private-generic-a.mp4","blue",630),
        b=source(tmp,"private-generic-b.mp4","red",880),c=source(tmp,"private-generic-protected.mp4","green",1130);
    const QStringList sources{a,b,c};QHash<QString,QString> hashes;
    for(const auto&p:sources)hashes[p]=sourceDigest(p);
    QString pid,peerPid;QJsonObject before,after;QStringList ids;
    {
        MediaEngine media;Studio studio(tmp.filePath("state"),&media);Store db(tmp.filePath("state"));Endpoint endpoint,other;
        const auto connect=[&](const QString&id,Endpoint&ep,const QString&model){
            require(studio.saveConnection({{"id",id},{"name",id},{"kind","api"},{"model",model},
                {"vision",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
        };
        connect("generic-loopback",endpoint,"model-alpha");connect("generic-other",other,"model-beta");
        studio.newProject("private generic peer project");peerPid=studio.projectId();
        studio.setActiveConnectionId("local");studio.importUrls({QUrl::fromLocalFile(c)});
        waitFor([&]{return studio.timelineClips().size()==1&&!studio.busy();});
        const auto peerBefore=db.get("documents",peerPid);
        studio.newProject("private generic current project");pid=studio.projectId();
        studio.importUrls({QUrl::fromLocalFile(a),QUrl::fromLocalFile(b),QUrl::fromLocalFile(c)});
        waitFor([&]{return studio.timelineClips().size()==3&&!studio.busy();});
        studio.setActiveConnectionId("generic-loopback");
        before=db.get("documents",pid);const auto rows=before.value("clips").toArray();
        for(auto v:rows)ids<<v.toObject().value("id").toString();
        require(ids.size()==3&&rows.at(0).toObject().value("startMs")==0&&rows.at(1).toObject().value("startMs")==3000&&
            rows.at(2).toObject().value("startMs")==6000,"real timeline identities/order");
        const QString owner="把第一段视频静音，把第二段视频静音。";
        QSet<QString> dispatches;QString previousAlias,previousDispatch;
        int captured=0;
        const auto request=[&](){
            QSet<QString> jobs;for(auto v:db.list("jobs"))jobs.insert(v.toObject().value("id").toString());
            const int prior=endpoint.models.size();
            require(studio.send(owner),studio.error());QString jid;
            waitFor([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();if(j.value("prompt")==owner&&!jobs.contains(j.value("id").toString()))jid=j.value("id").toString();}return !jid.isEmpty();});
            waitFor([&]{return endpoint.pending||done(db.get("jobs",jid));});
            captureGeneric(QString("request-%1").arg(++captured),QJsonObject{{"job",db.get("jobs",jid)},{"wire",endpoint.lastPlan},{"actual",db.get("documents",pid)}});
            require(endpoint.pending,"ordinary scoped actual request must reach one opaque loopback");
            const auto p=endpoint.lastPlan;const auto d=p.value("dispatch").toString();
            require(p.value("prompt")==owner&&p.value("version")==1&&QRegularExpression("^d[0-9a-f]{32}$").match(d).hasMatch()&&
                !dispatches.contains(d)&&endpoint.models.size()==prior+1&&endpoint.imageCount==0,"one real fresh opaque request, no media");
            dispatches.insert(d);
            const auto bytes=QJsonDocument(p).toJson(QJsonDocument::Compact);
            for(const auto&native:{pid,peerPid,a,b,c,QString("private-generic"),QString("private generic"),
                ids[0],ids[1],ids[2],rows.at(0).toObject().value("assetId").toString(),
                rows.at(1).toObject().value("assetId").toString(),rows.at(2).toObject().value("assetId").toString()})
                require(!bytes.contains(native.toUtf8()),"stable native identity or private name on actual wire");
            const auto projected=p.value("project").toObject().value("clips").toArray();
            require(projected.size()==3,"actual current topology remains available without stable identities");
            QStringList aliases;
            for(auto v:projected){const auto r=v.toObject();const auto alias=r.value("id").toString();
                require(alias.startsWith(d+"_C"),"opaque clip domain");
                aliases<<alias;
            }
            require(aliases.size()==3&&QSet<QString>(aliases.begin(),aliases.end()).size()==3,"exact unique aliases");
            return std::make_tuple(jid,d,aliases);
        };
        const auto candidate=[](QString d,const QStringList&refs){
            return QJsonObject{{"version",1},{"dispatch",d},{"reply","本轮候选"},
                {"commands",QJsonArray{QJsonObject{{"type","volume"},{"clipId",refs[0]},{"volume",0}},
                    QJsonObject{{"type","volume"},{"clipId",refs[1]},{"volume",0}}}}};
        };
        const auto finish=[&](const QString&jid,const QString&raw,bool success){
            const int posts=endpoint.models.size();
            endpoint.answer(1,0,raw);waitFor([&]{return done(db.get("jobs",jid));});
            const auto j=db.get("jobs",jid);captureGeneric(QString("result-%1").arg(captured),QJsonObject{{"job",j},{"actual",db.get("documents",pid)}});
            require(endpoint.models.size()==posts&&other.models.isEmpty(),"no helper or host retry/new POST");
            if(!success)require(j.value("status")=="failed"&&!db.hasRoundEdits(pid,jid)&&db.get("documents",pid)==before,
                "malformed or unauthorized candidate zero write");
            return j;
        };
        const auto asText=[](const QJsonObject&p){return QString::fromUtf8(QJsonDocument(p).toJson(QJsonDocument::Compact));};
        {
            const auto [job,d,refs]=request();previousAlias=refs[0];previousDispatch=d;
            finish(job,asText(candidate(d,QStringList{ids[0],refs[1]})),false);
        }
        {
            const auto [job,d,refs]=request();
            finish(job,asText(candidate(previousDispatch,refs)),false);
        }
        {
            const auto [job,d,refs]=request();
            finish(job,asText(candidate(d,QStringList{previousAlias,refs[1]})),false);
        }
        {
            const auto [job,d,refs]=request();
            finish(job,asText(candidate(d,QStringList{refs[0],refs[2]})),false);
        }
        {
            const auto [job,d,refs]=request();auto raw=asText(candidate(d,refs));
            raw.insert(1,"\"commands\":[],");finish(job,raw,false);
        }
        {
            const auto [job,d,refs]=request();auto r=candidate(d,refs);
            auto commands=r.value("commands").toArray();auto op=commands[0].toObject();op["volume"]=.4;commands[0]=op;r["commands"]=commands;
            finish(job,asText(r),false);
        }
        // Same current project and source bytes, but a changed actual
        // configured provider destination invalidates the held dispatch.
        {
            const auto [job,d,refs]=request();
            studio.setActiveConnectionId("generic-other");
            finish(job,asText(candidate(d,refs)),false);
            studio.setActiveConnectionId("generic-loopback");
        }
        {
            const auto [job,d,refs]=request();const auto j=finish(job,asText(candidate(d,refs)),true);
            after=db.get("documents",pid);
            require(j.value("status")=="completed"&&db.hasRoundEdits(pid,job)&&j.value("outcomeVerified")==true&&
                j.value("savedTimelineEdit")==true&&j.value("outcomeNotVerified")!=true&&
                j.value("scopeBoundSteps").toArray().size()==2&&j.value("verifiedSteps").toArray().size()==2,
                "actual current owner multi-step native receipt");
            QJsonArray receipts;
            for(auto step:j.value("scopeBoundSteps").toArray()){
                const auto sid=step.toObject().value("stepId").toString(),key=job+"/"+sid;
                const auto receipt=db.get("scopedWriteReceipts",key);
                require(!sid.isEmpty()&&!receipt.isEmpty()&&db.applied(key)&&db.applied("delta/"+pid+"/"+key),
                    "each independently persisted native scope and delta receipt");
                receipts.append(receipt);
            }
            captureGeneric("native-receipts",QJsonObject{{"job",job},{"receipts",receipts}});
            require(after.value("assets")==before.value("assets")&&
                ScopeEvidence::referenceRow(after,ids[0]).value("volume")==0&&
                ScopeEvidence::referenceRow(after,ids[1]).value("volume")==0&&
                ScopeEvidence::referenceRow(after,ids[2])==ScopeEvidence::referenceRow(before,ids[2]),"exact native two targets and protected peer");
            const auto mp4=tmp.filePath("generic-actual.mp4");studio.exportTo(QUrl::fromLocalFile(mp4));
            waitFor([&]{return QFileInfo(mp4).size()>0&&!media.exporting();});
            const auto r0=decodedRms(mp4,"0.5"),r1=decodedRms(mp4,"3.5"),r2=decodedRms(mp4,"6.5");
            require(r0<.005&&r1<.005&&r2>.01,"actual decoded muted targets and protected tone");
            QProcess dec;dec.start("ffmpeg",{"-nostdin","-v","error","-i",mp4,"-frames:v","225","-f","rawvideo","-pix_fmt","rgb24","-"});
            require(dec.waitForFinished(15000)&&dec.exitCode()==0,"actual 9-second RGB decode");
            const auto pixels=dec.readAllStandardOutput();constexpr int frameSize=160*90*3;
            require(pixels.size()==225*frameSize,"actual complete frame count");
            for(auto [frame,channel]:{std::pair<int,int>{30,2},{100,0},{180,1}}){
                const int at=frame*frameSize+(45*160+80)*3;
                require(uchar(pixels[at+channel])>70&&uchar(pixels[at+channel])>2*uchar(pixels[at+(channel+1)%3])&&
                    uchar(pixels[at+channel])>2*uchar(pixels[at+(channel+2)%3]),"actual source order retained");
            }
            const auto dst=qEnvironmentVariable("ANTCUT_GENERIC_ALIAS_CAPTURE");
            if(!dst.isEmpty())require(QFile::copy(mp4,QDir(dst).filePath("actual.mp4")),"retain actual result");
            // Native undo() is deliberately one edit; undoRound() is
            // the explicit whole AI round action. Redo() restores edits
            // in their original order, one operation per call.
            studio.undo();const auto singleUndone=db.get("documents",pid);
            require(ScopeEvidence::referenceRow(singleUndone,ids[0])==ScopeEvidence::referenceRow(after,ids[0])&&
                ScopeEvidence::referenceRow(singleUndone,ids[1])==ScopeEvidence::referenceRow(before,ids[1])&&
                ScopeEvidence::referenceRow(singleUndone,ids[2])==ScopeEvidence::referenceRow(before,ids[2]),
                "actual ordinary undo only last native edit");
            studio.redo();require(db.get("documents",pid).value("clips")==after.value("clips"),"actual ordinary redo");
            studio.undoRound();require(db.get("documents",pid).value("clips")==before.value("clips"),"one native whole AI round undo");
            studio.redo();const auto firstRedone=db.get("documents",pid);
            require(ScopeEvidence::referenceRow(firstRedone,ids[0])==ScopeEvidence::referenceRow(after,ids[0])&&
                ScopeEvidence::referenceRow(firstRedone,ids[1])==ScopeEvidence::referenceRow(before,ids[1]),
                "actual first native redo");
            studio.redo();require(db.get("documents",pid).value("clips")==after.value("clips"),"actual second native redo");
        }
        require(db.get("documents",peerPid)==peerBefore,"no cross-project change");
    }
    {
        MediaEngine media;Studio studio(tmp.filePath("state"),&media);Store db(tmp.filePath("state"));
        studio.openProject(pid);studio.resumeAfterOpen();
        require(db.get("documents",pid).value("clips")==after.value("clips")&&db.get("documents",pid).value("assets")==after.value("assets"),
            "actual cold reopen preserves committed native draft");
    }
    for(const auto&p:sources)require(sourceDigest(p)==hashes.value(p),"original source byte protection");
    qInfo()<<"GENERIC_ALIAS_NATIVE_ACTUAL one current multi-step scoped draft; seven zero-write negatives; actual media, undo/redo/cold";
}
}
int main(int argc,char**argv){
    for(auto k:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE",
                "ANTCUT_TYPED_SESSION_ENABLE","ANTCUT_FINITE_SOURCE_FRESH_ENABLE"})qputenv(k,"0");
    qputenv("ANTCUT_PROVIDER_GENERIC_ALIAS_ENABLE","1");
    QGuiApplication app(argc,argv);
    try{genericActual();return 0;}catch(const std::exception&e){qCritical()<<e.what();return 1;}
}
