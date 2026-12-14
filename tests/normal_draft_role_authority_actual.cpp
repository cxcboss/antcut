// Actual native pre-selection universe qualification. No Studio owner-to-planner route yet.
// No actual online model claim; genuine original-source JPEG/PCM/SRT
// recognition, controlled loopback visual reply, zero edit-provider calls.
#define main role_v2_existing_recognition_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "rolecompositionuniverse.h"
#include "normaldraftroleauthority.h"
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
// Actual recognition and local native qualification/commit test-only seam.
// No actual interpreter or planner POST, Studio normal-send host or model-quality claim.
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    const QString mode=argc>1?QString::fromLocal8Bit(argv[1]):"mixed";
    const bool musicOnly=mode=="music_only";
    const bool wrongScope=mode=="wrong_scope",badClock=mode=="bad_clock",revoked=mode=="revoked",wrongRole=mode=="wrong_role";
    if(!QStringList{"mixed","music_only","wrong_scope","bad_clock","revoked","wrong_role","wrong_epoch","wrong_generation","wrong_child","wrong_route"}.contains(mode))return 2;
    for(auto f:{"ANTCUT_SOURCE_UNDERSTANDING_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE",
        "ANTCUT_SOURCE_UNDERSTANDING_WAV48_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_WAV48_MULTIROLE_ENABLE",
        "ANTCUT_SOURCE_AUDIO_CACHE_ENABLE","ANTCUT_ROLE_COMPOSITION_V2_ENABLE","ANTCUT_ROLE_COMPOSITION_UNIVERSE_ENABLE",
        "ANTCUT_ROLE_COMPOSITION_OPTIONAL_ROLES_ENABLE"})qputenv(f,"1");
    namespace N=NormalDraftRoleAuthority;namespace A=NormalDraftIntentProposal;
    namespace S=RoleCompositionSkeleton;namespace U=SourceUnderstandingMultiRoleDiscovery::RoleUniverse;
    try{
        require(!Source48QueueProof::configuredFingerprint().isEmpty(),"exact native48 runtime required");
        QTemporaryDir tmp;require(tmp.isValid(),"isolated generated fixture");const auto root=tmp.filePath("library"),base=QFileInfo(tmp.path()).canonicalFilePath();
        const auto voice=base+"/synthetic-voice-733.wav",music=base+"/synthetic-music-1133.wav",srt=base+"/authored-title-example.srt";
        const auto red=makeVideo(tmp,"fixture-red-river","red"),blue=makeVideo(tmp,"fixture-blue-sky","blue");
        writeSource(music,tone(5000,1133,8000,{{0,5000}},16000));
        QStringList files{red,blue,music};
        if(!musicOnly){writeSource(voice,tone(4000,733,10000,{{0,4000}},48000));
            writeSource(srt,"1\n00:00:00,500 --> 00:00:01,400\nRIVER LIGHT\n\n2\n00:00:03,000 --> 00:00:04,000\nSKY VIEW\n");files<<voice<<srt;}
        QHash<QString,QString> digests;for(auto p:files)digests[p]=sha(p);
        const auto cap=NativeAcceptanceCapture::folder("normal-role-authority-"+mode);
        Endpoint ep;ep.captureImages=true;MediaEngine media;Studio studio(root,&media);Store db(root);
        const QString cid="fixture-native-role-adapt";const auto endpoint=ep.url().section('?',0,0);
        const QJsonObject cfg{{"kind","api"},{"endpoint",endpoint},{"model","image-model"}};
        require(studio.saveConnection({{"id",cid},{"name","Local interpretation fixture"},{"kind","api"},{"model","image-model"},
            {"vision",true},{"visionModel","image-model"},{"visionAuto",false},{"endpoint",endpoint}}),studio.error());
        studio.newProject("Independent synthetic sequence");const auto pid=studio.projectId();studio.setActiveConnectionId(cid);
        QVariantList urls;for(auto p:files)urls.append(QUrl::fromLocalFile(p));studio.importBinUrls(urls);
        wait([&]{return db.get("documents",pid).value("assets").toArray().size()==files.size()&&!studio.busy();},"actual imports");
        const auto doc=db.get("documents",pid);QHash<QString,QString> ids;QStringList selected;
        for(auto v:doc.value("assets").toArray()){
            const auto row=v.toObject();ids[row.value("path").toString()]=row.value("id").toString();selected<<row.value("id").toString();}
        const auto mid=newId(),jid=newId();const QString text="Create an editable coherent sequence with the imported material.";
        bool active=true;A::Session interpretation;auto current=[&]{return active&&studio.projectId()==pid&&db.get("documents",pid)==doc;};
        require(interpretation.prepare(text,doc,pid,mid,jid,"whole_imported",selected,cfg,current),"local native interpretation admission");
        const auto wire=interpretation.takeWire(doc,cfg,current);const auto shape=NormalDraftIntentWire::inspect(wire);
        require(bool(shape)&&wire.value("writeAuthority")==false&&ep.models.isEmpty(),"no interpreter network or timeline grant");
        // Controlled read-only candidate based solely on actual opaque wire:
        // audio clocks distinguish the synthetic roles without any native ID.
        QString va,ma,ca;QJsonArray pictures;
        for(auto v:wire.value("sources").toArray()){
            const auto r=v.toObject();const auto alias=r.value("source").toString(),kind=r.value("kind").toString();
            if(kind=="video")pictures.append(alias);
            else if(kind=="audio"&&r.value("durationMs")==4000)va=alias;
            else if(kind=="audio"&&r.value("durationMs")==5000)ma=alias;
            else if(kind=="subtitle")ca=alias;
        }
        require(pictures.size()==2&&!ma.isEmpty()&&(musicOnly?(va.isEmpty()&&ca.isEmpty()):(!va.isEmpty()&&!ca.isEmpty())),"actual opaque clock role fixture");
        const QJsonValue null(QJsonValue::Null);
        const auto usedAudio=[](const QString&id,int gain){return QJsonObject{{"state","use"},{"source",id},{"placement","whole_at_zero"},{"gainBp",gain}};};
        const QJsonObject absentAudio{{"state","none"},{"source",null},{"placement",null},{"gainBp",null}};
        const QJsonObject candidate{{"version",2},{"turn",shape.turn},{"kind","draft"},
            {"goal",QJsonObject{{"purpose","coherent_sequence"},{"pace","neutral"},{"visualPriority","coherence"}}},
            {"picture",QJsonObject{{"policy","delegate_bounded"},{"sources",pictures}}},
            {"duration",QJsonObject{{"mode","fixed"},{"minMs",5000},{"maxMs",5000}}},
            {"voice",musicOnly?absentAudio:usedAudio(va,7500)},{"music",usedAudio(ma,2500)},
            {"captions",musicOnly?QJsonObject{{"state","none"},{"source",null},{"placement",null}}:QJsonObject{{"state","use"},{"source",ca},{"placement","authored_clock_at_zero"}}},
            {"protections",QJsonObject{{"preserveVideoAudio",true},{"currentCanvas",true},{"noGenerated",true},{"noExport",true}}},{"unknowns",QJsonArray{}}};
        require(interpretation.consume(S::wire(candidate),doc,cfg,current),"actual local candidate accepted read-only");
        const auto review=interpretation.localReview(doc,cfg,current);
        const auto basis=interpretation.confirm(review.value("confirmation").toString(),review.value("candidateHash").toString(),true,doc,cfg,current);
        require(basis.value("state")=="confirmed_intent_only"&&basis.value("writeAuthority")==false&&db.get("documents",pid)==doc,"explicit local fixture approval still no grant");
        require(interpretation.confirm(review.value("confirmation").toString(),review.value("candidateHash").toString(),true,doc,cfg,current).isEmpty(),"one-shot approval");
        QJsonObject resolution{{"candidateHash",basis.value("candidateHash")},{"epoch","0"},{"total",QJsonObject{{"mode","fixed"},{"ms",5000}}},
            {"minSlots",2},{"maxSlots",2},{"goal","prefer coherent visual sequence"},{"taste","neutral"},{"recognition",QJsonObject{}}};
        // The actual normal GUI owner bridge is not part of this isolated
        // test; only the test-created pending rows stand in for its future
        // durable latch. No attempt to authorize from response alone.
        const auto pr=ProjectRoute::resolve(text,pid,db.list("projects"));require(pr.state==ProjectRoute::State::Active&&pr.effective==text,"exact native route");
        const auto certificate=ProjectRoute::certificate(pr,pid,mid,text,doc);
        const auto destination=U::destination(db.get("connections",cid),"image-model");
        QJsonObject owner{{"id",mid},{"role","user"},{"text",text},{"status","done"},{"connectionId",cid},
            {"requestedModel","image-model"},{"ownerProjectRoute",certificate},{A::marker,basis}};
        QJsonObject job{{"id",jid},{"scope",pid},{"projectId",pid},{"messageId",mid},{"prompt",text},{"status","awaiting_input"},
            {"stage","await_recognition"},{"authorityMode","normal_draft_intent_v2"},{"requiresTimelineEdit",true},{"connectionId",cid},{"requestedModel","image-model"},
            {"ownerProjectRoute",certificate},{A::marker,basis},{"commands",QJsonArray{}}};
        const auto lease=[&](const QJsonObject&b,const QJsonObject&r,const QJsonObject&o,const QJsonObject&j){
            return current()&&b==basis&&r==resolution&&o==owner&&j==job;};
        require(N::compile(db,basis,resolution,cfg,0,lease).isEmpty(),"no row/recognition cannot compile");
        // Separate actual native recognition, not authorization inferred from
        // the candidate. Its own dialog and exact all-import owner only.
        const auto prior=jobIds(db);studio.prepareSourceRecognition("start");
        wait([&]{return studio.sourceRecognitionConsent().value("state")=="ready";},"actual recognition consent");
        const auto consent=studio.sourceRecognitionConsent();
        require(consent.value("sourceCount")==files.size()&&consent.value("videoCount")==2,"exact actual recognition scope");
        studio.confirmSourceRecognition(consent.value("token").toString());const auto rec=freshJob(db,prior,pid);
        QSet<QString> seen;
        wait([&]{
            if(ep.pending){require(!ep.lastImages.isEmpty(),"actual visual JPEG");const auto px=ep.lastImages.first().pixelColor(ep.lastImages.first().width()/2,ep.lastImages.first().height()/2);
                const QString color=px.red()>px.blue()+60?"scarlet view":px.blue()>px.red()+60?"cobalt view":QString{};
                require(!color.isEmpty()&&!seen.contains(color),"unique physical visual observation");seen.insert(color);
                QJsonArray frames;for(auto x:ep.lastPlan.value("frames").toArray())frames.append(QJsonObject{{"frameId",x.toObject().value("frameId")},
                    {"scene",color},{"events",QJsonArray{"stationary view"}},{"visibleText",QJsonArray{}}});
                ep.answer(3,0,QString::fromUtf8(QJsonDocument(QJsonObject{{"frames",frames}}).toJson(QJsonDocument::Compact)));}
            return terminal(db.get("jobs",rec));},"actual independent recognition queue");
        const auto q=SourceRecognitionView::currentQueue(db,pid);
        require(q.job.value("id")==rec&&q.job.value("status")=="completed"&&seen.size()==2&&ep.models.size()==2&&db.get("documents",pid)==doc,"actual durable recognition without edit");
        resolution["recognition"]=QJsonObject{{"queue",q.key},{"owner",q.owner.value("id")},{"job",rec},{"consentHash",Cat::hash(q.manifest.value("consent").toObject())},{"generation",q.state.value("generation")}};
        db.transaction([&]{db.put("chat/"+pid,mid,owner);db.put("jobs",jid,job);});
        const auto admittedBasis=basis,admittedResolution=resolution,admittedOwner=owner,admittedJob=job;
        const auto readyLease=[&,admittedBasis,admittedResolution,admittedOwner,admittedJob]
            (const QJsonObject&b,const QJsonObject&r,const QJsonObject&o,const QJsonObject&j){
                return current()&&b==admittedBasis&&r==admittedResolution&&o==admittedOwner&&j==admittedJob;};
        const auto deniedIntact=[&]{
            require(db.get("documents",pid)==doc&&!db.hasRoundEdits(pid,jid)&&!db.applied(V2C::appliedKey(jid))&&
                db.get(V2C::receiptSpace,jid).isEmpty()&&ep.models.size()==2&&studio.exportTasks().isEmpty(),"denied exact round/receipt/apply/no export/no further POST");
            const auto stableQueue=SourceRecognitionView::currentQueue(db,pid);
            require(stableQueue.key==q.key&&stableQueue.manifest==q.manifest&&stableQueue.owner==q.owner&&stableQueue.job==q.job&&
                stableQueue.state==q.state&&!stableQueue.active,"denied recognition graph intact");
            for(auto p:files)require(sha(p)==digests.value(p),"denied original source bytes intact");
            NativeAcceptanceCapture::json(cap,"denied-native.json",{{"before",doc},{"after",db.get("documents",pid)},
                {"recognition",q.job},{"actualPosts",ep.models.size()},{"receipt",db.get(V2C::receiptSpace,jid)},
                {"applied",db.applied(V2C::appliedKey(jid))}});
        };
        if(wrongScope){auto broken=basis;broken["scopePolicy"]="selected";
            auto o=owner,j=job;o[A::marker]=broken;j[A::marker]=broken;
            db.transaction([&]{db.put("chat/"+pid,mid,o);db.put("jobs",jid,j);});
            require(N::compile(db,broken,resolution,cfg,0,[&](const auto&,const auto&,const auto&,const auto&){return true;}).isEmpty(),"selected cannot expand existing all-import recognizer");
            deniedIntact();return 0;}
        if(badClock){resolution["total"]=QJsonObject{{"mode","fixed"},{"ms",4900}};
            require(N::compile(db,basis,resolution,cfg,0,[&](const auto&,const auto&,const auto&,const auto&){return true;}).isEmpty(),"changed owner-confirmed fixed clock denied");
            deniedIntact();return 0;}
        if(wrongRole){
            auto broken=basis;auto c=broken.value("candidate").toObject(),music=c.value("music").toObject();
            music["source"]=c.value("voice").toObject().value("source");c["music"]=music;
            broken["candidate"]=c;broken["candidateHash"]=ScopeEvidence::snapshotHash(c);
            resolution["candidateHash"]=broken.value("candidateHash");
            auto o=owner,j=job;o[A::marker]=broken;j[A::marker]=broken;
            db.transaction([&]{db.put("chat/"+pid,mid,o);db.put("jobs",jid,j);});
            require(N::compile(db,broken,resolution,cfg,0,[&](const auto&,const auto&,const auto&,const auto&){return true;}).isEmpty(),"duplicate wrong audio role even with rebuilt local hashes");
            deniedIntact();return 0;
        }
        if(revoked){active=false;require(N::compile(db,basis,resolution,cfg,0,readyLease).isEmpty(),"owner irrevocably revoked");
            deniedIntact();return 0;}
        if(QStringList{"wrong_epoch","wrong_generation","wrong_child","wrong_route"}.contains(mode)){
            // Establish the exact same before-state positive source
            // qualification first. Then change only the selected binding,
            // deliberately allow callback to isolate native contract denial.
            require(!N::compile(db,basis,resolution,cfg,0,readyLease).isEmpty(),"independent unchanged ready baseline");
            quint64 suppliedEpoch=0;
            if(mode=="wrong_epoch")suppliedEpoch=1;
            if(mode=="wrong_generation"){
                auto r=resolution.value("recognition").toObject();r["generation"]=r.value("generation").toInteger()+1;resolution["recognition"]=r;
            }
            if(mode=="wrong_child"){
                auto r=resolution.value("recognition").toObject();r["owner"]=newId();r["job"]=newId();resolution["recognition"]=r;
            }
            if(mode=="wrong_route"){
                auto o=owner,j=job;
                // Legacy active fallback may accept a missing certificate;
                // this exact ordinary bridge independently refuses it.
                o.remove("ownerProjectRoute");j.remove("ownerProjectRoute");
                db.transaction([&]{db.put("chat/"+pid,mid,o);db.put("jobs",jid,j);});
                require(ProjectRoute::jobValid(db,j),"old active fallback independent control");
            }
            require(N::compile(db,basis,resolution,cfg,suppliedEpoch,[&](const auto&,const auto&,const auto&,const auto&){return true;}).isEmpty(),
                "changed exact epoch/child/generation/route denied despite permissive callback");
            deniedIntact();return 0;
        }
        const auto authority=N::compile(db,basis,resolution,cfg,0,readyLease);
        require(!authority.isEmpty()&&U::inspect(authority,doc).valid(),"native confirmed private authority plus actual queue");
        // Independent test-only promotion. In production the actual host must
        // CAS the original live owner and immutable resolution, not replay.
        owner["status"]="running";job["status"]="running";job["stage"]=U::stage;
        owner[U::authorityKey]=authority;job[U::authorityKey]=authority;owner[U::routeKey]=destination;job[U::routeKey]=destination;
        db.transaction([&]{db.put("chat/"+pid,mid,owner);db.put("jobs",jid,job);});
        auto monitor=std::make_shared<ProposalSourceProof::Monitor>();
        auto universeLease=[&](const auto&a,const auto&d,const auto&o,const auto&j){return current()&&a==authority&&d==doc&&o==owner&&j==job;};
        const auto universe=U::freeze(db,authority,universeLease,monitor);require(bool(universe),"native source receipts freeze");
        auto vf=U::verifyAsync(universe);wait([&]{return vf.isFinished();},"actual held source bytes");const auto verified=vf.result();
        const auto qualified=U::qualified(db,universe,verified);require(!qualified.isEmpty()&&qualified.value("sources").toObject().size()==files.size(),"actual local and visual receipts");
        auto f=S::Frozen::freeze(authority,qualified,doc,S::freshNonce(),true);const auto projection=f.providerProjection();require(f.frozen(),"actual private role qualification");
        const auto wire2=S::wire(projection);for(auto p:files)require(!wire2.contains(p.toUtf8())&&!wire2.contains(ids.value(p).toUtf8())&&!wire2.contains(digests.value(p).toUtf8()),"no private role identity in picture projection");
        require(!wire2.contains("RIVER LIGHT")&&!projection.contains("audio")&&!projection.contains("captions"),"no caption text/audio role projection");
        QJsonArray segments;for(auto scene:QStringList{"scarlet view","cobalt view"}){
            bool found=false;for(auto v:projection.value("videos").toArray()){
                auto row=v.toObject();for(auto sv:row.value("observations").toArray()){
                    auto obs=sv.toObject();if(obs.value("semantic").toObject().value("scene")!=scene)continue;
                    auto at=obs.value("sampleMs").toInteger(-1);const auto in=qBound(qint64(0),at,qint64(3500));
                    auto slot=projection.value("slots").toArray().at(segments.size()).toObject();
                    segments.append(QJsonObject{{"slot",slot.value("slot")},{"source",row.value("source")},{"observation",obs.value("observation")},
                        {"sourceInMs",in},{"durationMs",2500},{"timelineStartMs",segments.isEmpty()?0:2500}});found=true;break;}
                if(found)break;}require(found,"actual visual-domain choice");}
        const QJsonObject visualCandidate{{"version",S::version},{"dispatch",projection.value("dispatch")},{"segments",segments}};
        const auto selection=f.consume(S::wire(visualCandidate),authority,qualified,doc);
        require(bool(selection)&&selection.draft.value("audio").toArray().size()==(musicOnly?1:2)&&selection.draft.value("captions").toArray().size()==(musicOnly?0:1),"fixed native roles unchanged by candidate");
        const auto grant=V2D::qualify(db,selection.draft);require(!grant.isEmpty(),"real independent native schedule receipts");
        // Same RoleCompositionCommit implementation as production.
        owner[V2C::grantKey]=grant;job[V2C::grantKey]=grant;job["stage"]="role_composition_prepare";
        db.transaction([&]{db.put("chat/"+pid,mid,owner);db.put("jobs",jid,job);});
        auto commitMonitor=std::make_shared<ProposalSourceProof::Monitor>();
        const auto run=V2D::freeze(db,grant,[&]{return active&&studio.projectId()==pid&&U::acceptedCurrent(db,universe,verified,db.get("documents",pid));},commitMonitor);
        require(bool(run),"native unchanged selection held proof");
        auto cf=V2D::verifyAsync(run);wait([&]{return cf.isFinished();},"actual independent native held proof");const auto cv=cf.result();
        require(bool(cv),"actual verified native proof");
        auto hooks=V2D::bind(db,run,cv);
        // The exact host retains universe proof both before and after CAS.
        const auto selectedHeld=hooks.heldCurrent;
        hooks.heldCurrent=[&](const QJsonObject&d){return selectedHeld&&selectedHeld(d)&&U::acceptedCurrent(db,universe,verified,d);};
        hooks.heldProofHash=SourceUnderstanding::hash({{"selected",hooks.heldProofHash},{"universe",qualified.value("seal")},{"accepted",selection.binding}});
        const auto result=V2C::commit(db,grant,hooks);
        require(result.status==V2C::Status::Committed&&result.document.value("revision").toInteger()==doc.value("revision").toInteger()+1&&
            result.document.value("assets")==doc.value("assets")&&Edit::filmEnd(result.document)==5000&&
            db.get(V2C::receiptSpace,jid)==result.receipt&&db.hasSingleActiveAIRoundEdit(pid,jid)&&db.applied(V2C::appliedKey(jid)),"real native commit/receipt");
        require(V2C::commit(db,grant,hooks).status==V2C::Status::Rejected,"duplicate native commit rejected");
        const auto clips=result.document.value("clips").toArray(),selectedPictures=selection.draft.value("pictures").toArray();
        require(selectedPictures.size()==2&&selectedPictures.at(0).toObject().value("assetId")==ids.value(red)&&
            selectedPictures.at(1).toObject().value("assetId")==ids.value(blue),"independent controlled visual order");
        int voiceRows=0,musicRows=0,captionRows=0,videoRows=0,firstCue=0,secondCue=0;
        for(auto v:clips){const auto r=v.toObject();const auto track=r.value("track").toString();
            if(track=="video"){
                require(videoRows<2,"bounded two video rows");const auto expected=selectedPictures.at(videoRows).toObject();
                require(r.value("assetId")==expected.value("assetId")&&r.value("inMs")==expected.value("sourceInMs")&&
                    r.value("startMs")==videoRows*2500&&r.value("durationMs")==2500,"exact picture order and source clock");++videoRows;
            }else if(track=="voice"){++voiceRows;require(r.value("assetId")==ids.value(voice)&&r.value("startMs")==0&&r.value("inMs")==0&&
                r.value("durationMs")==4000&&r.value("volume")==.75,"exact full owner voice");}
            else if(track=="audio"){++musicRows;require(r.value("assetId")==ids.value(music)&&r.value("startMs")==0&&r.value("inMs")==0&&
                r.value("durationMs")==5000&&r.value("volume")==.25,"exact full owner music");}
            else if(track=="subtitle"){++captionRows;
                if(r.value("text")=="RIVER LIGHT"){++firstCue;require(r.value("startMs")==500&&r.value("durationMs")==900,"exact first authored cue");}
                else if(r.value("text")=="SKY VIEW"){++secondCue;require(r.value("startMs")==3000&&r.value("durationMs")==1000,"exact second authored cue");}
                else require(false,"unexpected subtitle literal");}
            else require(false,"unexpected native track");}
        require(videoRows==2&&musicRows==1&&voiceRows==(musicOnly?0:1)&&captionRows==(musicOnly?0:2)&&
            firstCue==(musicOnly?0:1)&&secondCue==(musicOnly?0:1),"authorized role absence and exactly distinct cues");
        require(ep.models.size()==2&&studio.exportTasks().isEmpty(),"no planner network or unsolicited export");
        for(auto p:files)require(sha(p)==digests.value(p),"real source bytes intact");
        NativeAcceptanceCapture::json(cap,"actual-role-native.json",{{"before",doc},{"after",result.document},{"receipt",result.receipt},
            {"recognition",q.job},{"authority",authority},{"qualified",qualified},{"projection",projection},{"grant",grant}});
        QList<QPair<QString,QString>> captured{{red,"red.mp4"},{blue,"blue.mp4"},{music,"music.wav"}};
        if(!musicOnly)captured.append({voice,"voice.wav"}),captured.append({srt,"authored.srt"});NativeAcceptanceCapture::files(cap,captured);
        std::cerr<<"NORMAL_ROLE_AUTHORITY_ACTUAL_TEST_SEAM realRecognition=1 realStoreRound=1 noInterpreterPlannerNetwork=1 normalSendExportColdNotQualified=1\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<"NORMAL_ROLE_AUTHORITY_ACTUAL fail: "<<e.what()<<"\n";return 1;}
}
