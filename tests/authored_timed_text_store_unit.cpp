// Independent temporary native Store and actual authored bytes. No native UI,
// queue, external media, ASR, provider, production files, or legacy blind data.
#include "core/sourceunderstandingtimedtextstore.h"
#include <QCoreApplication>
#include <iostream>
#include <stdexcept>
using namespace AuthoredTimedText;
namespace S=AuthoredTimedTextStore;
namespace {
void check(bool good,const char*why){if(!good)throw std::runtime_error(why);}
QString sha(QByteArray b){return QString::fromLatin1(QCryptographicHash::hash(b,QCryptographicHash::Sha256).toHex());}
void write(const QString&p,const QByteArray&b){QFile f(p);check(f.open(QIODevice::WriteOnly|QIODevice::Truncate)&&f.write(b)==b.size(),"fixture write");}
void owner(Store&db,const S::Permit&p,std::optional<Request> req={}) {
    db.put("chat/"+p.project,p.owner,QJsonObject{{"id",p.owner},{"role","user"},{"analysisOnly",true},{"authoredTimedTextGrant",S::grant(p,req)}});
}
}
int main(int argc,char**argv) {
    QCoreApplication app(argc,argv);
    try {
        QTemporaryDir tmp;
        check(tmp.isValid(),"temporary root");
        const auto path=tmp.filePath("captions.srt");
        const QByteArray bytes="3\n00:00:03,000 --> 00:00:05,000\norange\n\n7\n00:00:04,000 --> 00:00:06,500\npeach\n";
        write(path,bytes);
        const auto canonical=QFileInfo(path).canonicalFilePath();
        const QJsonObject row{{"id","subtitle-A"},{"name","captions.srt"},{"kind","subtitle"},{"imported",true},{"path",canonical},
            {"size",qint64(bytes.size())},{"contentId",sha(bytes)}};
        const QJsonObject doc{{"id","project-A"},{"revision",2},{"assets",QJsonArray{row}},{"clips",QJsonArray{}}};
        auto current=Currentness::Current;
        S::Permit p{"project-A","subtitle-A","owner-recognize",SourceUnderstanding::hash(row),2,1,[&]{return current;}};
        const Request req{{3000,6500},{4000,4001},{}};
        auto q=p;q.owner="owner-query";q.generation=2;
        QJsonObject savedDoc;
        {
            Store db(tmp.filePath("store"));
            db.put("projects",p.project,QJsonObject{{"id",p.project}});
            db.put("documents",p.project,doc);
            savedDoc=db.get("documents",p.project);
            check(S::recognize(db,p)==Status::InvalidScope&&db.count(S::indexSpace)==0,"import alone never authorizes recognition");
            owner(db,p);
            auto cancelledPublish=p;
            cancelledPublish.current=[&]{return db.count(S::indexSpace)>0?Currentness::Cancelled:Currentness::Current;};
            check(S::recognize(db,cancelledPublish)==Status::Cancelled&&db.count(S::indexSpace)==0&&db.count(S::receiptSpace)==0,
                "cancellation after both staged rows inserted rolls back atomic publication");
            const auto stalePrepared=S::prepareFrozenRecognition(S::authorizedRecognitionRow(db,p),p);
            check(stalePrepared.prepared.has_value(),"prepare current actual bytes");
            auto changedBeforeCommit=bytes;changedBeforeCommit.replace("orange","tomato");
            write(path,changedBeforeCommit);
            S::CommitResult staleCommit;
            db.transaction([&]{staleCommit=S::commitPreparedInsideTransaction(db,p,*stalePrepared.prepared);});
            check(staleCommit.status==Status::Stale&&db.count(S::indexSpace)==0&&db.count(S::receiptSpace)==0,
                  "prepared original changed before commit, zero publication");
            write(path,bytes);
            const auto prepared=S::prepareFrozenRecognition(S::authorizedRecognitionRow(db,p),p);
            check(prepared.status==Status::Ok&&prepared.prepared.has_value()&&db.count(S::indexSpace)==0&&db.count(S::receiptSpace)==0,
                  "actual private source preparation performs no Store publication");
            check(S::commitPreparedInsideTransaction(db,p,*prepared.prepared).status==Status::InvalidScope&&
                  db.count(S::receiptSpace)==0,"prepared publication requires active native write transaction");
            try {
                db.transaction([&]{
                    S::commitPreparedInsideTransaction(db,p,*prepared.prepared,[&](const QString&id){
                        db.put("syntheticQueue","item",QJsonObject{{"receipt",id}});
                        return Status::Stale;
                    });
                });
                check(false,"queue failure must abort");
            } catch(const S::PublicationAborted&e) {
                check(e.status==Status::Stale&&db.count(S::receiptSpace)==0&&db.count(S::indexSpace)==0&&db.count("syntheticQueue")==0,
                    "enclosing queue and receipt rollback together");
            }
            S::CommitResult committed;
            db.transaction([&]{
                committed=S::commitPreparedInsideTransaction(db,p,*prepared.prepared,[&](const QString&id){
                    db.put("syntheticQueue","item",QJsonObject{{"receipt",id}});
                    return Status::Ok;
                });
            });
            check(committed.status==Status::Ok&&!committed.receiptId.isEmpty()&&db.count(S::receiptSpace)==1&&db.count(S::indexSpace)==1&&
                db.get("syntheticQueue","item")["receipt"]==committed.receiptId,"actual bytes receipt and queue committed in enclosing transaction without nesting");
            check(db.get("documents",p.project)==savedDoc,"no document revision/row edit");
            check(S::query(db,q,req).status==Status::InvalidScope,"cold/new query requires native message grant");
            owner(db,q,req);
            const auto result=S::query(db,q,req);
            check(result.status==Status::Ok&&result.cues.size()==2&&result.overlapPresent,"exact source file clock overlap");
            check(result.cues[0].authoredIndex==3&&result.cues[0].literal=="orange"&&result.cues[0].interval.start==3000&&
                result.cues[1].authoredIndex==7&&result.cues[1].literal=="peach"&&result.cues[1].interval.end==6500,"literal text and original intervals");
            auto broaden=req;broaden.allowed={0,7000};
            check(S::query(db,q,broaden).status==Status::InvalidScope,"native exact full-context grant not caller-driven");
            owner(db,q,Request{{4000,6500},{4000,4001},{}});
            auto part=S::query(db,q,Request{{4000,6500},{4000,4001},{}});
            check(part.status==Status::PartialContext&&part.cues.size()==1&&part.cues[0].literal=="peach","no partial original cue disclosure");
            owner(db,q,req);
            auto peer=q;peer.asset="subtitle-peer";owner(db,peer,req);
            check(S::query(db,peer,req).status==Status::InvalidScope,"peer asset never borrowed");
            owner(db,q,req);
            auto duplicate=doc;duplicate["assets"]=QJsonArray{row,row};db.put("documents",p.project,duplicate);
            check(S::query(db,q,req).status==Status::InvalidScope,"duplicate asset ID rejected");
            db.put("documents",p.project,doc);
        }
        {
            Store db(tmp.filePath("store"));
            check(S::query(db,q,req).cues.size()==2,"cold reparse under new owner grant exact physical source");
            current=Currentness::Cancelled;
            check(S::query(db,q,req).status==Status::Cancelled,"cancelled query cannot disclose");
            current=Currentness::Current;
            const auto mtime=QFileInfo(path).lastModified();
            auto modified=bytes;modified.replace("orange","tomato");
            write(path,modified);
            QFile f(path);check(f.open(QIODevice::ReadOnly)&&f.setFileTime(mtime,QFileDevice::FileModificationTime),"restore original mtime");f.close();
            check(S::query(db,q,req).status==Status::DigestMismatch,"same-size changed bytes restored mtime do not reuse");
            check(S::recognize(db,p)==Status::DigestMismatch&&db.count(S::receiptSpace)==1,"changed bytes never published");
            write(path,bytes);
            check(S::query(db,q,req).cues.size()==2,"exact original bytes recover independently");
            auto other=q;other.project="project-B";owner(db,other,req);
            check(S::query(db,other,req).status==Status::InvalidScope,"project isolation");
            check(db.get("documents",p.project)==savedDoc,"cold recognition/query left document unchanged");
            QFile original(path);check(original.open(QIODevice::ReadOnly)&&original.readAll()==bytes,"source bytes untouched");
        }
        std::cout<<"authored timed text Store synthetic native-row and physical-byte checks passed\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
