// Predeclared qualification, NOT a passed test. Calls the actual Studio::send,
// two different native approval surfaces and actual native recognition. No
// Store fabrication, no helper override, no public-QML acceptance claim.
// A controlled loopback proposal/recognizer/planner does not rate creativity.
#define main existing_source_recognition_fixture_main
#include "source_understanding_host_actual.cpp"
#undef main
#include "rolecompositionsemanticowner.h"
#include "normaldraftintentwire.h"
#include "selectionintentproposal.h"
#include "rolecompositioncommit.h"
#include "native_acceptance_capture.h"
#include "sourceunderstandingrecognitionview.h"
#include <QtEndian>
#include <cmath>
#include <cstdlib>
#include <QTimer>
#include <QDateTime>
namespace R=RoleCompositionCommit;
namespace {
void write(const QString&p,const QByteArray&b){QFile f(p);require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(b)==b.size()&&f.flush(),"fixture media");}
QByteArray wav(int ms,int hz,int rate,int amp){
    const int n=ms*(rate/1000);QByteArray b;auto u32=[&](quint32 x){char v[4];qToLittleEndian(x,v);b.append(v,4);};
    auto u16=[&](quint16 x){char v[2];qToLittleEndian(x,v);b.append(v,2);};
    b.append("RIFF");u32(36+n*2);b.append("WAVEfmt ");u32(16);u16(1);u16(1);u32(rate);u32(rate*2);u16(2);u16(16);
    b.append("data");u32(n*2);const double pi=3.141592653589793;
    for(int i=0;i<n;i++)u16(quint16(qint16(amp*std::sin(2*pi*hz*i/rate))));
    return b;
}
QByteArray decode(const QString&p,const QStringList&args){
    QProcess q;q.start(AudioTiming::executable("ffmpeg"),QStringList{"-nostdin","-v","error","-i",p}+args);
    require(q.waitForFinished(45000)&&q.exitCode()==0,"actual independent decode");return q.readAllStandardOutput();
}
double frequency(const QByteArray&pcm,int hz,int a,int b){
    double x=0,y=0;for(int i=a*16;i<b*16;++i){
        require(i*2+2<=pcm.size(),"decoded PCM window");
        const auto v=qFromLittleEndian<qint16>(reinterpret_cast<const uchar*>(pcm.constData()+2*i));
        x+=v*std::cos(2*3.141592653589793*hz*i/16000);y+=v*std::sin(2*3.141592653589793*hz*i/16000);
    }return std::sqrt(2*(x*x+y*y))/((b-a)*16);
}
QString newJob(Store&db,const QString&pid,const QSet<QString>&prior){
    QString id;wait([&]{for(auto v:db.list("jobs")){auto j=v.toObject();const auto x=j.value("id").toString();
        if(j.value("projectId")==pid&&!prior.contains(x)){require(id.isEmpty()||id==x,"one actual owner job");id=x;}}
        return !id.isEmpty();},"native owner job");return id;
}
QJsonObject wire(Endpoint&ep){
    const auto root=QJsonDocument::fromJson(ep.lastRaw).object();
    const auto m=root.value("messages").toArray();
    require(m.size()==2&&m.last().toObject().value("content").isString()&&ep.imageCount==0,"candidate-only dispatch");
    return QJsonDocument::fromJson(m.last().toObject().value("content").toString().toUtf8()).object();
}
QJsonObject candidate(const QJsonObject&p){
    QJsonArray rows;const QStringList choices{"azure backdrop","crimson backdrop"};
    for(const auto&c:choices){
        bool found=false;
        for(auto v:p.value("videos").toArray()){
            auto vid=v.toObject();for(auto o:vid.value("observations").toArray()){
                auto obs=o.toObject();if(obs.value("semantic").toObject().value("scene")!=c)continue;
                const auto at=obs.value("sampleMs").toInteger(-1),start=qBound<qint64>(qint64(0),at-100,qint64(3500));
                rows.append(QJsonObject{{"slot",p.value("slots").toArray().at(rows.size()).toObject().value("slot")},
                    {"source",vid.value("source")},{"sourceInMs",start},{"durationMs",2500},{"timelineStartMs",rows.isEmpty()?0:2500},
                    {"observation",obs.value("observation")}});found=true;break;
            }if(found)break;
        }require(found,"actual observed choice");
    }
    return {{"version",1},{"dispatch",p.value("dispatch")},{"segments",rows}};
}
}
namespace {
QJsonObject propose(const QJsonObject&p){
    QJsonArray pictures;QString voice,music,srt;
    for(auto v:p.value("sources").toArray()){
        const auto row=v.toObject();const auto alias=row.value("source").toString();
        if(row.value("kind")=="video")pictures.append(alias);
        else if(row.value("kind")=="subtitle")srt=alias;
        else if(row.value("durationMs")==5000)voice=alias;
        else if(row.value("durationMs")==3000)music=alias;
    }
    require(pictures.size()==2&&!voice.isEmpty()&&!music.isEmpty()&&!srt.isEmpty(),"distinct approved native fixture roles");
    return {{"version",2},{"turn",p.value("turn")},{"kind","draft"},
        {"goal",QJsonObject{{"purpose","coherent_sequence"},{"pace","delegated"},{"visualPriority","coherence"}}},
        {"picture",QJsonObject{{"policy","delegate_bounded"},{"sources",pictures}}},
        {"duration",QJsonObject{{"mode","fixed"},{"minMs",5000},{"maxMs",5000}}},
        {"voice",QJsonObject{{"state","use"},{"source",voice},{"placement","whole_at_zero"},{"gainBp",10000}}},
        {"music",QJsonObject{{"state","use"},{"source",music},{"placement","whole_at_zero"},{"gainBp",2500}}},
        {"captions",QJsonObject{{"state","use"},{"source",srt},{"placement","authored_clock_at_zero"}}},
        {"protections",QJsonObject{{"preserveVideoAudio",true},{"currentCanvas",true},{"noGenerated",true},{"noExport",true}}},
        {"unknowns",QJsonArray{}}};
}
void answer(Endpoint&e,const QJsonObject&v){e.answer(1,0,QString::fromUtf8(QJsonDocument(v).toJson(QJsonDocument::Compact)));}
struct OpenCheckpoint {QJsonObject doc,head;};
OpenCheckpoint openCheckpoint(Store&db,const QString&pid){
    const OpenCheckpoint p{db.get("documents",pid),db.get("projects",pid)};
    require(p.doc.value("id")==pid&&p.head.value("id")==pid&&!p.doc.isEmpty()&&!p.head.isEmpty(),"exact fixture document and project head");
    return p;
}
bool sameOpenCheckpoint(const OpenCheckpoint&a,const OpenCheckpoint&b){return a.doc==b.doc&&a.head==b.head;}
QJsonObject openCheckpointHashes(const OpenCheckpoint&c){
    // ScopeEvidence::snapshotHash deliberately drops openedAt. For this
    // actual lifecycle oracle hash the COMPLETE stored objects instead.
    return {{"documentHash",SourceUnderstanding::hash(c.doc)},{"projectHeadHash",SourceUnderstanding::hash(c.head)},
        {"openedAt",c.doc.value("openedAt")}};
}
OpenCheckpoint explicitOpen(Studio&s,Store&db,const QString&pid,const OpenCheckpoint&prior){
    require(sameOpenCheckpoint(openCheckpoint(db,pid),prior),"exact before explicit open, including prior openedAt");
    const auto priorText=prior.doc.value("openedAt").toString();
    const auto old=QDateTime::fromString(priorText,Qt::ISODateWithMs);
    require(old.isValid()&&prior.head.value("openedAt")==prior.doc.value("openedAt"),"actual prior document/head open clock");
    QElapsedTimer clock;clock.start();
    // Only the test waits for a distinct actual timestamp; no event pumping
    // and no handmade timestamp or mutation of the production Store.
    while(QDateTime::currentDateTimeUtc()<=old&&clock.elapsed()<1000)QThread::msleep(1);
    require(QDateTime::currentDateTimeUtc()>old,"fixture wall clock advances monotonically");
    s.openProject(pid);
    const auto opened=openCheckpoint(db,pid);
    const auto actual=opened.doc.value("openedAt");
    const auto now=QDateTime::fromString(actual.toString(),Qt::ISODateWithMs);
    auto expected=prior;expected.doc["openedAt"]=actual;expected.head["openedAt"]=actual;
    require(s.projectId()==pid&&actual.isString()&&now.isValid()&&now>old&&now<=QDateTime::currentDateTimeUtc()&&
        sameOpenCheckpoint(opened,expected),"explicit native open changes only valid monotonic openedAt on document and head");
    return opened;
}
}
int main(int argc,char**argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    const QString mode=argc>=2?QString::fromUtf8(argv[1]):QString{};
    // Explicit harness-owned captures only, never inherit a generic raw dump target.
    qunsetenv("ANTCUT_SOURCE_UNDERSTANDING_CAPTURE");
    try{
        const bool crashProducer=mode=="crash-pending-child-producer";
        const bool explicitSavedStop=mode=="stop-after-native-save";
        const bool savedMode=mode=="decoded-saved"||explicitSavedStop;
        const bool held=mode=="stop-recognition"||mode=="route-aba-vision"||mode=="endpoint-aba-vision";
        const bool plannerABA=mode=="model-aba-planner"||mode=="credential-aba-planner";
        require((argc==2&&(held||plannerABA||explicitSavedStop||QStringList{"decoded-saved","reject-create","reject-recognition","cold-pair","bad-planner","stop-planner","cold-pending-child"}.contains(mode)))||
            (argc==4&&crashProducer),"known native test");
        for(auto f:{"ANTCUT_NORMAL_DRAFT_INTENT_V2_ENABLE","ANTCUT_NORMAL_DRAFT_ROLE_HANDOFF_ENABLE",
            "ANTCUT_SOURCE_UNDERSTANDING_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_LOCAL_KINDS_ENABLE","ANTCUT_SOURCE_AUDIO_CACHE_ENABLE",
            "ANTCUT_SOURCE_UNDERSTANDING_RECOGNIZE_COMPOSE_ENABLE","ANTCUT_ROLE_COMPOSITION_V2_ENABLE",
            "ANTCUT_ROLE_COMPOSITION_UNIVERSE_ENABLE","ANTCUT_ROLE_COMPOSITION_OPTIONAL_ROLES_ENABLE","ANTCUT_ROLE_COMPOSITION_SEMANTIC_ENABLE"})qputenv(f,"1");
        QString crashBase;
        if(crashProducer){
            const auto nonce=QString::fromUtf8(argv[3]);crashBase=QFileInfo(QString::fromUtf8(argv[2])).canonicalFilePath();
            const auto tempRoot=QFileInfo(QDir::tempPath()).canonicalFilePath();
            require(!crashBase.isEmpty()&&crashBase==tempRoot&&SourceUnderstandingCatalog::id(nonce)&&!nonce.contains('/')&&!nonce.contains('\\')&&
                !QFileInfo::exists(crashBase+"/library"),"owned synthetic crash directory");QFile guard(crashBase+"/owner-"+nonce);
            require(guard.open(QIODevice::ReadOnly)&&guard.readAll()==nonce.toUtf8(),"owned synthetic subprocess");
        }
        // Abrupt child exit skips destructors. Its files MUST live under the
        // parent fixture directory, whose own destruction removes them all.
        QTemporaryDir tmp((crashProducer?crashBase:QDir::tempPath())+"/w62-normal-role-XXXXXX");
        require(tmp.isValid(),"isolated fixture");
        const auto capture=crashProducer?QString{}:NativeAcceptanceCapture::folder("w62-normal-role-"+mode);
        if(mode=="cold-pending-child"){
            const auto base=QFileInfo(tmp.path()).canonicalFilePath(),nonce=newId();
            write(base+"/owner-"+nonce,nonce.toUtf8());QProcess producer;
            auto e=QProcessEnvironment::systemEnvironment();e.remove("ANTCUT_NATIVE_ACCEPTANCE_CAPTURE");for(auto k:{"TMPDIR","TMP","TEMP"})e.insert(k,base);
            producer.setProcessEnvironment(e);
            producer.start(QCoreApplication::applicationFilePath(),{"crash-pending-child-producer",base,nonce});
            require(producer.waitForFinished(180000)&&producer.exitStatus()==QProcess::NormalExit&&producer.exitCode()==73,"actual committed pending child, abrupt original process exit");
            QFile proof(base+"/cold-proof.json");require(proof.open(QIODevice::ReadOnly),"cold proof");
            const auto p=QJsonDocument::fromJson(proof.readAll()).object();const auto pid=p.value("project").toString(),id=p.value("parent").toString(),mid=p.value("child").toString();
            QTcpServer sink;int attempts=0;require(sink.listen(QHostAddress::LocalHost,quint16(p.value("port").toInt())),"cold original endpoint rebound");
            QObject::connect(&sink,&QTcpServer::newConnection,&sink,[&]{++attempts;auto socket=sink.nextPendingConnection();socket->abort();});
            Store db(base+"/library");const auto prior=openCheckpoint(db,pid);
            const auto before=prior.doc,origin=db.get("normalDraftRoleHandoff/v1/childOrigin",mid);
            const auto peerId=p.value("peer").toString();require(!peerId.isEmpty()&&peerId!=pid,"independent synthetic peer");
            const auto peerPrior=openCheckpoint(db,peerId);const auto sourceHashes=p.value("sources").toObject();
            require(ScopeEvidence::snapshotHash(before)==p.value("before")&&p.value("exactBefore")==openCheckpointHashes(prior)&&
                p.value("exactPeer")==openCheckpointHashes(peerPrior)&&sourceHashes.size()==5&&p.value("postsBeforeCrash")==1&&
                db.get(R::receiptSpace,id).isEmpty()&&!db.hasRoundEdits(pid,id)&&db.jobsForMessages({mid}).isEmpty()&&db.get("chat/"+pid,mid).value("status")=="pending"&&
                origin.value("parent")==id&&origin.value("child")==mid&&origin.value("project")==pid,"genuine pending child owner, no child job yet");
            const auto sourcesUnchanged=[&]{
                QSet<QString> unique;for(auto i=sourceHashes.constBegin();i!=sourceHashes.constEnd();++i){
                    const auto path=QDir(base).filePath(i.key()),canonical=QFileInfo(path).canonicalFilePath();
                    require(!canonical.isEmpty()&&includesPath(base,canonical)&&!unique.contains(canonical)&&i.value().isString()&&
                        SourceUnderstanding::fingerprint(i.value().toString())&&sha(canonical)==i.value(),"five original synthetic source bytes unchanged");
                    unique.insert(canonical);
                }
            };
            sourcesUnchanged();
            QList<QPair<QString,QString>> coldSourceCopies;
            for(auto i=sourceHashes.constBegin();i!=sourceHashes.constEnd();++i)
                coldSourceCopies.append({QFileInfo(QDir(base).filePath(i.key())).canonicalFilePath(),QFileInfo(i.key()).fileName()});
            NativeAcceptanceCapture::files(capture,coldSourceCopies);
            MediaEngine media;Studio cold(base+"/library",&media);
            const auto opened=explicitOpen(cold,db,pid,prior);
            require(sameOpenCheckpoint(openCheckpoint(db,peerId),peerPrior),"no peer changes on explicit open");
            cold.resumeAfterOpen();QElapsedTimer t;t.start();
            wait([&]{return t.elapsed()>=2300;},"actual cold no owner replay",6000);
            require(!attempts&&sameOpenCheckpoint(openCheckpoint(db,pid),opened)&&sameOpenCheckpoint(openCheckpoint(db,peerId),peerPrior)&&
                db.get(R::receiptSpace,id).isEmpty()&&!db.hasRoundEdits(pid,id)&&
                db.jobsForMessages({mid}).isEmpty()&&db.get("chat/"+pid,mid).value("status")=="stopped"&&
                db.get("jobs",id).value("status")=="cancelled"&&!cold.openNormalRoleRecognitionAfterClose(id)&&cold.exportTasks().isEmpty(),"pending cold orphan never mints or reaches egress");
            NativeAcceptanceCapture::files(capture,{{base+"/initial-post.json","post-1.json"}});
            sourcesUnchanged();
            NativeAcceptanceCapture::json(capture,"cold-result.json",{{"original",p},{"beforeExplicitOpen",openCheckpointHashes(prior)},
                {"afterExplicitOpen",openCheckpointHashes(opened)},{"afterCold",openCheckpointHashes(openCheckpoint(db,pid))},
                {"peerAfterCold",openCheckpointHashes(openCheckpoint(db,peerId))},{"coldConnections",attempts},{"childJobCount",0},
                {"onlyOpenedAtChangedOnExplicitOpen",true},{"exactPostOpenColdUnchanged",true},{"originalSourceBytesUnchanged",true}});
            return 0;
        }
        const auto base=crashProducer?crashBase:QFileInfo(tmp.path()).canonicalFilePath();
        const auto root=base+"/library",voice=base+"/voice.wav",music=base+"/music.wav",
            srt=base+"/authored.srt",native=base+"/original-sound.wav";
        write(voice,wav(5000,1000,16000,7000));write(music,wav(3000,370,16000,8000));write(native,wav(6000,640,16000,7000));
        write(srt,"1\n00:00:00,400 --> 00:00:01,100\nPRIVATE-CAPTION-FIRST\n\n2\n00:00:03,000 --> 00:00:04,500\nPRIVATE-CAPTION-SECOND\n");
        const auto red=makeVideo(tmp,"red-original","red"),blue=makeVideo(tmp,"blue-original","blue",native);
        const QStringList files{red,blue,voice,music,srt};QHash<QString,QString> digests;
        QList<QPair<QString,QString>> sourceCopies;
        for(auto p:files){digests[p]=sha(p);require(includesPath(base,p)&&SourceUnderstanding::fingerprint(digests.value(p)),"owned original fixture identity");
            sourceCopies.append({p,QFileInfo(p).fileName()});}
        NativeAcceptanceCapture::files(capture,sourceCopies);
        Endpoint ep;ep.captureImages=true;QString pid,jid,peer;QJsonObject before,after,peerBefore,receipt;
        OpenCheckpoint initialOpen,initialPeer,afterCloseReady;QVariantList explicitExports;
        int posts=0,wireCount=0,explicitSavedStops=0;Endpoint trap;
        ep.privateBodyCheck=[&](const QByteArray&bytes){++wireCount;
            if(bytes.contains("W62-test-credential"))return false;
            if(crashProducer&&wireCount==1)write(base+"/initial-post.json",bytes);
            if(!capture.isEmpty())write(capture+QString("/post-%1.json").arg(wireCount),bytes);
            return true;};
        {
            MediaEngine media;Studio s(root,&media);Store db(root);
            require(s.saveConnection({{"id","normal-role-fixture"},{"name","normal-role-fixture"},{"kind","api"},{"model","text-plan"},
                {"vision",true},{"visionModel","image-model"},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),s.error());
            if(mode=="route-aba-vision")require(s.saveConnection({{"id","alternative-fixture"},{"kind","api"},{"model","text-plan"},
                {"visionAuto",false},{"endpoint",trap.url().section('?',0,0)}}),s.error());
            s.newProject("Unrelated private fixture");peer=s.projectId();s.newProject("Approved current project");pid=s.projectId();s.setActiveConnectionId("normal-role-fixture");
            QVariantList urls;for(auto p:files)urls.append(QUrl::fromLocalFile(p));s.importBinUrls(urls);
            wait([&]{return db.get("documents",pid).value("assets").toArray().size()==5&&!s.busy();},"five real source imports");
            initialOpen=openCheckpoint(db,pid);initialPeer=openCheckpoint(db,peer);
            before=initialOpen.doc;peerBefore=initialPeer.doc;
            const QString text="帮我剪一个自然的小片";
            require(RoleCompositionSemanticOwner::compile(text,before).isEmpty(),"normal speech not old role grammar");
            const auto prior=jobIds(db);require(s.send(text),s.error());const auto preview=s.takeNormalDraftIntentScopePrompt();
            require(preview.value("normal").toBool()&&preview.value("projectedText").toString()==text&&preview.value("rows").toList().size()==5&&ep.models.isEmpty(),"normal Send requests exact whole scope before dispatch");
            QVariantList tokens;for(auto r:preview.value("rows").toList())tokens.append(r.toMap().value("token"));
            require(s.confirmReadOnlyIntentProposalUi(text,preview.value("generation").toLongLong(),tokens).value("state").toString()=="submitted","actual text-only consent");
            jid=newJob(db,pid,prior);wait([&]{return ep.pending!=nullptr;},"actual interpreter request");
            const auto textWire=wire(ep);
            require(bool(NormalDraftIntentWire::inspect(textWire))&&textWire.value("intentText")==text&&ep.models.size()==1,"one literal scoped text-only request");
            answer(ep,propose(textWire));wait([&]{return db.get("jobs",jid).value("stage")=="readonly_intent_review";},"native original read-only review");
            const auto review=s.normalDraftIntentReview(jid),create=s.prepareNormalRoleCreate(jid);
            const auto approval=create.value("createToken").toString();
            require(!approval.isEmpty()&&approval!=review.value("confirmation").toString()&&create.value("sourceLabels").toMap().size()==5&&
                create.value("policy").toMap().value("maxSlots").toInt()==2,"separate concrete Create approval, exact role scope");
            if(mode=="reject-create"){
                require(!s.approveNormalRoleCreate(jid,review.value("confirmation").toString())&&!s.approveNormalRoleCreate(jid,approval),"old read-only token cannot edit or retry");
            }else{
                require(s.approveNormalRoleCreate(jid,approval)&&!s.approveNormalRoleCreate(jid,approval),"one-shot distinct edit intent");
                require(db.get("jobs",jid).value("stage")=="await_recognition"&&ep.models.size()==1&&db.get("documents",pid)==before,"no implicit recognition or native edit");
                if(mode!="cold-pair"){
                    require(s.openNormalRoleRecognitionAfterClose(jid),"open separate native recognition consent");
                    wait([&]{return s.sourceRecognitionConsent().value("state").toString()=="ready";},"exact native source consent");
                    const auto c=s.sourceRecognitionConsent();require(c.value("sourceCount").toInt()==5&&c.value("videoCount").toInt()==2,"all/only five actual sources");
                    if(mode=="reject-recognition")s.discardSourceRecognitionPreview();
                    else{
                        if(crashProducer){
                            // Fires after native consent+atomic gen0 bind and BEFORE dispatchNext/mint of any child job.
                            QObject::connect(&s,&Studio::sourceRecognitionChanged,&s,[&]{
                                const auto bind=db.get("normalDraftRoleHandoff/v1/child",jid);const auto mid=bind.value("owner").toString();
                                if(bind.isEmpty()||bind.contains("job")||mid.isEmpty())return;
                                require(db.jobsForMessages({mid}).isEmpty()&&db.get("chat/"+pid,mid).value("status")=="pending"&&ep.models.size()==1,"exact pre-dispatch crash boundary");
                                require(sameOpenCheckpoint(openCheckpoint(db,pid),initialOpen)&&sameOpenCheckpoint(openCheckpoint(db,peer),initialPeer)&&
                                    db.get(R::receiptSpace,jid).isEmpty()&&!db.hasRoundEdits(pid,jid)&&s.exportTasks().isEmpty(),"exact no-write original crash boundary");
                                QJsonObject sourceHashes;
                                for(const auto&source:files){
                                    require(includesPath(base,source)&&sha(source)==digests.value(source),"owned original fixture bytes at crash");
                                    sourceHashes[QDir(base).relativeFilePath(source)]=digests.value(source);
                                }
                                const QJsonObject proof{{"project",pid},{"parent",jid},{"child",mid},{"before",ScopeEvidence::snapshotHash(before)},
                                    {"exactBefore",openCheckpointHashes(initialOpen)},{"peer",peer},{"exactPeer",openCheckpointHashes(initialPeer)},
                                    {"sources",sourceHashes},{"port",int(ep.server.serverPort())},{"postsBeforeCrash",1}};
                                write(base+"/cold-proof.json",QJsonDocument(proof).toJson(QJsonDocument::Compact));
                                std::_Exit(73); // genuinely lose RAM; do not execute Studio's graceful destructor
                            },Qt::DirectConnection);
                        }
                        s.confirmSourceRecognition(c.value("token").toString());QSet<QString> scenes;
                        if(held){
                            wait([&]{return ep.pending&&ep.imageCount>0;},"actual held first visual JPEG request",120000);
                            const auto q=SourceRecognitionView::currentQueue(db,pid);require(q.active&&q.job.value("status")=="running"&&ep.models==QStringList{"text-plan","image-model"},"actual consented visual worker/model");
                            auto socket=ep.pending;
                            if(mode=="stop-recognition")s.stopSourceRecognition();
                            else if(mode=="route-aba-vision"){s.setActiveConnectionId("alternative-fixture");s.setActiveConnectionId("normal-role-fixture");}
                            else{
                                require(s.saveConnection({{"id","normal-role-fixture"},{"endpoint",trap.url().section('?',0,0)}}),s.error());
                                require(s.saveConnection({{"id","normal-role-fixture"},{"endpoint",ep.url().section('?',0,0)}}),s.error());
                            }
                            wait([&]{return socket->state()==QAbstractSocket::UnconnectedState;},"held recognition worker revoked");
                            QElapsedTimer t;t.start();wait([&]{return t.elapsed()>=800;},"no secondary request");
                            require(ep.models.size()==2&&trap.models.isEmpty()&&db.get("documents",pid)==before&&
                               db.get("jobs",jid).value("status")=="cancelled","no late visual or planner on stop/ABA");
                        }else{
                        wait([&]{
                            if(!ep.pending)return false;
                            if(!ep.imageCount)return true;
                            require(ep.imageCount==ep.lastImages.size()&&!ep.lastImages.isEmpty(),"actual sampled recognition frames");
                            const auto&image=ep.lastImages.first();const auto px=image.pixelColor(image.width()/2,image.height()/2);
                            const auto scene=px.blue()>px.red()+60?QStringLiteral("azure backdrop"):px.red()>px.blue()+60?QStringLiteral("crimson backdrop"):QString{};
                            require(!scene.isEmpty()&&!scenes.contains(scene),"two distinct actual native pictures");scenes.insert(scene);
                            QJsonArray frames;for(auto f:ep.lastPlan.value("frames").toArray())frames.append(QJsonObject{{"frameId",f.toObject().value("frameId")},{"scene",scene},{"events",QJsonArray{"stationary view"}},{"visibleText",QJsonArray{}}});
                            answer(ep,{{"frames",frames}});return false;
                        },"independent picture-only planner after actual recognition",120000);
                        require(scenes.size()==2&&ep.models==QStringList{"text-plan","image-model","image-model","text-plan"}&&db.get("documents",pid)==before,"two independent frames sources then one planner, no edit yet");
                        const auto q=SourceRecognitionView::currentQueue(db,pid);
                        require(!q.active&&q.job.value("status")=="completed"&&q.state.value("activeOwner")==q.owner.value("id")&&q.manifest.value("assets").toObject().size()==5,"real durable recognition");
                        for(auto v:before.value("assets").toArray()){
                            const auto row=v.toObject();for(auto key:{"id","name","path","contentId"}){const auto secret=row.value(key).toString();require(secret.isEmpty()||!ep.lastRaw.contains(secret.toUtf8()),"no raw source identity in edit planner");}
                        }
                        const auto projection=wire(ep);
                        require(!ep.lastRaw.contains("PRIVATE-CAPTION")&&!ep.lastRaw.contains(text.toUtf8())&&!projection.contains("audio")&&
                            !projection.contains("captions")&&projection.value("videos").toArray().size()==2,"bounded picture-only planner minimal egress");
                        auto plans=candidate(projection);
                        if(explicitSavedStop){
                            QObject::connect(&s,&Studio::assetCatalogChanged,&s,[&]{
                                const auto savedJob=db.get("jobs",jid),savedReceipt=db.get(R::receiptSpace,jid),savedDoc=db.get("documents",pid);
                                if(savedJob.value("stage")!="role_composition_native_committed"||
                                   savedJob.value("status")!="running"||savedReceipt.isEmpty())return;
                                require(explicitSavedStops==0&&savedJob.value("savedTimelineEdit")==true&&
                                    savedReceipt.value("afterHash")==ScopeEvidence::snapshotHash(savedDoc)&&
                                    savedReceipt.value("afterRevision")==savedDoc.value("revision")&&
                                    savedDoc.value("assets")==before.value("assets")&&db.hasSingleActiveAIRoundEdit(pid,jid),
                                    "explicit Stop observes the genuine committed own catalog event");
                                ++explicitSavedStops;
                                s.cancelJob(jid);
                            },Qt::DirectConnection);
                        }
                        if(mode=="stop-planner"||plannerABA){
                            auto socket=ep.pending;
                            if(mode=="stop-planner")s.cancelJob(jid);
                            else if(mode=="model-aba-planner"){require(s.chooseChatModel("normal-role-fixture","other-plan")&&s.chooseChatModel("normal-role-fixture","text-plan"),"actual model switch/restore");}
                            else{
                                // Only our isolated test library stores this synthetic key. Native delete/recreate restores original id, endpoint, no key.
                                require(s.saveConnection({{"id","normal-role-fixture"},{"apiKey","W62-test-credential"}}),s.error());
                                s.deleteConnection("normal-role-fixture");
                                require(s.saveConnection({{"id","normal-role-fixture"},{"kind","api"},{"name","normal-role-fixture"},{"model","text-plan"},
                                    {"visionModel","image-model"},{"vision",true},{"visionAuto",false},{"endpoint",ep.url().section('?',0,0)}}),s.error());
                                s.setActiveConnectionId("normal-role-fixture");
                            }
                            wait([&]{return socket->state()==QAbstractSocket::UnconnectedState;},"held actual edit planner closed");
                        }else{
                            if(mode=="bad-planner")plans["commands"]=QJsonArray{QJsonObject{{"type","export"}}};
                            answer(ep,plans);
                        }
                        wait([&]{const auto state=db.get("jobs",jid).value("status").toString();return state=="failed"||state=="cancelled"||state=="completed";},"native final adjudication",120000);
                        }
                    }
                }
            }
            const auto job=db.get("jobs",jid);after=db.get("documents",pid);receipt=db.get(R::receiptSpace,jid);
            require(s.exportTasks().isEmpty()&&db.get("documents",peer)==peerBefore,"no automatic export/peer edits");
            if(savedMode){
                require(job.value("savedTimelineEdit")==true&&job.value("wantsExport")==false&&
                    job.value("stage")=="role_composition_native_committed"&&receipt.value("version")==2&&
                    receipt.value("beforeRevision")==before.value("revision")&&receipt.value("afterRevision")==after.value("revision")&&
                    receipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after)&&
                    job.value("roleCompositionV2Receipt")==SourceUnderstanding::hash(receipt),"exact real saved receipt and state");
                if(explicitSavedStop)require(explicitSavedStops==1&&job.value("status")=="cancelled"&&
                    job.value("phase")=="草稿已保存，待核对","genuine user Stop wins after CAS");
                else require(explicitSavedStops==0&&job.value("status")=="failed"&&job.value("phase")=="部分已保存"&&
                    job.value("error")=="草稿已保存，画面与声音待核对。","natural honest saved partial terminal, never cancelled");
                require(job.value("outcomeNotVerified")==true&&job.value("outcomePartial")==true&&job.value("outcomeVerified")!=true&&
                    !receipt.isEmpty()&&db.hasSingleActiveAIRoundEdit(pid,jid)&&db.applied(R::appliedKey(jid))&&after.value("assets")==before.value("assets")&&
                    after.value("revision").toInteger()==before.value("revision").toInteger()+1,"one true saved draft; product AV monitor not qualified");
                if(!explicitSavedStop){
                const auto out=base+"/explicit-test-export.mp4";s.exportTo(QUrl::fromLocalFile(out));wait([&]{return QFileInfo(out).size()>0&&!media.exporting()&&
                    db.get("app","manualExport").isEmpty()&&s.exportTasks().size()==1&&s.exportTasks().first().toMap().value("status")=="completed";},"explicit native fixture export");
                const auto rgb=decode(out,{"-vf","fps=4,scale=160:90","-pix_fmt","rgb24","-f","rawvideo","-"});
                constexpr int frame=160*90*3;require(rgb.size()==20*frame,"actual five-second video clock");
                const auto color=[&](int n,int c){return int(quint8(rgb[n*frame+(20*160+80)*3+c]));};
                require(color(2,2)>color(2,0)+80&&color(15,0)>color(15,2)+80,"blue then red source pictures");
                const auto white=[&](int n){int c=0;for(int y=44;y<90;++y)for(int x=0;x<160;++x){int i=n*frame+(160*y+x)*3;
                    if(quint8(rgb[i])>175&&quint8(rgb[i+1])>175&&quint8(rgb[i+2])>175)++c;}return c;};
                require(white(3)>15&&white(6)<5&&white(15)>15&&white(19)<5,"two authored caption windows, visible gaps");
                NativeAcceptanceCapture::files(capture,{{out,"actual-export.mp4"}});
                const auto pcm=decode(out,{"-map","0:a:0","-ac","1","-ar","16000","-f","s16le","-"});
                require(pcm.size()>=4.9*32000&&pcm.size()<=5.15*32000&&frequency(pcm,640,500,1000)>950&&frequency(pcm,640,3500,4000)<400&&
                    frequency(pcm,1000,3500,4000)>1200&&frequency(pcm,370,500,1000)>400&&frequency(pcm,370,3500,4000)<250,
                    "real in-picture sound, independent voice, independent short music");
                s.undoRound();require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(before),"one undo");s.redo();
                require(ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after),"one redo");
                }
            }else require(after==before&&receipt.isEmpty()&&!db.hasRoundEdits(pid,jid),"denial no native edit");
            posts=ep.models.size();require(trap.models.isEmpty()&&posts==(held?2:(savedMode||mode=="bad-planner"||mode=="stop-planner"||plannerABA)?4:1),"no implicit request or retry");
            afterCloseReady=openCheckpoint(db,pid);explicitExports=s.exportTasks();
            require(sameOpenCheckpoint(openCheckpoint(db,peer),initialPeer),"exact peer document and project head after active workflow");
            if(!savedMode)require(sameOpenCheckpoint(afterCloseReady,initialOpen)&&explicitExports.isEmpty(),"exact original snapshot on denial");
            if(explicitSavedStop)require(explicitExports.isEmpty(),"no export on explicit saved Stop");
            NativeAcceptanceCapture::json(capture,"native-round.json",{{"mode",mode},{"parent",jid},{"jobStatus",job.value("status")},{"outcomePartial",job.value("outcomePartial")},
                {"beforeHash",ScopeEvidence::snapshotHash(before)},{"afterHash",ScopeEvidence::snapshotHash(after)},{"actualReceipt",receipt},{"rounds",db.history(pid,4,false)},
                {"actualPostModels",QJsonArray::fromStringList(ep.models)},{"trapPosts",trap.models.size()},{"automaticExports",0},
                {"explicitSavedStops",explicitSavedStops},{"terminalPhase",job.value("phase")},{"terminalError",savedMode?job.value("error"):QJsonValue{}},
                {"outcomeNotVerified",job.value("outcomeNotVerified")},{"outcomeVerified",job.value("outcomeVerified")}});
        }
        {
            Store db(root);require(sameOpenCheckpoint(openCheckpoint(db,pid),afterCloseReady)&&sameOpenCheckpoint(openCheckpoint(db,peer),initialPeer),"exact saved document/head across close");
            MediaEngine media;Studio s(root,&media);const auto opened=explicitOpen(s,db,pid,afterCloseReady);
            s.resumeAfterOpen();QElapsedTimer t;t.start();
            wait([&]{return t.elapsed()>=1350;},"cold idle with no replay",5000);
            require(ep.models.size()==posts&&trap.models.isEmpty()&&wireCount==posts&&db.get(R::receiptSpace,jid)==receipt&&
                sameOpenCheckpoint(openCheckpoint(db,pid),opened)&&sameOpenCheckpoint(openCheckpoint(db,peer),initialPeer)&&
                ScopeEvidence::semanticHash(db.get("documents",pid))==ScopeEvidence::semanticHash(after)&&db.get("documents",peer)==peerBefore&&
                s.exportTasks()==explicitExports,"cold retained real result; never replay");
            require(s.prepareNormalRoleCreate(jid).isEmpty()&&!s.openNormalRoleRecognitionAfterClose(jid),"no reconstructed native token");
            NativeAcceptanceCapture::json(capture,"cold-open.json",{{"beforeExplicitOpen",openCheckpointHashes(afterCloseReady)},
                {"afterExplicitOpen",openCheckpointHashes(opened)},{"afterCold",openCheckpointHashes(openCheckpoint(db,pid))},
                {"peerAfterCold",openCheckpointHashes(openCheckpoint(db,peer))},{"onlyOpenedAtChangedOnExplicitOpen",true},{"exactPostOpenColdUnchanged",true}});
        }
        for(const auto&p:files)require(sha(p)==digests.value(p),"original bytes unchanged");
        return 0;
    }catch(const std::exception&e){std::cerr<<"NORMAL_ROLE_NATIVE_HOST: "<<e.what()<<"\n";return 1;}
}
