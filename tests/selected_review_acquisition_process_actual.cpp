// Future actual QProcess mock fixture only. No physical decoder, online
// model, native owner, offline containment or user media qualification.
#define main selected_review_frame_process_fixture_main
#include "selected_review_frame_process_actual.cpp"
#undef main
#include "selectedreviewacquisition.h"
namespace A=SelectedReviewAcquisition;
struct RunResult {R::Status status=R::Status::Rejected;bool terminal=false;QList<A::Capture> captures;int calls=0;};
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    const auto mode=QFileInfo(QCoreApplication::applicationFilePath()).completeBaseName();
    try{
        if(mode.startsWith("mock-"))return child(mode);
        QTemporaryDir temp;require(temp.isValid(),"isolated runtime");
        const auto root=QFileInfo(temp.path()).canonicalFilePath();
        const auto source=QDir(root).filePath("synthetic.mp4");
        {QFile f(source);require(f.open(QIODevice::WriteOnly)&&f.write("mock source only")==16,"fixture only");}
        QHash<QString,QString> helpers;
        for(const auto&name:{QString("valid"),QString("nonzero"),QString("stale"),QString("cancel")}){
#ifdef Q_OS_WIN
            const QString suffix=".exe";
#else
            const QString suffix;
#endif
            const auto path=QDir(root).filePath("mock-"+name+suffix);
            require(QFile::copy(QCoreApplication::applicationFilePath(),path),"physical test child copy");
            require(QFile(path).setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner),"child executable");
            helpers[name]=path;
        }
        const auto digest=fileHash(source);const QString hash(64,'a');
        A::Selection selection;selection.valid=true;selection.project="fixture-project";selection.job="fixture-job";
        selection.owner="fixture-owner";selection.step="fixture-step";selection.revision=2;selection.epoch=1;
        selection.bindingHash=hash;selection.nativeReceiptHash=hash;
        selection.groups={{"clip0","asset0",digest,hash,1000,3000,1,1000,{{1000,1500,1200}}},
                          {"clip1","asset0",digest,hash,3000,5000,1,1000,{{3000,3500,3200}}}};
        auto configure=[&](const QString&name){R::Config c;c.helperPath=helpers.value(name);c.privateRuntimeRoot=root;
            c.trustedToolDirs={root,QFileInfo(QCoreApplication::applicationDirPath()).canonicalFilePath()};c.remainingMs=5000;
#ifdef Q_OS_WIN
            c.systemRoot=QFileInfo(qEnvironmentVariable("SystemRoot")).canonicalFilePath();
#endif
            return c;};
        auto leaseFor=[&](int index,const R::Config&c){const auto g=selection.groups.at(index);R::Lease l;
            l.project=selection.project;l.job=selection.job;l.owner=selection.owner;l.step=selection.step;l.revision=selection.revision;l.epoch=selection.epoch;
            l.actualBindingHash=selection.bindingHash;l.nativeReceiptHash=selection.nativeReceiptHash;l.profileHash=g.profileHash;
            l.sourceDigest=digest;l.stagedDigest=digest;l.stagedPath=source;l.helperPath=c.helperPath;l.helperHash=fileHash(c.helperPath);
            l.requestHash=R::sha(data(R::request({source,g.begin,g.end,g.cells})));return l;};
        qputenv(A::E::flag,"1");qputenv("PRIVATE_TEST_API_KEY","never inherited");
        // Every case has a separate synthetic gate; this is not a proof of
        // one native lease per real Studio step. The callback supplies only
        // synthetic current/attestation; actual containment is untested.
        for(const auto&scenario:{QString("valid"),QString("nonzero"),QString("stale"),QString("cancel"),QString("destroy_parent"),QString("explicit_retire"),QString("stale_between")}){
            A::BatchGate gate(selection,12000);auto parent=std::make_unique<QObject>();bool live=true;
            auto stage=[&](int i,const QString&name,RunResult&got,QEventLoop&loop){
                auto conf=configure(name);auto lease=leaseFor(i,conf);
                auto current=[&,lease]()->std::optional<R::Lease>{if(!live||fileHash(source)!=lease.stagedDigest||fileHash(lease.helperPath)!=lease.helperHash)return {};return lease;};
                auto done=[&](R::Status status,bool terminal,QList<A::Capture> points){got.status=status;got.terminal=terminal;got.captures=std::move(points);++got.calls;loop.quit();};
                auto*session=gate.startBatch(parent.get(),conf,lease,current,[&]{return live;},[]{return true;},done);
                require(session,"first permitted issuance");
                require(!gate.startBatch(parent.get(),conf,lease,current,[&]{return live;},[]{return true;},done),"duplicate while busy denied");
                return session;};
            RunResult first;QEventLoop firstLoop;stage(0,"valid",first,firstLoop);
            QTimer::singleShot(7000,&firstLoop,&QEventLoop::quit);firstLoop.exec();
            require(first.calls==1&&first.status==R::Status::Ready&&!first.terminal&&first.captures.isEmpty(),"intermediate prefix never exposed");
            {
                auto conf=configure("valid");auto old=leaseFor(0,conf);
                auto ignored=[](R::Status,bool,QList<A::Capture>){};
                require(!gate.startBatch(parent.get(),conf,old,[old]{return std::optional<R::Lease>{old};},[]{return true;},[]{return true;},ignored),"previous group lease cannot replay");
            }
            if(scenario=="stale_between"){
                auto conf=configure("valid");auto lease=leaseFor(1,conf);live=false;
                require(!gate.startBatch(parent.get(),conf,lease,[lease]{return std::optional<R::Lease>{lease};},[&]{return live;},[]{return true;},[](R::Status,bool,QList<A::Capture>){}),"stale before next issue denied");
                require(gate.retired(),"stale between batches retires retained prefix");continue;
            }
            RunResult final;QEventLoop loop;
            const bool destroy=scenario=="destroy_parent",retire=scenario=="explicit_retire";
            const auto childMode=destroy||retire?QString("cancel"):scenario;
            const auto marker=QDir(root).filePath("mock-"+childMode+".prefix");QFile::remove(marker);
            auto*session=stage(1,childMode,final,loop);bool prefix=false;
            QTimer poll;poll.setInterval(5);
            if(scenario=="stale"||scenario=="cancel"||destroy||retire){
                QObject::connect(&poll,&QTimer::timeout,&loop,[&]{if(!QFileInfo::exists(marker))return;
                    poll.stop();prefix=true;
                    if(scenario=="stale")live=false;
                    else if(destroy){parent.reset();loop.quit();}
                    else if(retire){gate.retire();QTimer::singleShot(100,&loop,&QEventLoop::quit);}
                    else session->cancel();});poll.start();
            }
            QTimer::singleShot(7000,&loop,&QEventLoop::quit);loop.exec();poll.stop();
            require(gate.retired(),"terminal gate retired");
            if(destroy||retire)require(prefix&&final.calls==0&&final.captures.isEmpty(),"teardown no late callback or prefix");
            else if(scenario=="valid")require(final.calls==1&&final.terminal&&final.status==R::Status::Ready&&final.captures.size()==2&&
                final.captures[0].clip=="clip0"&&final.captures[1].clip=="clip1"&&final.captures[0].point.exact&&final.captures[1].point.exact,"all ordered captures only at terminal success");
            else{
                const auto wanted=scenario=="stale"?R::Status::Stale:scenario=="cancel"?R::Status::Cancelled:R::Status::ChildFailed;
                require(final.calls==1&&final.terminal&&final.status==wanted&&final.captures.isEmpty(),"terminal failure discards earlier successful capture");
                if(scenario!="nonzero")require(prefix,"actual child valid prefix before cancel/stale");
            }
            if(parent){auto conf=configure("valid");auto old=leaseFor(1,conf);require(!gate.startBatch(parent.get(),conf,old,[old]{return std::optional<R::Lease>{old};},[]{return true;},[]{return true;},[](R::Status,bool,QList<A::Capture>){}),"retired gate no restart");}
            require(fileHash(source)==digest,"source fixture unchanged");
        }
        qunsetenv(A::E::flag);qunsetenv("PRIVATE_TEST_API_KEY");
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
