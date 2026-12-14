// Actual Studio mixed role UI seam fixture. All independently generated
// source bytes, real native visual JPEGs, loopback-only synthetic visual
// interpretation/planner reply. No claim of genuine ASR words or LLM quality.
#define main existing_manual_source_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "wholemultirolecommit.h"
#include <QtEndian>
#include <cmath>
#include "native_acceptance_capture.h"

namespace M=SourceUnderstandingMultiRole;
namespace N=WholeMultiroleCommit;
namespace C=SourceUnderstandingCatalog;
namespace {
void putBytes(const QString&path,const QByteArray&data){
    QFile f(path);require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(data)==data.size()&&f.flush(),"write isolated source");
}
QByteArray toneWav(int ms,int hz,int amplitude,const QList<QPair<int,int>>&windows,int fs=16000){
    require(fs==16000||fs==48000,"explicit native test PCM rate");
    const int perMs=fs/1000,samples=ms*perMs,dataBytes=samples*2;
    QByteArray out;
    auto u32=[&](quint32 v){char b[4];qToLittleEndian(v,b);out.append(b,4);};
    auto u16=[&](quint16 v){char b[2];qToLittleEndian(v,b);out.append(b,2);};
    out.append("RIFF");u32(36+dataBytes);out.append("WAVEfmt ");u32(16);u16(1);u16(1);
    u32(fs);u32(fs*2);u16(2);u16(16);out.append("data");u32(dataBytes);
    constexpr double pi=3.14159265358979323846;
    for(int i=0;i<samples;++i){
        bool active=false;for(auto w:windows)active|=i>=w.first*perMs&&i<w.second*perMs;
        const auto v=active?qint16(std::lround(amplitude*std::sin(2*pi*hz*i/fs))):qint16(0);u16(quint16(v));
    }
    return out;
}
bool wav48Mode(const QCoreApplication&app){
    const bool wave=app.arguments().contains("--wav48")||app.arguments().contains("--wav48-post-withdrawal");
    if(wave){
        qputenv("ANTCUT_SOURCE_UNDERSTANDING_WAV48_ENABLE","1");
        qputenv("ANTCUT_SOURCE_UNDERSTANDING_WAV48_MULTIROLE_ENABLE","1");
        require(!Source48QueueProof::configuredFingerprint().isEmpty(),"explicit pinned 48k runtime required for actual gate");
    }
    return wave;
}
QJsonObject requireActual48(Store&db,const QString&project,const QString&queue,const QString&asset){
    const auto item=C::item(C::state(db,queue),asset),ledger=db.get(C::localReceiptSpace,item.value("localReceiptId").toString());
    const auto producerId=ledger.value("producerReceiptId").toString();
    const auto record=db.get(QString::fromLatin1(Source48QueueProof::space),producerId),canonical=record.value("canonical48").toObject();
    const auto clock=canonical.value("nativeClock48").toObject(),profile=record.value("profile").toObject();
    const auto row=C::assetRow(db.get("documents",project),asset);
    require(item.value("state")=="partial"&&ledger.value("status")=="partial"&&ledger.value("modality")=="audio_wav48"&&
       item.value("localPlan").toObject().value("kind")=="audio_wav48"&&C::hash(ledger)==item.value("localReceiptId")&&C::hash(record)==producerId&&
       db.get("sourceUnderstandingCanonicalAudio/v1/receipts",producerId).isEmpty()&&clock.value("nativeSampleRate")==48000&&clock.value("nativeFrameCount")==192000&&
       clock.value("sourceDurationMs")==4000&&clock.value("dataBytes")==384000&&canonical.value("queueQualified")==false&&
       SourceMixedAudio48Proof::recorded(record,ledger,item.value("localPlan").toObject(),C::manifest(db,queue).value("consent").toObject(),row),
       "actual separate partial native48 producer/ledger/clock required");
    return record;
}
void quiet(Endpoint&ep,int posts,int ms=350){
    QElapsedTimer t;t.start();
    while(t.elapsed()<ms){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
    require(!ep.pending&&ep.models.size()==posts,"unexpected retry, fallback or auto-export provider post");
}
QString created(Store&db,const QSet<QString>&before,const QString&pid,bool recognition){
    QString id;wait([&]{
        for(auto v:db.list("jobs")){auto j=v.toObject();auto jid=j.value("id").toString();
            if(before.contains(jid)||j.value("projectId")!=pid)continue;
            if(recognition?j.contains("sourceUnderstandingQueue"):j.contains("sourceUnderstandingMultiRoleGrant")){id=jid;return true;}}
        return false;
    },"native mixed job created",30000);
    return id;
}
QJsonObject actualProjection(Endpoint&ep,const QStringList&privateMarkers){
    require(ep.pending&&ep.models.last()=="edit-model"&&ep.imageCount==0,"actual selected mixed planner text-only request");
    const auto wire=QJsonDocument::fromJson(ep.lastRaw).object();const auto messages=wire.value("messages").toArray();
    require(messages.size()==2,"unexpected provider message count");const auto msg=messages.last().toObject();
    require(wire.value("model")=="edit-model"&&msg.value("content").isString(),"unexpected provider request boundary");
    const auto p=QJsonDocument::fromJson(msg.value("content").toString().toUtf8()).object();
    require(p.size()==7&&p.value("scope")=="explicit_roles_no_association"&&p.value("purpose").toObject().value("kind")=="compose_picture_to_paired_roles"&&p.value("version")==M::version&&p.value("writeAuthority")==false&&
       p.value("videos").toArray().size()==2&&p.value("roles").toArray().size()==2&&
       !p.value("dispatch").toString().isEmpty(),"missing scoped mixed projection");
    for(const auto&x:privateMarkers)if(!x.isEmpty())require(!ep.lastRaw.contains(x.toUtf8()),"private marker leaked to planner");
    for(auto k:{"assetId","contentId","rowHash","queueReceipt","producerReceiptId","rawRef","OMITTED-LITERAL-CANARY"})
        require(!ep.lastRaw.contains(k),"private or omitted data reached model");
    const auto roles=p.value("roles").toArray();const auto a=roles.first().toObject(),c=roles.last().toObject();
    require(a.value("role")=="external_audio"&&a.value("startMs")==0&&a.value("inMs")==0&&a.value("durationMs")==4000&&a.value("gain")==0.5&&
       c.value("role")=="authored_caption"&&c.value("durationMs")==4000&&c.value("cueScope").toObject().value("startMs")==0&&
       c.value("cueScope").toObject().value("endMs")==4000,"host role time/gain changed");
    const auto evidence=c.value("evidence").toObject().value("cues").toArray();
    require(evidence.size()==2&&evidence.first().toObject().value("text")=="FIRST TITLE"&&
       evidence.first().toObject().value("startMs")==600&&evidence.last().toObject().value("startMs")==2600&&
       evidence.last().toObject().value("text")=="SECOND TITLE","actual authored literals and source clock not projected");
    require(a.value("evidence").toObject().value("coverage")=="decoded_pcm_interval_only","actual external PCM scope not typed");
    return p;
}
QJsonObject makeCandidate(const QJsonObject&p){
    QJsonObject blue,red;
    for(auto v:p.value("videos").toArray()){
        const auto s=v.toObject(),obs=s.value("observations").toObject();
        for(auto z:obs.value("frames").toArray()){
            const auto frame=z.toObject();const auto at=frame.value("sampleMs").toInteger(-1);
            if(at<0||at>=2000)continue;
            const QJsonObject shot{{"sourceAlias",s.value("source")},{"inMs",0},{"durationMs",2000},
                {"evidenceUses",QJsonArray{QJsonObject{{"kind","frame"},{"ordinal",frame.value("id")}}}}};
            if(frame.value("scene")=="blue frame")blue=shot;
            else if(frame.value("scene")=="red frame")red=shot;
        }
    }
    require(!blue.isEmpty()&&!red.isEmpty()&&blue.value("sourceAlias")!=red.value("sourceAlias"),"real visual frames not selectable");
    QJsonArray roles;for(auto v:p.value("roles").toArray()){auto r=v.toObject();r.remove("evidence");roles.append(r);}
    return {{"version",M::version},{"dispatch",p.value("dispatch")},{"segments",QJsonArray{blue,red}},{"roles",roles}};
}
void respond(Endpoint&ep,const QJsonObject&r){
    ep.answer(7,0,QString::fromUtf8(QJsonDocument(r).toJson(QJsonDocument::Compact)));
}
QByteArray decode(const QString&file,const QStringList&options){
    QProcess p;p.start(AudioTiming::executable("ffmpeg"),QStringList{"-nostdin","-v","error","-i",file}+options);
    require(p.waitForFinished(45000)&&p.exitStatus()==QProcess::NormalExit&&p.exitCode()==0,"independent actual ffmpeg decode failed");
    return p.readAllStandardOutput();
}
double frequencyRms(const QByteArray&pcm,int hz,int firstMs,int endMs){
    constexpr double pi=3.14159265358979323846;
    const int first=firstMs*16,last=endMs*16,n=last-first;
    require(n>0&&pcm.size()>=last*2,"decoded PCM window missing");
    double c=0,s=0;
    for(int i=first;i<last;++i){
        const auto sample=qFromLittleEndian<qint16>(reinterpret_cast<const uchar*>(pcm.constData()+2*i));
        const double theta=2*pi*hz*i/16000.;c+=sample*std::cos(theta);s+=sample*std::sin(theta);
    }
    return std::sqrt(2*(c*c+s*s))/n;
}
void renderOracle(const QString&out,const QString&blue,const QString&wav){
    const auto args=QStringList{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"};
    const auto output=decode(out,args),original=decode(blue,args),external=decode(wav,args);
    require(output.size()>=int(3.8*16000*2)&&output.size()<=int(4.2*16000*2),"actual output PCM duration wrong");
    const auto o640=frequencyRms(original,640,650,1150),a1000=frequencyRms(external,1000,650,1150);
    const auto mix640=frequencyRms(output,640,650,1150),mix1000=frequencyRms(output,1000,650,1150);
    const auto second1000=frequencyRms(output,1000,2700,3200),gap1000=frequencyRms(output,1000,1800,2150),
        red640=frequencyRms(output,640, 2700,3200);
    std::cerr<<"MIXED_PCM sample_count="<<output.size()/2<<" original640="<<o640<<" external1000="<<a1000
        <<" output640="<<mix640<<" output1000="<<mix1000<<" red1000="<<second1000<<" gap1000="<<gap1000<<" red640="<<red640<<"\n";
    // Independent spectral measurement: two simultaneous distinct tones,
    // explicit gain and authored external-clock onset/gap. Allow AAC/panning
    // and common native output normalization; no speech truth inferred.
    require(o640>2000&&a1000>4000&&mix640/o640>.35&&mix640/o640<1.4&&
        mix1000/a1000>.20&&mix1000/a1000<.8&&second1000/a1000>.20&&second1000/a1000<.8&&
        gap1000<a1000*.1&&red640<o640*.1,"actual exported original/external PCM mix, gain or onset wrong");
    constexpr int width=640,height=360,frameBytes=width*height*3;
    const auto rgb=decode(out,{"-vf","fps=4,scale=640:360","-pix_fmt","rgb24","-f","rawvideo","-"});
    const auto count=rgb.size()/frameBytes;
    require(rgb.size()%frameBytes==0&&count>=16&&count<=17,"actual output video frame/duration wrong");
    auto pixel=[&](int t,int x,int y,int channel){return int(quint8(rgb[t*frameBytes+(y*width+x)*3+channel]));};
    auto white=[&](int frame){int n=0;for(int y=height/2;y<height-5;++y)for(int x=width/6;x<width*5/6;++x)
        if(pixel(frame,x,y,0)>190&&pixel(frame,x,y,1)>190&&pixel(frame,x,y,2)>190)++n;return n;};
    for(int k=0;k<count;++k){
        const auto r=pixel(k,width/2,height/4,0),g=pixel(k,width/2,height/4,1),b=pixel(k,width/2,height/4,2);
        require(k<8?b>r+65&&b>g+65:r>b+65&&r>g+65,"actual selected color/order wrong");
    }
    const auto before=white(0),first=white(4),gap=white(7),second=white(12),tail=white(count-1);
    std::cerr<<"MIXED_CAPTION white_lower_center="<<before<<","<<first<<","<<gap<<","<<second<<","<<tail<<"\n";
    require(first>before+8&&second>gap+8&&tail<second,"actual authored caption region/time not visible");
}
void noWrite(Store&db,const QString&pid,const QString&job,const QJsonObject&initial){
    require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(initial)&&
        !db.hasRoundEdits(pid,job)&&db.get(N::receiptSpace,job).isEmpty()&&!db.applied(N::appliedKey(job))&&
        db.get("jobs",job).value("status")!="completed","invalid mixed request published native state");
}
}

