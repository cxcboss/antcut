// New synthetic native W6 gate. Receipt-backed locator is independent of
// the current gain action. No private evaluation prompts or data.
#define main w6_legacy_chat_fixture_main
#include "chat_routing.cpp"
#undef main
#include "legacyscoped.h"
#include "core/edits.h"
#include <cmath>
#include <cstring>
#include <iostream>
namespace {
void need(bool ok,const QString&why){if(!ok)throw std::runtime_error(why.toStdString());}
bool wait(std::function<bool()>ready,int limit=22000){QElapsedTimer t;t.start();while(!ready()&&t.elapsed()<limit){QCoreApplication::processEvents(QEventLoop::AllEvents,5);QThread::msleep(1);}return ready();}
bool terminal(const QJsonObject&j){return QStringList{"completed","failed","cancelled","awaiting_input"}.contains(j["status"].toString());}
QJsonObject find(Store&db,const QString&pid,const QString&prompt){for(auto v:db.list("jobs")){const auto j=v.toObject();if(j["projectId"]==pid&&j["prompt"]==prompt)return j;}return {};}
QJsonObject row(const QJsonObject&d,int n){return d["clips"].toArray().at(n).toObject();}
QString digest(const QString&p){QFile f(p);need(f.open(QIODevice::ReadOnly),"source");return QString::fromLatin1(QCryptographicHash::hash(f.readAll(),QCryptographicHash::Sha256).toHex());}
QJsonObject turn(Studio&s,Store&db,const QString&pid,const QString&p,Endpoint*ep=nullptr,QJsonArray commands={}){
    need(s.send(p),"send failed: "+p);
    if(ep){
        need(wait([&]{return ep->pending||terminal(find(db,pid,p));}),"loopback timed out: "+p);
        need(ep->pending!=nullptr,"loopback not reached: "+p+" "+find(db,pid,p)["error"].toString());
        ep->answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"reply","candidate"},{"commands",ep->scopedReply(commands,"C2")}}).toJson(QJsonDocument::Compact)));
    }
    need(wait([&]{return terminal(find(db,pid,p));}),"terminal timeout: "+p);
    const auto j=find(db,pid,p);std::cout<<p.toStdString()<<" => "<<j["status"].toString().toStdString()<<" "<<j["error"].toString().toStdString()<<std::endl;return j;
}
QJsonObject nativeProof(Store&db,const QJsonObject&job,const QJsonObject&before,const QJsonObject&after,const QJsonObject&cmd){
    const auto steps=job["scopeBoundSteps"].toArray();need(job["status"]=="completed"&&steps.size()==1&&!job.contains("typedIntentKey"),"exact host route expected");
    const auto entry=steps.first().toObject();const auto pid=job["projectId"].toString(),jid=job["id"].toString(),sid=entry["stepId"].toString();
    const auto receipt=db.get("scopedWriteReceipts",jid+"/"+sid);
    need(entry["command"]==cmd&&receipt["beforeHash"]==ScopeEvidence::snapshotHash(before)&&receipt["afterHash"]==ScopeEvidence::snapshotHash(after)&&
        receipt["exactResultHash"]==LegacyScoped::resultHash(before,after,cmd)&&db.applied(jid+"/"+sid)&&db.applied("delta/"+pid+"/"+jid+"/"+sid)&&
        db.hasRoundEdits(pid,jid)&&after["revision"].toInteger()==before["revision"].toInteger()+1,"actual native scoped receipt");
    need(job["analysis"].toArray().isEmpty()&&job["analysisRanges"].toObject().isEmpty(),"exact property decoded unrelated sources");
    return receipt;
}
QJsonObject volume(QString id,double value){return {{"type","volume"},{"clipId",id},{"volume",value}};}
void zero(Store&db,const QJsonObject&job,const QJsonObject&before,bool query=false){
    const auto pid=before["id"].toString();
    need((query?job["status"]=="completed":job["status"]!="completed")&&
        ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before)&&
        !db.hasRoundEdits(pid,job["id"].toString()),"incorrect zero-write state");
    if(job["scopeAtSend"].toObject()["exactLegacyRequired"].toBool())
        need(job["analysis"].toArray().isEmpty()&&job["analysisRanges"].toObject().isEmpty(),"exact refusal scanned unrelated sources");
}
QString assetFor(const QJsonObject&doc,const QString&path){for(auto v:doc["assets"].toArray()){const auto a=v.toObject();if(a["path"]==QFileInfo(path).canonicalFilePath())return a["id"].toString();}return {};}
QJsonObject setup(Studio&s,Store&db,const QStringList&media,const QStringList&audio){
    s.newProject("W6 isolated audio property");
    QVariantList u;for(auto p:media)u.append(QUrl::fromLocalFile(p));s.importUrls(u);
    const auto pid=s.projectId();need(wait([&]{return db.get("documents",pid)["clips"].toArray().size()==media.size();}),"real video import");
    QVariantList a;for(auto p:audio)a.append(QUrl::fromLocalFile(p));s.importBinUrls(a);
    need(wait([&]{return db.get("documents",pid)["assets"].toArray().size()==media.size()+audio.size();}),"actual independent audio assets");
    auto doc=db.get("documents",pid);
    const auto separate=assetFor(doc,audio.at(0)),voice=assetFor(doc,audio.at(1));
    need(!separate.isEmpty()&&!voice.isEmpty(),"source asset identity");
    s.perform("addClip",{{"assetId",separate},{"track","audio"},{"startMs",6000},{"durationMs",5000},{"volume",.45}});
    s.perform("addClip",{{"assetId",voice},{"track","voice"},{"startMs",6000},{"durationMs",5000},{"volume",.35}});
    doc=db.get("documents",pid);need(doc["clips"].toArray().size()==5&&row(doc,3)["track"]=="audio"&&row(doc,4)["track"]=="voice","native three-track layout");
    return doc;
}
void exportActual(Studio&s,const QString&path){
    s.exportTo(QUrl::fromLocalFile(path));
    need(wait([&]{return QFileInfo(path).size()>1000&&!s.busy();},30000),"actual MP4 export missing");
    need(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-xerror","-i",path,"-f","null","-"})==0,"actual MP4 full decode");
}
QList<double> amplitudes(const QString&path,double start,double duration,const QList<int>&freqs){
    QProcess f;f.start("ffmpeg",{"-nostdin","-v","error","-ss",QString::number(start),"-i",path,"-t",QString::number(duration),"-map","0:a:0","-ac","1","-ar","8000","-f","f32le","-"});
    need(f.waitForFinished(30000)&&f.exitCode()==0,"actual PCM decode");
    auto bytes=f.readAllStandardOutput();const qsizetype n=bytes.size()/4;need(n>=8000,"actual PCM interval");
    QList<double> out;
    for(int frequency:freqs){double re=0,im=0;for(qsizetype i=0;i<n;++i){float x;memcpy(&x,bytes.constData()+i*4,4);
        const auto angle=2*3.14159265358979323846*frequency*i/8000.;re+=x*std::cos(angle);im+=x*std::sin(angle);}
        out.append(2.*std::sqrt(re*re+im*im)/n);}
    return out;
}
void verifyPcm(const QString&before,const QString&after){
    const auto b=amplitudes(before,7.2,2.,{730,1370,1770}),a=amplitudes(after,7.2,2.,{730,1370,1770});
    for(int i=0;i<3;++i){
        need(b[i]>.005&&a[i]>.005,"actual audible independent track");
        const auto ratio=a[i]/b[i],expected=i==0?.75:1.;
        std::cout<<"PCM overlapping tone "<<QList<int>{730,1370,1770}.at(i)<<" ratio="<<ratio<<" baseline="<<b[i]<<" after="<<a[i]<<std::endl;
        need(std::abs(ratio-expected)<.09,"target/independent PCM amplitude property failed");
    }
    for(auto item:QList<QPair<double,int>>{{1.,410},{13.,1110}}){
        const auto x=amplitudes(before,item.first,2.,{item.second}).first(),y=amplitudes(after,item.first,2.,{item.second}).first();
        std::cout<<"PCM protected video tone "<<item.second<<" ratio="<<y/x<<std::endl;
        need(x>.005&&std::abs(y/x-1.)<.09,"protected separate video audio changed");
    }
}
}
int main(int argc,char **argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    for(auto flag:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE"})qputenv(flag,"0");
    try{
        QTemporaryDir a;need(a.isValid(),"scratch");QStringList video,audio,hashes,all;
#ifdef Q_OS_WIN
        const auto encoder="libopenh264";
#else
        const auto encoder="libx264";
#endif
        for(int i=0;i<3;++i){
            const auto p=a.filePath(QString("video-%1.mp4").arg(i));
            need(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",QString("color=%1:s=160x90:r=25:d=6").arg(QStringList{"purple","orange","blue"}.at(i)),
                "-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=6").arg(QList<int>{410,730,1110}.at(i)),
                "-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-t","6",p})==0,"source video creation");video.append(p);all.append(p);
        }
        for(int i=0;i<2;++i){
            const auto p=a.filePath(QString("independent-%1.wav").arg(i));
            need(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=5").arg(QList<int>{1370,1770}.at(i)),
                "-c:a","pcm_s16le",p})==0,"source audio creation");audio.append(p);all.append(p);
        }
        for(auto p:all)hashes.append(digest(p));
        const auto root=a.filePath("state");QDir().mkpath(root);QString pid,target,first,third,separate,voice;
        {
            MediaEngine media;Studio s(root,&media);Store db(root);auto doc=setup(s,db,video,audio);
            pid=doc["id"].toString();first=row(doc,0)["id"].toString();target=row(doc,1)["id"].toString();third=row(doc,2)["id"].toString();separate=row(doc,3)["id"].toString();voice=row(doc,4)["id"].toString();
            s.perform("volume",{{"clipId",target},{"volume",.8}});
            auto before=db.get("documents",pid);need(row(before,1)["volume"]==.8,"current measured gain fixture");
            const auto j=turn(s,db,pid,"第二段视频剪掉开头1秒，请不要对其余任何内容做修改");
            const auto after=db.get("documents",pid);const auto r=nativeProof(db,j,before,after,{{"type","trim"},{"clipId",target},{"inMs",1000},{"durationMs",5000}});
            need(r["version"]==2&&r["targetId"]==target&&j["scopeReferenceAnchor"].toObject()["version"]==2,"prior V2 durable owner identity");
            s.undo();need(db.get("documents",pid)["clips"]==before["clips"],"trim undo");
            s.redo();need(db.get("documents",pid)["clips"]==after["clips"],"trim redo");
        }
        {
            MediaEngine media;Studio s(root,&media);Store db(root);s.openProject(pid);s.resumeAfterOpen();
            s.perform("volume",{{"clipId",first},{"volume",.65}});
            auto before=db.get("documents",pid);need(row(before,0)["volume"]==.65&&row(before,1)["volume"]==.8,"actual unrelated manual edit after cold reopen");
            const auto outDir=qEnvironmentVariable("ANTCUT_W6_GAIN_OUTPUT");
            const auto baseline=outDir.isEmpty()?a.filePath("before.mp4"):QDir(outDir).filePath("before.mp4");
            const auto reduced=outDir.isEmpty()?a.filePath("after.mp4"):QDir(outDir).filePath("after.mp4");
            exportActual(s,baseline);before=db.get("documents",pid);
            s.setSelectedClipId(first); // explicit temporal prior may intentionally differ
            auto j=turn(s,db,pid,"把上一轮操作过的那个视频的音量再调低25%，请不要调整其他任何内容");
            auto after=db.get("documents",pid);auto r=nativeProof(db,j,before,after,volume(target,.6));
            need(r["version"]==2&&r["targetId"]==target&&row(after,1)["inMs"]==1000&&row(after,1)["durationMs"]==5000&&row(after,1)["volume"]==.6,"fresh relative action on actual prior locator");
            exportActual(s,reduced);verifyPcm(baseline,reduced);
            before=db.get("documents",pid);
            j=turn(s,db,pid,"把刚才处理过的那段视频音量设为百分之四十五，其余内容都保持不动");
            after=db.get("documents",pid);nativeProof(db,j,before,after,volume(target,.45));
            before=after;s.setSelectedClipId(target); // implicit continuation has concordant live selection
            j=turn(s,db,pid,"再把音量设置为当前音量的80%，画面和时长保持不变");
            after=db.get("documents",pid);nativeProof(db,j,before,after,volume(target,.36));
            before=after;
            j=turn(s,db,pid,"同一段视频的音量提高10个百分点，不修改其他任何属性");
            after=db.get("documents",pid);nativeProof(db,j,before,after,volume(target,.46));
            s.undo();need(db.get("documents",pid)["clips"]==before["clips"],"gain undo");s.redo();need(db.get("documents",pid)["clips"]==after["clips"],"gain redo");
            s.perform("volume",{{"clipId",target},{"volume",.52}});
            before=db.get("documents",pid);
            zero(db,turn(s,db,pid,"刚才改过的那个视频音量调到30%"),before);
            j=turn(s,db,pid,"第2段视频音量调到30%，不要对其余片段进行任何调整");
            after=db.get("documents",pid);nativeProof(db,j,before,after,volume(target,.3));
            before=after;
            s.setSelectedClipId(first);
            zero(db,turn(s,db,pid,"把它的音量设为42%"),before); // bare prior vs actual selection conflict
            j=turn(s,db,pid,"把第1条音频的音量调低20%，不要动其余轨道");
            after=db.get("documents",pid);nativeProof(db,j,before,after,volume(separate,.36));
            s.setSelectedClipId(voice);before=after;
            j=turn(s,db,pid,"只调整所选配音音量到50%，其他地方不要改动");
            after=db.get("documents",pid);nativeProof(db,j,before,after,volume(voice,.5));
            before=after;s.setSelectedClipId(first);
            zero(db,turn(s,db,pid,"这一段视频音量调到45%"),before); // bare current deictic vs verified prior voice
            for(auto p:QStringList{"第一段视频音量降低到95%","第一段视频音量调低150%","第一段视频音量设为401%",
                "第一段视频音量设为原来的80%","第一段视频音量调到50%，第一段视频的音量不要动",
                "第一段视频音量调到50%，除第二段视频外其他片段不改",
                "先不要修改草稿，第一段视频音量调到50%","第一条音乐音量调到50%",
                "把同一段视频的音量设为70%","第一段视频开头，音量调到50%"})zero(db,turn(s,db,pid,p),before);
            zero(db,turn(s,db,pid,"怎么把第一段视频的音量调成50%？先告诉我步骤"),before,true);
            Endpoint ep;need(s.saveConnection({{"id","gain-private-fixture"},{"name","Private gain loopback"},{"kind","api"},{"model","model-alpha"},{"vision",false},{"endpoint",ep.url()}}),"API setup");
            s.setActiveConnectionId("gain-private-fixture");
            j=turn(s,db,pid,"把第二段视频音量调低25%",&ep,QJsonArray{QJsonObject{{"type","volume"},{"clipId","C2"},{"volume",.25}}});zero(db,j,before);
            j=turn(s,db,pid,"把第二段视频的音量降低25%，其他区域不要修改",&ep,QJsonArray{QJsonObject{{"type","volume"},{"clipId","C1"},{"volume",.225}}});zero(db,j,before);
            j=turn(s,db,pid,"第二段视频音量设置为65%，其余都不要调整",&ep,QJsonArray{QJsonObject{{"type","volume"},{"clipId","C2"},{"volume",.65}},QJsonObject{{"type","volume"},{"clipId","C3"},{"volume",0}}});zero(db,j,before);
            j=turn(s,db,pid,"只对第二段视频的音量调到65%，别改变其他内容",&ep,QJsonArray{QJsonObject{{"type","volume"},{"clipId","C2"},{"volume",.65}}});
            after=db.get("documents",pid);nativeProof(db,j,before,after,volume(target,.65));
            s.setActiveConnectionId("local");before=after;
            j=turn(s,db,pid,"在工程时间第14秒切开第三段视频，别对其他任何片段进行修改");
            after=db.get("documents",pid);nativeProof(db,j,before,after,{{"type","split"},{"clipId",third},{"atMs",14000}});
            before=after;zero(db,turn(s,db,pid,"再把音量调到60%"),before);
            // Actual detached original audio cannot be guessed as the
            // picture's target. Native undo restores the exact old rows.
            s.perform("detachAudio",{{"clipId",first}});
            auto protectedDoc=db.get("documents",pid);need(row(protectedDoc,0)["audioDetached"].toBool(),"native detach");
            zero(db,turn(s,db,pid,"第一段视频原声音量设为55%"),protectedDoc);
            s.undo();need(db.get("documents",pid)["clips"]==before["clips"],"native detach undo");
            // Stage a real exact gain plan then change only source metadata,
            // before the asynchronous native commit. No receipt or delta.
            before=db.get("documents",pid);const auto late=QStringLiteral("第一段视频音量设为58%");
            need(s.send(late),"late send");
            need(wait([&]{return !find(db,pid,late)["scopeBoundSteps"].toArray().isEmpty()||terminal(find(db,pid,late));}),"exact staged gain");
            auto lateJob=find(db,pid,late);need(lateJob["stage"]=="execute"&&!terminal(lateJob),"staged gain before write");
            QFile f(video.first());need(f.open(QIODevice::ReadWrite)&&f.setFileTime(QFileInfo(video.first()).lastModified().addSecs(8),QFileDevice::FileModificationTime),"fixture source stamp");f.close();
            need(wait([&]{return terminal(find(db,pid,late));}),"source drift outcome");
            lateJob=find(db,pid,late);const auto jid=lateJob["id"].toString(),sid=lateJob["scopeBoundSteps"].toArray().first().toObject()["stepId"].toString();
            need(lateJob["status"]=="failed"&&db.get("scopedWriteReceipts",jid+"/"+sid).isEmpty()&&!db.applied(jid+"/"+sid)&&
                !db.applied("delta/"+pid+"/"+jid+"/"+sid)&&!db.hasRoundEdits(pid,jid)&&ScopeEvidence::snapshotHash(db.get("documents",pid))==ScopeEvidence::snapshotHash(before),"actual late source change wrote");
            std::cout<<"actual staged gain + source stamp drift => zero receipt / delta"<<std::endl;
            const auto other=setup(s,db,video,audio);zero(db,turn(s,db,other["id"].toString(),"再把音量设置为60%"),other);
        }
        for(qsizetype i=0;i<all.size();++i)need(digest(all[i])==hashes[i],"source original bytes changed");
        std::cout<<"W6 actual receipt-backed gain/scope/PCM gate passed"<<std::endl;return 0;
    }catch(const std::exception&e){std::cerr<<"legacy_gain_scope_flow: "<<e.what()<<std::endl;return 1;}
}
