#pragma once
// Isolated native fixture only: never included in antcore or default tests.
#include "selectedreviewacquisition.h"
#include "projectroute.h"
#include <QTcpServer>
#include <QTcpSocket>
#ifdef Q_OS_MACOS
#include <sys/mount.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
namespace SelectedNativeFixture {
namespace A=SelectedReviewAcquisition;
namespace P=A::P;
namespace SP=SourceUnderstandingPlanProof;
inline QString quote(const QString&s){auto j=QJsonDocument(QJsonArray{s}).toJson(QJsonDocument::Compact);return QString::fromUtf8(j.mid(1,j.size()-2));}
#ifdef Q_OS_MACOS
// Only the fixed OS broker on the signed read-only system volume may use
// this separate test identity. Never weaken ordinary user source stamps.
inline QString fixedSystemBrokerIdentity(const QString&path){
    const QFileInfo f(path);
    if(path!=QStringLiteral("/usr/bin/sandbox-exec")||f.isSymLink()||f.canonicalFilePath()!=path)return {};
    const auto name=QFile::encodeName(path);struct stat info{};struct statfs fs{};
    if(::stat(name.constData(),&info)!=0||::statfs(name.constData(),&fs)!=0||!S_ISREG(info.st_mode)||
       info.st_uid!=0||!info.st_ino||info.st_size<=0||(info.st_mode&(S_IWGRP|S_IWOTH))||
       !(fs.f_flags&MNT_RDONLY)||::access(name.constData(),W_OK)==0)return {};
    return QStringLiteral("%1/%2/%3/%4/%5/%6/%7").arg(qulonglong(info.st_dev)).arg(qulonglong(info.st_ino))
        .arg(qlonglong(info.st_size)).arg(qlonglong(info.st_mtimespec.tv_sec)).arg(qlonglong(info.st_mtimespec.tv_nsec))
        .arg(qlonglong(info.st_ctimespec.tv_sec)).arg(qlonglong(info.st_ctimespec.tv_nsec));
}
#endif
inline void run(Studio&studio,Store&db,const QString&jobId,const QJsonObject&actual){
    require(qEnvironmentVariableIntValue("ANTCUT_SELECTED_NATIVE_ACQUISITION_TEST_ENABLE")==1,"separate explicit selected native test");
#ifndef Q_OS_MACOS
    require(false,"physical selected native controller unavailable on Windows");
#else
    const auto job=db.get("jobs",jobId);const auto pid=job.value("projectId").toString();
    const auto step=jobId+"/"+job.value("commands").toArray().first().toObject().value("stepId").toString();
    const auto run=SP::get(&studio,jobId);require(run&&run->postverified&&!run->semanticReviewVerified&&run->semanticReviewSent,"real running post-save pending reviewer");
    const auto record=A::H::currentActual(db,job,step,actual);require(!record.isEmpty(),"actual native receipt required");
    const auto liveReceipt=db.get("wholeStyleWriteReceipts",step),oldReview=db.get(A::H::reviewSpace,step);
    const auto history=db.history(pid,100,true);const auto route=job.value("connectionId").toString();
    bool retired=false;QObject token;
    QObject::connect(&studio,&Studio::projectChanged,&token,[&]{retired=true;});
    QObject::connect(&studio,&Studio::settingsChanged,&token,[&]{retired=true;});
    // Fixture-only conservative guard. Actual product must use its private
    // sourceUnderstandingPlanLive and host monotonic active generation.
    bool firstFast=true,firstFull=true;
    auto fast=[&]{
        // Match the production post-save path: nativeRoundCurrent replays
        // the active actual write preserving the current revision metadata.
        // run->initial is the HISTORICAL pre-write image. durable() correctly
        // rejects that pre-image after an actual committed round (W40c).
        QJsonObject reconstructed;
        const bool nativeRound=ProviderWholeScope::nativeRoundCurrent(db,job,actual,run->proof,&reconstructed);
        const QJsonObject checks{{"notRetired",!retired},{"sameRuntimeRun",SP::get(&studio,jobId)==run},
            {"monitorLive",!run->monitor->cancelled.load()},{"projectCurrent",studio.projectId()==pid},
            {"connectionCurrent",studio.activeConnectionId()==route},{"jobCurrent",db.get("jobs",jobId)==job},
            {"ownerRunning",db.get("chat/"+pid,run->owner).value("status")=="running"},
            {"ownerCurrent",SP::ownerCurrent(db,job,run->proof)},{"projectRouteCurrent",ProjectRoute::jobValid(db,job)},
            {"allHeldObjectsCurrent",SP::heldCurrent(*run)},{"nativeRoundCurrent",nativeRound},
            {"reconstructedRevisionCurrent",nativeRound&&reconstructed.value("revision")==actual.value("revision")},
            {"durableReplayMatchesSeal",nativeRound&&SP::durable(db,job,run->proof,reconstructed)==run->seal},
            {"scopeProofCurrent",ProviderWholeScope::current(db,job,actual)==run->proof},
            {"heldSealCurrent",run->seal.value("heldHash")==A::C::hash(run->held)},
            {"descriptorsCurrent",SP::descriptors(run->proof,actual)==run->descriptors},
            {"actualDocumentCurrent",db.get("documents",pid)==actual},
            {"actualBindingCurrent",A::H::currentActual(db,job,step,actual)==record},
            {"nativeReceiptCurrent",db.get("wholeStyleWriteReceipts",step)==liveReceipt},
            {"oldReviewUnchanged",db.get(A::H::reviewSpace,step)==oldReview}};
        bool good=true;for(auto v:checks)good&=v==true;
        if(firstFast||!good){audit("selected-native-guard-booleans",checks);firstFast=false;}
        return good;
    };
    auto fullFresh=[&]{if(!fast())return false;for(auto it=run->descriptors.constBegin();it!=run->descriptors.constEnd();++it){
        // Synthetic tiny source files only; no GUI-thread full rehash in product.
        auto got=ProposalSourceProof::hashHeld(it.value().toObject(),run->monitor,A::C::maxSourceBytes);
        const auto expected=run->held.value(it.key()).toObject();
        const QJsonObject checks{{"heldFile",bool(got.file)},{"success",got.result.value("ok")==true},
            {"shaMatches",got.result.value("sha256")==expected.value("sha256")},
            {"signatureMatches",got.result.value("signature")==expected.value("signature")},
            {"objectStampMatches",got.result.value("objectStamp")==expected.value("objectStamp")},
            {"sizeMatches",got.result.value("bytes")==expected.value("bytes")},{"exactProofMatches",got.result==expected}};
        const bool good=got.file&&got.result==expected;
        if(firstFull||!good)audit("selected-native-source-rehash-booleans",checks);
        if(!good)return false;
    }firstFull=false;return fast();};
    require(fullFresh(),"all actual source bytes current including unselected peer");
    A::E::Input request;request.live=fast;request.verifiedPoint=[](const QString&,const QJsonObject&){return false;};request.verifiedInterval=request.verifiedPoint;
    for(auto row:actual.value("clips").toArray())request.demands[row.toObject().value("id").toString()]={A::E::Visual::Static};
    qputenv(A::E::flag,"1");
    const auto selection=A::freeze(db,job,step,actual,run->seal,run->held,1,request);
    require(selection.valid&&!selection.overBudget&&selection.groups.size()==2,"actual two selected groups");
    const QString helper=QFileInfo(qEnvironmentVariable("ANTCUT_SELECTED_NATIVE_TEST_HELPER")).canonicalFilePath(),broker="/usr/bin/sandbox-exec";
    const auto python=QFileInfo(qEnvironmentVariable("ANTCUT_SELECTED_NATIVE_TEST_PYTHON")).canonicalFilePath();
    const auto helperHash=sha(helper),brokerHash=sha(broker),pythonHash=sha(python);
    const auto bin=QCoreApplication::applicationDirPath();QString nativeHelper;
    for(const auto&candidate:{bin+"/../Helpers/AntAssistant",bin+"/AntAssistant",qEnvironmentVariable("ANT_ASSISTANT_PATH")})
        if(QFileInfo(candidate).isExecutable()){nativeHelper=QFileInfo(candidate).canonicalFilePath();break;}
    require(!helper.isEmpty()&&helper==nativeHelper&&P::digest(helperHash)&&P::digest(brokerHash)&&
        helperHash==qEnvironmentVariable("ANTCUT_SELECTED_NATIVE_TEST_HELPER_SHA")&&brokerHash==qEnvironmentVariable("ANTCUT_SELECTED_NATIVE_TEST_BROKER_SHA")&&
        !python.isEmpty()&&QFileInfo(python).isExecutable()&&P::digest(pythonHash)&&pythonHash==qEnvironmentVariable("ANTCUT_SELECTED_NATIVE_TEST_PYTHON_SHA"),
        "exact sealed native helper, OS broker and diagnostic interpreter pins");
    QTemporaryDir tmp;require(tmp.isValid(),"private disposable stage");const auto root=QFileInfo(tmp.path()).canonicalFilePath();
    const QString profile=QDir(root).filePath("physical-selected-network-deny.sb");
    QString policy="(version 1)\n(allow default)\n(deny network*)\n";
    for(auto v:run->descriptors){const auto original=v.toObject().value("path").toString();
        require(QFileInfo(original).canonicalFilePath()==original,"canonical original");policy+="(deny file-read-data (literal "+quote(original)+"))\n";}
    {QFile f(profile);const auto bytes=policy.toUtf8();require(f.open(QIODevice::WriteOnly|QIODevice::NewOnly)&&f.write(bytes)==bytes.size(),"sealed test OS policy");}
    require(QFile::setPermissions(profile,QFileDevice::ReadOwner),"read-only physical policy");const auto profileHash=sha(profile);require(profileHash==P::sha(policy.toUtf8()),"exact fixed OS policy bytes");
    const auto pins=[&]{return sha(helper)==helperHash&&sha(broker)==brokerHash&&sha(python)==pythonHash&&sha(profile)==profileHash;};
    // Real physical positive/negative localhost check for the EXACT OS
    // broker/profile used for captured helper below; not an env assertion.
    QTcpServer listener;require(listener.listen(QHostAddress::LocalHost,0),"isolated localhost probe");
    QTcpSocket direct;direct.connectToHost(QHostAddress::LocalHost,listener.serverPort());require(direct.waitForConnected(2000),"positive localhost available outside child sandbox");direct.abort();
    QProcess blocked;blocked.start(broker,{"-f",profile,"/usr/bin/nc","-z","-w","1","127.0.0.1",QString::number(listener.serverPort())});
    const bool ncFinished=blocked.waitForFinished(4000);const auto ncOut=blocked.readAllStandardOutput(),ncErr=blocked.readAllStandardError();
    // macOS nc can exit nonzero with empty stderr on the same actual sandbox
    // permission denial. Independently require the real syscall errno using
    // the exact sealed interpreter; don't interpret nc exit alone as proof.
    const QString probeCode=QStringLiteral("import socket,sys,errno; s=socket.socket(); e=s.connect_ex(('127.0.0.1',int(sys.argv[1]))); print(e); sys.exit(0 if e in (errno.EPERM,errno.EACCES) else 1)");
    QProcess errnoProbe;errnoProbe.start(broker,{"-f",profile,python,"-c",probeCode,QString::number(listener.serverPort())});
    const bool errnoFinished=errnoProbe.waitForFinished(5000);const auto errnoOut=errnoProbe.readAllStandardOutput().trimmed(),errnoErr=errnoProbe.readAllStandardError();
    bool numeric=false;const int deniedErrno=errnoOut.toInt(&numeric);
    const bool permissionDenied=numeric&&(deniedErrno==1||deniedErrno==13);
    audit("selected-native-physical-network-proof",{{"directPositive",true},{"ncFinished",ncFinished},{"ncExit",blocked.exitCode()},
        {"ncStdoutBytes",ncOut.size()},{"ncStderrBytes",ncErr.size()},{"errnoFinished",errnoFinished},
        {"errnoExit",errnoProbe.exitCode()},{"errno",deniedErrno},{"errnoStderrBytes",errnoErr.size()},{"permissionDenied",permissionDenied}});
    require(ncFinished&&blocked.exitStatus()==QProcess::NormalExit&&blocked.exitCode()!=0&&errnoFinished&&
        errnoProbe.exitStatus()==QProcess::NormalExit&&errnoProbe.exitCode()==0&&permissionDenied,"physical OS actual network permission deny");listener.close();
    const auto original=run->descriptors.begin().value().toObject().value("path").toString();
    QProcess denied;denied.start(broker,{"-f",profile,"/bin/cat",original});
    require(denied.waitForFinished(4000)&&denied.exitStatus()==QProcess::NormalExit&&denied.exitCode()!=0&&denied.readAllStandardOutput().isEmpty(),"physical OS original-data deny");
    require(pins()&&fullFresh(),"same physical policy and sealed byte identity");
    const auto helperStamp=ProposalSourceProof::nativeFileStamp(helper),profileStamp=ProposalSourceProof::nativeFileStamp(profile);
    // Immutable signed system files deliberately carry coarse clocks;
    // actual user source stamp validation remains strict. Bind only this
    // fixed read-only system broker by native identity + full exact SHA.
    const auto brokerSystemIdentity=fixedSystemBrokerIdentity(broker);
    QProcess signature;signature.start("/usr/bin/codesign",{"--verify","--strict",broker});
    const bool signatureFinished=signature.waitForFinished(5000);const bool signatureValid=signatureFinished&&signature.exitStatus()==QProcess::NormalExit&&signature.exitCode()==0;
    audit("selected-native-fixed-broker-proof",{{"systemReadOnlyRootIdentity",!brokerSystemIdentity.isEmpty()},
        {"strictUserStampPresent",!ProposalSourceProof::nativeFileStamp(broker).isEmpty()},
        {"systemCodeSignatureValid",signatureValid},{"exactBrokerSHA",sha(broker)==brokerHash},
        {"helperStrictStampPresent",!helperStamp.isEmpty()},{"profileStrictStampPresent",!profileStamp.isEmpty()}});
    require(signatureValid&&!brokerSystemIdentity.isEmpty()&&sha(broker)==brokerHash,"actual fixed signed read-only OS broker identity");
    const auto physicalLaunchCurrent=[&]{return !helperStamp.isEmpty()&&!profileStamp.isEmpty()&&
        fixedSystemBrokerIdentity(broker)==brokerSystemIdentity&&sha(broker)==brokerHash&&
        ProposalSourceProof::nativeFileStamp(helper)==helperStamp&&ProposalSourceProof::nativeFileStamp(profile)==profileStamp;};
    QObject processOwner;A::BatchGate gate(selection,75000);QList<A::Capture> captured;
    // Single controller, one live generation in this fixture; not a
    // cross-job/host lease uniqueness qualification.
    for(qsizetype i=0;i<selection.groups.size();++i){
        const auto g=selection.groups.at(i);const auto path=run->descriptors.value(g.asset).toObject().value("path").toString();
        const auto staged=QDir(root).filePath(QString("stage-%1.mp4").arg(i));
        require(fullFresh()&&sha(path)==g.digest&&QFile::copy(path,staged)&&QFile::setPermissions(staged,QFileDevice::ReadOwner)&&sha(staged)==g.digest,"actual private staged exact bytes");
        P::Config config;config.helperPath=helper;config.privateRuntimeRoot=root;config.trustedToolDirs={"/usr/bin","/bin"};config.testSandboxProfile=profile;
        P::Lease lease;lease.project=selection.project;lease.job=jobId;lease.owner=selection.owner;lease.step=step;lease.epoch=selection.epoch;lease.revision=selection.revision;
        lease.actualBindingHash=selection.bindingHash;lease.nativeReceiptHash=selection.nativeReceiptHash;lease.sourceDigest=g.digest;lease.stagedDigest=g.digest;
        lease.profileHash=g.profileHash;lease.helperPath=helper;lease.helperHash=helperHash;lease.stagedPath=staged;
        const auto batchRequest=P::request({staged,g.begin,g.end,g.cells});
        lease.requestHash=P::sha(QJsonDocument(batchRequest).toJson(QJsonDocument::Compact));
        audit("selected-native-batch-admission-booleans",{{"gateCurrent",!gate.retired()},{"flag",A::E::enabled()},
            {"selectionValid",selection.valid&&!selection.overBudget},{"physicalCurrent",physicalLaunchCurrent()},
            {"fastCurrent",fast()},{"requestNonempty",!batchRequest.isEmpty()},{"leaseShape",P::leaseShape(lease)},
            {"project",lease.project==selection.project},{"job",lease.job==selection.job},{"owner",lease.owner==selection.owner},
            {"step",lease.step==selection.step},{"epoch",lease.epoch==selection.epoch},{"revision",lease.revision==selection.revision},
            {"binding",lease.actualBindingHash==selection.bindingHash},{"receipt",lease.nativeReceiptHash==selection.nativeReceiptHash},
            {"source",lease.sourceDigest==g.digest&&lease.stagedDigest==g.digest},{"profile",lease.profileHash==g.profileHash},
            {"deadline",config.remainingMs>0}});
        auto current=[&]()->std::optional<P::Lease>{if(!pins()||!fullFresh()||sha(staged)!=g.digest)return {};return lease;};
        bool done=false;P::Status status=P::Status::Rejected;bool terminal=false;
        auto *session=gate.startBatch(&processOwner,config,lease,current,fast,physicalLaunchCurrent,[&](P::Status s,bool t,QList<A::Capture> points){
            status=s;terminal=t;captured=std::move(points);done=true;});
        require(session,"native actual selected helper issuance");wait([&]{return done;},"private actual selected helper",76000);
        require(status==P::Status::Ready&&terminal==(i+1==selection.groups.size())&&(!terminal?captured.isEmpty():captured.size()==2),"no intermediate raw prefix; terminal aggregate");
        require(current().has_value(),"actual byte and lease recheck after capture");
        require(QFile::setPermissions(staged,QFileDevice::ReadOwner|QFileDevice::WriteOwner)&&QFile::remove(staged),"only private staged file cleanup");
    }
    require(gate.retired()&&fullFresh()&&pins(),"terminal exact native receipt and original state");
    for(const auto&sample:captured){const auto &point=sample.point;require(point.exact&&!point.jpeg.isEmpty()&&P::sha(point.jpeg)==point.jpegHash,"actual JPEG captured");
        const auto decoded=QImage::fromData(point.jpeg,"JPEG");const auto source=A::C::assetRow(actual,sample.asset).value("path").toString();
        // Independently compare the native rational PTS against actual source
        // frame ticks, never the requested sample target or nominal FPS.
        QProcess probe;probe.start(AudioTiming::executable("ffprobe"),{"-v","error","-select_streams","v:0","-show_frames","-show_streams",
            "-show_entries","stream=time_base:frame=best_effort_timestamp","-of","json",source});
        require(probe.waitForFinished(15000)&&probe.exitCode()==0,"actual source PTS probe");
        const auto clock=QJsonDocument::fromJson(probe.readAllStandardOutput()).object();
        const auto denom=clock.value("streams").toArray().first().toObject().value("time_base").toString().split('/');
        require(denom.size()==2,"independent source rational clock");bool okN=false,okD=false;
        const qint64 n=denom[0].toLongLong(&okN),d=denom[1].toLongLong(&okD);require(okN&&okD&&n>0&&d>0,"valid independent rational time base");
        bool exact=false;const auto cap=std::numeric_limits<qint64>::max();
        for(auto v:clock.value("frames").toArray()){
            const auto t=v.toObject().value("best_effort_timestamp");const auto ticks=t.toInteger(-1);
            if(ticks<0||ticks>cap/n/point.denominator||point.pts>cap/point.numerator/d)continue;
            exact|=ticks*n*point.denominator==point.pts*point.numerator*d;
        }
        require(exact,"actual returned rational PTS independently decoded source frame");
        const auto scene=actualScene(decoded);require((source.contains("private-left")&&scene.contains("左侧"))||(source.contains("private-right")&&scene.contains("右侧")),"actual decoded selected source geometry");
        audit("selected-native-private-capture",{{"slotIndex",sample.clip==selection.groups.first().clip?0:1},{"sampleMs",point.sampleMs},
            {"pts",point.pts},{"numerator",point.numerator},{"denominator",point.denominator},{"jpegSha",point.jpegHash},{"pixelSha",point.pixelHash},
            {"rendered",false},{"creativeGoalVerified",false},{"sourceSceneOracle",scene}});
    }
    captured.clear();require(db.get("documents",pid)==actual&&db.history(pid,100,true)==history&&db.get(A::H::reviewSpace,step)==oldReview&&
        studio.exportTasks().isEmpty()&&fullFresh(),"selected capture no native write/reviewer result/export");
    require(QFile::setPermissions(profile,QFileDevice::ReadOwner|QFileDevice::WriteOwner)&&QFile::remove(profile),"physical policy fixture cleanup");
    qunsetenv(A::E::flag);
#endif
}
}
