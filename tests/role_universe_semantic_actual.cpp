// Actual native pre-selection universe qualification. No Studio owner-to-planner route yet.
// No actual online model claim; genuine original-source JPEG/PCM/SRT
// recognition, controlled loopback visual reply, zero edit-provider calls.
#define main role_v2_existing_recognition_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "rolecompositionuniverse.h"
#include "projectroute.h"
#include "rolecompositioncommit.h"
#include "rolecompositiondiscovery.h"
#include "core/sourceunderstandingcatalog.h"
#include "media/sourcemultirolew48proof.h"
#include "native_acceptance_capture.h"
#include <QtEndian>
#include <cmath>

namespace V2C=RoleCompositionCommit;
namespace V2D=SourceUnderstandingMultiRoleDiscovery::RoleV2;
namespace Cat=SourceUnderstandingCatalog;
namespace {
void writeSource(const QString&p,const QByteArray&b){QFile f(p);require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(b)==b.size()&&f.flush(),"isolated source bytes");}
QByteArray tone(int ms,int hz,int amp,const QList<QPair<int,int>>&windows,int rate){
    const int perMs=rate/1000,n=ms*perMs,len=n*2;QByteArray out;
    auto u32=[&](quint32 v){char b[4];qToLittleEndian(v,b);out.append(b,4);};
    auto u16=[&](quint16 v){char b[2];qToLittleEndian(v,b);out.append(b,2);};
    out.append("RIFF");u32(36+len);out.append("WAVEfmt ");u32(16);u16(1);u16(1);u32(rate);u32(rate*2);u16(2);u16(16);
    out.append("data");u32(len);constexpr double pi=3.14159265358979323846;
    for(int i=0;i<n;++i){bool audible=false;for(const auto&w:windows)audible|=i>=w.first*perMs&&i<w.second*perMs;
        u16(quint16(audible?qint16(std::lround(amp*std::sin(2*pi*hz*i/rate))):0));}
    return out;
}
QString freshJob(Store&db,const QSet<QString>&before,const QString&pid){
    QString id;wait([&]{for(auto v:db.list("jobs")){const auto j=v.toObject();const auto jid=j.value("id").toString();
        if(j.value("projectId")==pid&&!before.contains(jid)){require(id.isEmpty()||id==jid,"unexpected second job");id=jid;}}
        return !id.isEmpty();},"actual owner job",30000);return id;
}
void idle(Endpoint&ep,int posts,int ms=350){
    QElapsedTimer t;t.start();while(t.elapsed()<ms){QCoreApplication::processEvents(QEventLoop::AllEvents,20);QThread::msleep(4);}
    require(!ep.pending&&ep.models.size()==posts,"unexpected edit-provider dispatch");
}

}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE","1");
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_MULTIROLE_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE","1");
    qputenv("ANTCUT_SOURCE_UNDERSTANDING_WAV48_ENABLE","1");qputenv("ANTCUT_SOURCE_UNDERSTANDING_WAV48_MULTIROLE_ENABLE","1");
    qputenv("ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","1");qputenv("ANTCUT_ROLE_COMPOSITION_V2_ENABLE","1");
    qputenv("ANTCUT_ROLE_COMPOSITION_UNIVERSE_ENABLE","1");
    namespace V=SourceUnderstandingMultiRoleDiscovery::RoleUniverse;
    namespace K=RoleCompositionSkeleton;
    try{
        require(!Source48QueueProof::configuredFingerprint().isEmpty(),"actual pinned native48 runtime required");
        QTemporaryDir tmp;require(tmp.isValid(),"isolated actual universe fixture");
        const auto cap=NativeAcceptanceCapture::folder("role-universe-semantic-actual"),root=tmp.filePath("library"),base=QFileInfo(tmp.path()).canonicalFilePath();
        const auto voice=base+"/narration-original.wav",srt=base+"/existing-lines.srt";
        writeSource(voice,tone(5000,1000,12000,{{300,1200},{2600,4800}},48000));
        writeSource(srt,"1\n00:00:00,300 --> 00:00:01,200\nMORNING WALK\n\n2\n00:00:03,100 --> 00:00:04,500\nLATER VIEW\n");
        const auto first=makeVideo(tmp,"walk-source","red"),second=makeVideo(tmp,"view-source","blue"),
            third=makeVideo(tmp,"other-choice","lime"),excluded=makeVideo(tmp,"not-selected","yellow");
        QHash<QString,QString> digests;for(const auto&p:{first,second,third,excluded,voice,srt})digests[p]=sha(p);
        Endpoint ep;ep.captureImages=true;MediaEngine media;Studio studio(root,&media);Store db(root);
        require(studio.saveConnection({{"id","role-universe-connection"},{"name","visual-route"},{"kind","api"},{"model","image-model"},
            {"vision",true},{"visionModel","image-model"},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),studio.error());
        studio.newProject("Current isolated mixed draft");const auto pid=studio.projectId();studio.setActiveConnectionId("role-universe-connection");
        studio.importBinUrls({QUrl::fromLocalFile(first),QUrl::fromLocalFile(second),QUrl::fromLocalFile(third),QUrl::fromLocalFile(excluded),
            QUrl::fromLocalFile(voice),QUrl::fromLocalFile(srt)});
        wait([&]{return db.get("documents",pid).value("assets").toArray().size()==6&&!studio.busy();},"actual imports");
        const auto doc=db.get("documents",pid);require(doc.value("clips").toArray().isEmpty(),"initial blank");
        QHash<QString,QString> ids;for(auto v:doc.value("assets").toArray()){const auto a=v.toObject();ids[a.value("path").toString()]=a.value("id").toString();}
        require(ids.size()==6,"six native identities");
        const auto jobs=jobIds(db);studio.prepareSourceRecognition("start");
        wait([&]{return studio.sourceRecognitionConsent().value("state").toString()=="ready";},"actual recognition consent");
        const auto consent=studio.sourceRecognitionConsent();
        require(consent.value("sourceCount")==6&&consent.value("videoCount")==4&&consent.value("audioCount")==1&&consent.value("subtitleCount")==1,"exact native recognition scope");
        studio.confirmSourceRecognition(consent.value("token").toString());const auto recognition=freshJob(db,jobs,pid);
        QSet<QString> recognized;
        const auto classify=[&](const QImage&im){
            const auto c=im.pixelColor(im.width()/2,im.height()/2);
            if(c.blue()>c.red()+65&&c.blue()>c.green()+65)return second;
            if(c.red()>c.green()+65&&c.red()>c.blue()+65)return first;
            if(c.green()>c.red()+65&&c.green()>c.blue()+65)return third;
            if(c.red()>c.blue()+65&&c.green()>c.blue()+65)return excluded;
            return QString{};
        };
        wait([&]{
            if(ep.pending){
                require(ep.models.last()=="image-model"&&!ep.lastImages.isEmpty()&&!ep.lastRaw.contains("MORNING WALK"),"visual-only dispatch");
                const auto source=classify(ep.lastImages.first());require(!source.isEmpty()&&!recognized.contains(source),"distinct actual sources");
                const auto frames=ep.lastPlan.value("frames").toArray();require(frames.size()==ep.lastImages.size()&&ep.textCount==1&&ep.lastPlan.size()==1,"exact frame plan");
                QJsonArray observations;
                for(qsizetype i=0;i<frames.size();++i){
                    require(classify(ep.lastImages.at(i))==source&&!ep.lastRaw.contains(digests.value(source).toUtf8())&&!ep.lastRaw.contains(source.toUtf8()),"actual pixel binding and no source ID/path");
                    const QString scene=source==first?"scarlet scene":source==second?"cobalt scene":source==third?"green scene":"yellow scene";
                    observations.append(QJsonObject{{"frameId",frames.at(i).toObject().value("frameId")},{"scene",scene},
                        {"events",QJsonArray{"stationary frame"}},{"visibleText",QJsonArray{}}});
                }
                recognized.insert(source);ep.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"frames",observations}}).toJson(QJsonDocument::Compact)));
            }
            return terminal(db.get("jobs",recognition));},"real recognition queue");
        const auto qjob=db.get("jobs",recognition);const auto queue=qjob.value("sourceUnderstandingQueue").toString();const auto state=Cat::state(db,queue);
        require(qjob.value("status")=="completed"&&recognized.size()==4&&ep.models.size()==4&&db.get("documents",pid)==doc,"recognition persisted without edit");
        const QString text="Choose pictures from the three explicitly selected sources to make a contrasting two-shot sequence, with the fixed full voice and authored captions.";
        const auto dest=V::destination(db.get("connections","role-universe-connection"),"image-model");require(!dest.isEmpty(),"approved fixture destination");
        const auto interval=QJsonArray{QJsonObject{{"startMs",0},{"endMs",6000}}};
        const QJsonArray candidates{ids.value(first),ids.value(second),ids.value(third)};
        auto owner=newId(),job=newId();
        QJsonObject authority{{"version",1},{"project",pid},{"owner",owner},{"job",job},{"epoch","0"},{"revision",doc.value("revision")},
            {"beforeHash",ScopeEvidence::snapshotHash(doc)},{"ownerHash",ScopeEvidence::promptHash(text)},{"queue",queue},{"queueGeneration",state.value("generation")},
            {"routeHash",SourceUnderstanding::hash(dest)},{"total",QJsonObject{{"mode","voice_end"}}},{"goal","make a contrasting two-shot sequence"},
            {"audio",QJsonObject{{"assetId",ids.value(voice)},{"purpose","voice"},{"track","voice"},{"timelineStartMs",0},{"sourceInMs",0},{"durationMs",5000},{"gain",.5}}},
            {"caption",QJsonObject{{"assetId",ids.value(srt)},{"timelineOffsetMs",0},{"preserveAll",true}}},
            {"slots",QJsonArray{QJsonObject{{"assets",candidates}},QJsonObject{{"assets",candidates}}}},
            {"videos",QJsonObject{{ids.value(first),interval},{ids.value(second),interval},{ids.value(third),interval}}},
            {"canvas",QJsonObject{{"width",doc.value("width")},{"height",doc.value("height")},{"fps",doc.value("fps")},{"resizeDimensions",false},{"fixFPS",false}}},
            {"protections",QJsonObject{{"preserveSourceAudio",true},{"noGenerated",true},{"noMusic",true},{"noExport",true}}}};
        QJsonObject ownerRow,jobRow;
        auto persist=[&]{
            auto route=ProjectRoute::resolve(text,pid,db.list("projects"));require(route.state==ProjectRoute::State::Active,"active owner route");
            const auto certificate=ProjectRoute::certificate(route,pid,owner,text,doc);
            ownerRow={{"id",owner},{"role","user"},{"text",text},{"status","running"},{"connectionId","role-universe-connection"},{"requestedModel","image-model"},
                {"ownerProjectRoute",certificate},{V::authorityKey,authority},{V::routeKey,dest}};
            jobRow={{"id",job},{"scope",pid},{"projectId",pid},{"messageId",owner},{"prompt",text},{"status","running"},{"stage",V::stage},
                {"requiresTimelineEdit",true},{"connectionId","role-universe-connection"},{"requestedModel","image-model"},
                {"ownerProjectRoute",certificate},{V::authorityKey,authority},{V::routeKey,dest},{"commands",QJsonArray{}}};
            db.transaction([&]{db.put("chat/"+pid,owner,ownerRow);db.put("jobs",job,jobRow);});
        };
        bool active=true;auto lease=[&](const QJsonObject&a,const QJsonObject&d,const QJsonObject&o,const QJsonObject&j){return active&&a==authority&&d==doc&&o==ownerRow&&j==jobRow;};
        persist();auto monitor=std::make_shared<ProposalSourceProof::Monitor>();auto run=V::freeze(db,authority,lease,monitor);
        require(bool(run),"actual scope candidate universe freeze");V::cancel(run);auto cancelled=V::verifyAsync(run);cancelled.waitForFinished();require(!cancelled.result(),"cancelled before worker");
        db.transaction([&]{auto o=ownerRow,j=jobRow;o["status"]="done";j["status"]="cancelled";db.put("chat/"+pid,owner,o);db.put("jobs",job,j);});
        require(!V::freeze(db,authority,lease,std::make_shared<ProposalSourceProof::Monitor>()),"cancelled prior owner cannot revive");
        owner=newId();job=newId();authority["owner"]=owner;authority["job"]=job;persist();monitor=std::make_shared<ProposalSourceProof::Monitor>();
        run=V::freeze(db,authority,lease,monitor);require(bool(run),"new actual scope universe");
        auto future=V::verifyAsync(run);wait([&]{return future.isFinished();},"native held proof");const auto verified=future.result();
        const auto qualified=V::qualified(db,run,verified);require(!qualified.isEmpty()&&qualified.value("sources").toObject().size()==5&&
            !qualified.value("sources").toObject().contains(ids.value(excluded)),"all candidates and fixed local roles only");
        auto replay=V::verifyAsync(run);replay.waitForFinished();require(!replay.result(),"verification is one shot");
        auto frozen=K::Frozen::freeze(authority,qualified,doc,K::freshNonce(),true);const auto projection=frozen.providerProjection();
        const auto wire=K::wire(projection);require(frozen.frozen()&&wire.contains("scarlet scene")&&wire.contains("cobalt scene")&&wire.contains("green scene")&&
            !wire.contains("yellow scene")&&!wire.contains("MORNING WALK")&&projection.value("unobservedTime")=="unknown","strict actual sampled semantic universe");
        for(const auto&p:digests.keys())require(!wire.contains(digests.value(p).toUtf8())&&!wire.contains(p.toUtf8())&&!wire.contains(ids.value(p).toUtf8()),"no native IDs/paths/digests in selection wire");
        // Controlled independent candidate based only on the actual observed
        // semantic projection. Not a dispatched model or native edit claim.
        QJsonArray segments;for(auto word:{"scarlet scene","cobalt scene"}){
            bool found=false;for(auto v:projection.value("videos").toArray()){
                const auto row=v.toObject();for(auto z:row.value("observations").toArray()){
                    const auto obs=z.toObject();if(obs.value("semantic").toObject().value("scene")!=word)continue;
                    const auto at=obs.value("sampleMs").toInteger(-1);const qint64 in=qMax(qint64(0),qMin(at,qint64(3500)));
                    const auto slot=projection.value("slots").toArray().at(segments.size()).toObject().value("slot");
                    segments.append(QJsonObject{{"slot",slot},{"source",row.value("source")},{"sourceInMs",in},{"durationMs",2500},
                        {"timelineStartMs",segments.isEmpty()?0:2500},{"observation",obs.value("observation")}});found=true;break;
                }if(found)break;
            }require(found,"actual literal choice");
        }
        const auto candidate=QJsonObject{{"version",1},{"dispatch",projection.value("dispatch")},{"segments",segments}};
        const auto result=frozen.consume(K::wire(candidate),authority,qualified,doc);require(bool(result)&&frozen.bindingCurrent(result.binding,result.draft,authority,qualified,doc),"exact lowered candidate current");
        const auto grant=V2D::qualify(db,result.draft);require(!grant.isEmpty()&&grant.value("sources").toObject().size()==4&&
            !grant.value("sources").toObject().contains(ids.value(third)),"independent actual selected subset V2 qualification");
        require(db.get("documents",pid)==doc&&!db.hasRoundEdits(pid,job)&&ep.models.size()==4,"qualification no edit/provider");
        for(const auto&p:digests.keys())require(sha(p)==digests.value(p),"source bytes unchanged before negative");
        NativeAcceptanceCapture::json(cap,"actual-semantic-universe.json",{{"document",doc},{"recognition",qjob},{"authority",authority},
            {"qualified",qualified},{"projection",projection},{"candidate",candidate},{"derivedDraft",result.draft},{"selectedGrant",grant},{"actualVisionPosts",ep.models.size()}});
        NativeAcceptanceCapture::files(cap,{{first,"first.mp4"},{second,"second.mp4"},{third,"third.mp4"},{excluded,"excluded.mp4"},{voice,"original.wav"},{srt,"original.srt"}});
        // Change an allowed but not chosen actual source after selection.
        // Only this test-generated file is replaced; original captured copy
        // retained. All-candidate basis must be invalid despite selected
        // subset native qualification previously having succeeded.