#ifndef ANTCUT_WHOLE_MULTIROLE_FIXTURE_LIBRARY
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE","1");
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_MULTIROLE_ENABLE","1");
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE","1");
    qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","1");
    try{
        const bool audio48=wav48Mode(app),postWithdrawal=app.arguments().contains("--wav48-post-withdrawal");
        QTemporaryDir tmp;require(tmp.isValid(),"isolated native composition fixture");
        const auto portableCapture=NativeAcceptanceCapture::folder(audio48?"mixed-native48-owned-synthetic":"mixed-native16-owned-synthetic");
        if(!qEnvironmentVariable("ANTCUT_SOURCE_UNDERSTANDING_CAPTURE").isEmpty()){
            tmp.setAutoRemove(false);std::cerr<<"OWNED_MIXED_FIXTURE_ROOT "<<tmp.path().toStdString()<<"\n";
        }
        const auto root=tmp.filePath("library"),base=QFileInfo(tmp.path()).canonicalFilePath();
        const auto origin=base+"/fixture-original.wav",external=base+"/fixture-voice.wav",srt=base+"/fixture-captions.srt",
            omitted=base+"/fixture-unused-captions.srt";
        putBytes(origin,toneWav(6000,640,8000,{{200,1800}}));
        putBytes(external,toneWav(4000,1000,12000,{{300,1600},{2250,3600}},audio48?48000:16000));
        putBytes(srt,"1\n00:00:00,600 --> 00:00:01,300\nFIRST TITLE\n\n2\n00:00:02,600 --> 00:00:03,400\nSECOND TITLE\n");
        putBytes(omitted,"1\n00:00:00,100 --> 00:00:01,000\nOMITTED-LITERAL-CANARY\n");
        const auto blue=makeVideo(tmp,"PRIVATE-blue-input","blue",origin),red=makeVideo(tmp,"PRIVATE-red-input","red"),
            peer=makeVideo(tmp,"PEER-PRIVATE-SOURCE","yellow");
        QHash<QString,QString> hashes;
        for(const auto&path:{blue,red,peer,origin,external,srt,omitted}){const auto h=sha(path);require(C::fingerprint(h),"fixture source hash missing");hashes[path]=h;}
        Endpoint ep;ep.captureImages=true;QString pid,peerPid,mixedJob;
        QJsonObject initial,after,peerBefore,receipt;
        {
            MediaEngine media;Studio studio(root,&media);Store db(root);
            for(const auto&entry:{qMakePair(QString("vision-native-mixed-fixture"),QString("image-model")),qMakePair(QString("planner-native-mixed-fixture"),QString("edit-model"))})
                require(studio.saveConnection({{"id",entry.first},{"name",entry.first},{"kind","api"},{"model",entry.second},
                    {"vision",entry.second=="image-model"},{"visionModel",entry.second},{"visionAuto",false},
                    {"endpoint",ep.url().section('?',0,0)}}),studio.error());
            studio.newProject("PEER-PRIVATE-PROJECT");peerPid=studio.projectId();
            studio.importBinUrls({QUrl::fromLocalFile(peer)});
            wait([&]{return db.get("documents",peerPid).value("assets").toArray().size()==1&&!studio.busy();},"native peer import");
            peerBefore=db.get("documents",peerPid);
            studio.newProject("MIXED-PRIVATE-PROJECT");pid=studio.projectId();
            studio.setActiveConnectionId("vision-native-mixed-fixture");
            studio.importBinUrls({QUrl::fromLocalFile(blue),QUrl::fromLocalFile(red),QUrl::fromLocalFile(external),QUrl::fromLocalFile(srt),QUrl::fromLocalFile(omitted)});
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==5&&!studio.busy();},"five actual native source imports");
            initial=db.get("documents",pid);require(initial.value("clips").toArray().isEmpty(),"native fixture timeline not blank");
            QHash<QString,QString> ids;
            QStringList privateMarkers{pid,peerPid,"PEER-PRIVATE-PROJECT","MIXED-PRIVATE-PROJECT"};
            for(const auto&path:hashes.keys())privateMarkers<<path<<hashes.value(path)<<QFileInfo(path).fileName();
            for(auto v:initial.value("assets").toArray()){
                const auto row=v.toObject();ids[row.value("path").toString()]=row.value("id").toString();
                privateMarkers<<row.value("id").toString();
            }
            for(auto v:peerBefore.value("assets").toArray())privateMarkers<<v.toObject().value("id").toString();
            require(ids.contains(blue)&&ids.contains(red)&&ids.contains(external)&&ids.contains(srt)&&ids.contains(omitted),"actual native IDs missing");
            const auto prior=jobIds(db);studio.prepareSourceRecognition("start");
            wait([&]{return studio.sourceRecognitionConsent().value("state").toString()=="ready";},"actual recognition consent");
            const auto consent=studio.sourceRecognitionConsent();
            require(consent.value("sourceCount").toInt()==5&&consent.value("videoCount").toInt()==2&&
                consent.value("audioCount").toInt()==1&&consent.value("subtitleCount").toInt()==2&&ep.models.isEmpty(),
                "explicit native consent scope or unauthorized preflight post");
            studio.confirmSourceRecognition(consent.value("token").toString());
            const auto qjob=created(db,prior,pid,true),queue=db.get("jobs",qjob).value("sourceUnderstandingQueue").toString();
            wait([&]{
                if(ep.pending){
                    require(ep.models.last()=="image-model"&&!ep.lastImages.isEmpty()&&
                        !ep.lastRaw.contains("OMITTED-LITERAL-CANARY")&&!ep.lastRaw.contains("FIRST TITLE"),"visual wire improperly contained authored or other modalities");
                    const auto im=ep.lastImages.first();auto c=im.pixelColor(im.width()/2,im.height()/2);
                    if(c.blue()>c.red()+65)answerVisual(ep,"blue",hashes.value(blue),blue);
                    else answerVisual(ep,"red",hashes.value(red),red);
                }
                return terminal(db.get("jobs",qjob));
            },"actual mixed recognition complete");
            require(db.get("jobs",qjob).value("status")=="completed"&&db.get("documents",pid)==initial&&ep.models.size()==2,
                "recognition changed timeline, omitted source scope or repeated visual call");
            privateMarkers<<qjob<<queue;
            for(const auto&id:ids){
                auto row=C::item(C::state(db,queue),id);privateMarkers<<row.value("localReceiptId").toString()<<row.value("localCatalogKey").toString()<<row.value("catalogKey").toString();
                for(auto v:row.value("chunks").toArray()){
                    const auto rid=v.toObject().value("receiptId").toString();privateMarkers<<rid;
                    const auto rr=C::verifiedReceipt(db,rid,db.get(C::catalogSpace,row.value("catalogKey").toString()));
                    privateMarkers<<rr.value("rawRef").toString()<<rr.value("chunkId").toString();
                }
                const auto local=db.get(C::localReceiptSpace,row.value("localReceiptId").toString());
                privateMarkers<<local.value("producerReceiptId").toString();
            }
            studio.setActiveConnectionId("planner-native-mixed-fixture");
            if(audio48){
                requireActual48(db,pid,queue,ids.value(external));
                qputenv("ANTCUT_SOURCE_UNDERSTANDING_WAV48_MULTIROLE_ENABLE","0");
                require(!studio.mixedCompositionView().value("eligible").toBool(),"default-OFF consumer must not advertise native48 composition");
                quiet(ep,2);qputenv("ANTCUT_SOURCE_UNDERSTANDING_WAV48_MULTIROLE_ENABLE","1");
            }
            const auto view=studio.mixedCompositionView();
            require(!view.isEmpty(),"native explicit mixed composition view missing");
            const QVariantList pictureIds{ids.value(blue),ids.value(red)};
            const QString goal="按画面内容剪成四秒短片，保留原声，使用已选独立音轨和原始字幕时钟";
            const auto submit=[&](){
                const auto before=jobIds(db);
                require(studio.submitMixedComposition(queue,pictureIds,ids.value(external),"voice",.5,ids.value(srt),goal,studio.mixedCompositionView().value("routeFingerprint").toString()),studio.error());
                return created(db,before,pid,false);
            };
            // A cross-project/native wrong role cannot acquire planner authority.
            const auto beforeInvalid=jobIds(db);const int beforePosts=ep.models.size();
            require(!studio.submitMixedComposition(queue,pictureIds,ids.value(srt),"voice",.5,ids.value(srt),goal,studio.mixedCompositionView().value("routeFingerprint").toString()),
                "wrong-role source admitted by native input");
            quiet(ep,beforePosts);require(jobIds(db)==beforeInvalid&&db.get("documents",pid)==initial,"wrong-role input wrote job/timeline");
            require(!studio.submitMixedComposition(queue,pictureIds,ids.value(external),"voice",.5,ids.value(srt),goal,QString(64,'0')),
                "stale/unapproved provider route acquired authority");
            quiet(ep,beforePosts);require(jobIds(db)==beforeInvalid&&db.get("documents",pid)==initial,"stale destination wrote job/timeline");
            QJsonObject replay;
            QStringList negativeModes{"role","raw","extra","duplicate","stale","cancel"};
            if(audio48)negativeModes.append("runtime_withdrawn");
            for(const auto&mode:negativeModes){
                const int posts=ep.models.size();auto job=submit();
                wait([&]{return ep.pending||terminal(db.get("jobs",job));},"actual native negative planner");
                if(!ep.pending){
                    const auto lost=db.get("jobs",job);
                    qWarning()<<"MIXED_PRE_DISPATCH_FAILURE"<<mode<<lost.value("status")<<lost.value("stage")<<lost.value("phase")<<lost.value("error")
                        <<"attempted"<<lost.value("mixedCompositionAttempted")<<"nativeRevision"<<db.get("documents",pid).value("revision");
                }
                require(ep.pending,"negative fixture failed to reach actual mixed planner");
                auto markers=privateMarkers;markers<<job<<db.get("jobs",job).value("messageId").toString();
                const auto p=actualProjection(ep,markers);
                auto candidate=makeCandidate(p);
                if(mode=="role"){
                    auto roles=candidate.value("roles").toArray();auto r=roles.first().toObject();r["gain"]=.9;roles[0]=r;candidate["roles"]=roles;
                    replay=makeCandidate(p);
                }else if(mode=="raw"){
                    auto ss=candidate.value("segments").toArray();auto r=ss.first().toObject();r["sourceAlias"]=ids.value(blue);ss[0]=r;candidate["segments"]=ss;
                }else if(mode=="extra"){candidate["unknown"]="extra";}
                else if(mode=="stale"){candidate=replay;}
                else if(mode=="cancel")studio.cancelJob(job);
                else if(mode=="runtime_withdrawn")qputenv("ANTCUT_SOURCE_UNDERSTANDING_WAV48_MULTIROLE_ENABLE","0");
                if(mode=="duplicate"){
                    auto bytes=QJsonDocument(candidate).toJson(QJsonDocument::Compact);bytes.insert(1,"\"version\":1,");
                    ep.answer(7,0,QString::fromUtf8(bytes));
                }else respond(ep,candidate);
                wait([&]{return terminal(db.get("jobs",job));},"actual one-shot invalid/cancelled mixed reply");
                noWrite(db,pid,job,initial);quiet(ep,posts+1);
                if(mode=="runtime_withdrawn")qputenv("ANTCUT_SOURCE_UNDERSTANDING_WAV48_MULTIROLE_ENABLE","1");
            }
            const int beforePlan=ep.models.size();
            mixedJob=submit();
            bool withdrew=false;
            // This is an actual native post-COMMIT UI publication signal.
            // Withdraw only after the durable round exists, before the job
            // claims verified completion. Keep the real saved draft intact.
            const auto revocation=QObject::connect(&studio,&Studio::timelineClipsChanged,&studio,[&]{
                if(!postWithdrawal||withdrew)return;
                const auto live=db.get("jobs",mixedJob);
                if(live.value("stage")=="multirole_native_committed"&&db.hasSingleActiveAIRoundEdit(pid,mixedJob)&&
                   db.get("documents",pid).value("revision").toInteger()==initial.value("revision").toInteger()+1){
                    qputenv("ANTCUT_SOURCE_UNDERSTANDING_WAV48_MULTIROLE_ENABLE","0");withdrew=true;
                }
            });
            wait([&]{return ep.pending||terminal(db.get("jobs",mixedJob));},"real native positive planner dispatch");
            auto markers=privateMarkers;markers<<mixedJob<<db.get("jobs",mixedJob).value("messageId").toString();
            respond(ep,makeCandidate(actualProjection(ep,markers)));
            wait([&]{return terminal(db.get("jobs",mixedJob));},"native mixed draft commit");
            QObject::disconnect(revocation);
            const auto job=db.get("jobs",mixedJob);after=db.get("documents",pid);receipt=db.get(N::receiptSpace,mixedJob);
            if(postWithdrawal){
                require(withdrew&&job.value("status")=="failed"&&job.value("savedTimelineEdit")==true&&
                    job.value("outcomePartial")==true&&job.value("outcomeNotVerified")==true&&job.value("outcomeVerified")!=true,
                    "post-COMMIT runtime withdrawal must retain draft but never claim verification");
                qputenv("ANTCUT_SOURCE_UNDERSTANDING_WAV48_MULTIROLE_ENABLE","1");
            }
            require(job.value("status")==QString(postWithdrawal?"failed":"completed")&&db.hasSingleActiveAIRoundEdit(pid,mixedJob)&&db.applied(N::appliedKey(mixedJob))&&
                after.value("revision").toInteger()==initial.value("revision").toInteger()+1&&after.value("assets")==initial.value("assets")&&
                receipt.value("beforeHash")==ScopeEvidence::snapshotHash(initial)&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&
                receipt.value("authoredAssociations").toObject().size()==2,"native one-round mixed composition publication failed");
            const auto rows=after.value("clips").toArray();require(rows.size()==5,"native actual role rows missing");
            auto v1=rows.at(0).toObject(),v2=rows.at(1).toObject(),a=rows.at(2).toObject(),c1=rows.at(3).toObject(),c2=rows.at(4).toObject();
            require(v1.value("assetId")==ids.value(blue)&&v2.value("assetId")==ids.value(red)&&
                v1.value("startMs")==0&&v1.value("inMs")==0&&v1.value("durationMs")==2000&&
                v2.value("startMs")==2000&&v2.value("inMs")==0&&v2.value("durationMs")==2000&&
                a.value("assetId")==ids.value(external)&&a.value("track")=="voice"&&a.value("startMs")==0&&a.value("inMs")==0&&a.value("durationMs")==4000&&a.value("volume")==.5&&
                c1.value("track")=="subtitle"&&c2.value("track")=="subtitle"&&c1.value("startMs")==600&&c2.value("startMs")==2600&&
                c1.value("durationMs")==700&&c2.value("durationMs")==800&&c1.value("text")=="FIRST TITLE"&&c2.value("text")=="SECOND TITLE",
                "actual editable native row ids/roles/time/source mismatch");
            require(studio.exportTasks().isEmpty(),"native mixed composition auto-exported");
            quiet(ep,beforePlan+1);
            const auto out=tmp.filePath("mixed-draft-export.mp4");studio.exportTo(QUrl::fromLocalFile(out));
            wait([&]{return QFileInfo(out).size()>0&&!media.exporting();},"separately requested actual native export");
            const auto capture=qEnvironmentVariable("ANTCUT_SOURCE_UNDERSTANDING_CAPTURE");
            if(!capture.isEmpty()){
                const auto folder=QDir(capture).filePath("mixed-render-diagnostic");
                require(QDir().mkpath(folder),"cannot create synthetic render capture directory");
                for(const auto&f:{qMakePair(blue,QString("blue-original.mp4")),qMakePair(red,QString("red-noaudio.mp4")),
                    qMakePair(origin,QString("source-original.wav")),qMakePair(external,QString("external-role.wav")),
                    qMakePair(srt,QString("authored-source.srt")),qMakePair(out,QString("mixed-draft-export.mp4"))})
                    require(QFile::copy(f.first,QDir(folder).filePath(f.second)),"cannot capture synthetic mixed media");
            }
            renderOracle(out,blue,external);
            NativeAcceptanceCapture::files(portableCapture,{{blue,"blue-original.mp4"},{red,"red-original.mp4"},{peer,"peer-original.mp4"},{origin,"video-original.wav"},{external,"external-original.wav"},{srt,"authored-original.srt"},{out,"draft-export.mp4"}});
            NativeAcceptanceCapture::json(portableCapture,"native-round.json",{{"before",initial},{"after",after},{"job",job},{"receipt",receipt},{"audioProducer",audio48?requireActual48(db,pid,queue,ids.value(external)):QJsonObject{}}});
            for(const auto&path:hashes.keys())require(sha(path)==hashes.value(path),"source bytes changed by recognition/edit/export");
            require(db.get("documents",peerPid)==peerBefore,"peer project changed");
            studio.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(initial),"one native round undo must restore original blank");
            studio.redo();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"native whole role redo not exact");
            quiet(ep,beforePlan+1);
        }
        {
            const int posts=ep.models.size();MediaEngine media;Studio studio(root,&media);Store db(root);
            studio.openProject(pid);studio.resumeAfterOpen();quiet(ep,posts);
            require(db.get("jobs",mixedJob).value("status")==QString(postWithdrawal?"failed":"completed")&&db.get(N::receiptSpace,mixedJob)==receipt&&
                db.hasSingleActiveAIRoundEdit(pid,mixedJob)&&ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),
                "cold open lost or repeated mixed native draft");
            require(db.get("documents",peerPid)==peerBefore,"cold peer project drift");
            NativeAcceptanceCapture::json(portableCapture,"cold.json",{{"document",db.get("documents",pid)},{"job",db.get("jobs",mixedJob)}});
            for(const auto&path:hashes.keys())require(sha(path)==hashes.value(path),"cold original byte drift");
        }
        std::cerr<<"MIXED_STUDIO_NATIVE_ACTUAL recognition=1 scoped_loopback=1 native_one_round=1 manual_export=1 pixels_pcm_caption=1 undo_redo_cold=1 invalid_zero_write=1\n";
        if(postWithdrawal)std::cerr<<"NATIVE48_POST_COMMIT_RUNTIME_WITHDRAWAL retains_one_round=1 verified_success=0 cold=1\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}

#endif