#ifdef Q_OS_WIN
        // The real Windows held handle is expected to deny replacement.
        // If actual policy permits replacement, the stale all-source check
        // must reject; never count a failed mutation as observed mutation.
        if(!QFile::remove(third)){
            require(sha(third)==digests.value(third)&&V::heldCurrent(run,verified,doc),"actual held Windows source unchanged");
            std::cerr<<"Windows held source replacement denied\n";
        }else{
            require(QFile::copy(excluded,third)&&sha(third)!=digests.value(third),"actual Windows unchosen source replacement");
            require(!V::heldCurrent(run,verified,doc)&&V::qualified(db,run,verified).isEmpty(),"actual Windows successful replacement revokes lease");
        }
#else
        require(QFile::remove(third)&&QFile::copy(excluded,third)&&sha(third)!=digests.value(third),"actual unchosen source replaced");
        require(!V::heldCurrent(run,verified,doc)&&V::qualified(db,run,verified).isEmpty(),"actual unchosen source change revokes all-candidate lease");
#endif
        require(db.get("documents",pid)==doc&&!db.hasRoundEdits(pid,job)&&ep.models.size()==4,"negative no edit/provider");
        V::cancel(run);require(V::qualified(db,run,verified).isEmpty(),"cancelled after worker");
        std::cerr<<"ROLE_UNIVERSE_SEMANTIC_ACTUAL selected=3 fixedRoles=2 excluded=1 visionPosts=4 nativeSubset=1 zeroEdit=1 heldUnchosenControl=1 cancel=1; no planner/native commit\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<"ROLE_UNIVERSE_SEMANTIC_ACTUAL failure: "<<e.what()<<"\n";return 1;}
}
