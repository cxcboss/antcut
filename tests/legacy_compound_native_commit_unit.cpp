#include "legacycompoundcommit.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <iostream>
namespace {
using namespace LegacyCompoundCommit;
QString sha(const QByteArray&v){return QString::fromLatin1(QCryptographicHash::hash(v,QCryptographicHash::Sha256).toHex());}
struct Case{
    QTemporaryDir temp;
    QJsonObject doc,cert;
    QJsonArray candidate;
    QString pid,job,turn,prompt;
    QStringList files;
    QList<QByteArray> bytes;
    std::unique_ptr<Store> db;
    Case(){
        require(temp.isValid(),"owned isolated fixture");
        db=std::make_unique<Store>(temp.filePath("store"));
        doc=Edit::newDocument("Compound QA");
        pid=doc.value("id").toString();job=newId();turn=newId();
        QJsonArray assets,clips;
        for(int i=0;i<3;++i){
            const auto aid=newId(),rid=newId();
            const auto path=temp.filePath(QString("media-%1.mov").arg(i));
            const auto data=QByteArray("owned non-media bytes ")+QByteArray::number(i);
            QFile f(path);require(f.open(QIODevice::WriteOnly)&&f.write(data)==data.size(),"owned source bytes");f.close();
            assets.append(QJsonObject{{"id",aid},{"kind","video"},{"path",path},{"imported",true},{"durationMs",6000},
                {"contentId",sha(data)},{"contentSignature",analysisFileSignature(path)},{"hasAudio",true}});
            clips.append(QJsonObject{{"id",rid},{"track","video"},{"assetId",aid},{"startMs",4000*i},{"inMs",250},
                {"durationMs",4000},{"sourceDurationMs",4000},{"speed",1},{"volume",1}});
            files.append(path);bytes.append(data);
        }
        clips.append(QJsonObject{{"id",newId()},{"track","subtitle"},{"startMs",1000},{"durationMs",900},{"text","peer"}});
        doc["assets"]=assets;doc["clips"]=clips;doc["revision"]=2;
        prompt="第一段视频剪掉末尾0.25秒，第二段视频开头剪掉0.5秒，其余内容保持原样";
        cert=LegacyCompound::compile(doc,prompt,turn);require(!cert.isEmpty(),"exact compound authority");
        for(auto v:cert.value("steps").toArray())candidate.append(v.toObject().value("command"));
        db->transaction([&]{
            db->saveDocument(doc);
            db->put("chat/"+pid,turn,QJsonObject{{"id",turn},{"role","user"},{"text",prompt},{grantKey,cert}});
            db->put("jobs",job,QJsonObject{{"id",job},{"messageId",turn},{"projectId",pid},{"scope",pid},
                {"status","running"},{"stage","compound_prepare"},{"prompt",prompt},{grantKey,cert}});
        });
    }
    void zero(){
        require(db->get("documents",pid)==doc&&!db->hasRoundEdits(pid,job)&&
            !db->applied(appliedKey(job))&&db->get(receiptSpace,job).isEmpty(),"atomic zero document/round/receipt");
    }
    void sources()const{
        for(qsizetype i=0;i<files.size();++i){QFile f(files[i]);require(f.open(QIODevice::ReadOnly)&&f.readAll()==bytes[i],"source bytes protected");}
    }
    HeldSources hold(std::shared_ptr<PP::Monitor>monitor=std::make_shared<PP::Monitor>()){
        auto h=HeldSources::prepare(doc,cert,prompt,turn,std::move(monitor));
        require(h.current(doc,cert),"real held-byte proof");return h;
    }
};
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    try{
        qputenv("ANTCUT_LEGACY_COMPOUND_ENABLE","1");
        {
            Case c;auto h=c.hold();
            auto wrong=c.candidate;auto second=wrong.at(1).toObject();second["durationMs"]=3400;wrong.replace(1,second);
            require(commit(*c.db,c.pid,c.job,c.cert,wrong,h,[]{return true;}).status==Status::Rejected,"wrong quantity");
            c.zero();
            qunsetenv("ANTCUT_LEGACY_COMPOUND_ENABLE");
            require(commit(*c.db,c.pid,c.job,c.cert,c.candidate,h,[]{return true;}).status==Status::Rejected,"default OFF");
            c.zero();qputenv("ANTCUT_LEGACY_COMPOUND_ENABLE","1");
            // Real failure during SQLite after marker/receipt have been staged.
            const auto failed=commit(*c.db,c.pid,c.job,c.cert,c.candidate,h,[&]{return !c.db->applied(appliedKey(c.job));});
            require(failed.status==Status::Rejected,"actual transactional late CAS rollback");c.zero();
            const auto ok=commit(*c.db,c.pid,c.job,c.cert,c.candidate,h,[]{return true;});
            require(ok.status==Status::Committed&&ok.document.value("revision")==3&&
                c.db->get("documents",c.pid)==ok.document&&c.db->hasSingleActiveAIRoundEdit(c.pid,c.job)&&
                c.db->get(receiptSpace,c.job)==ok.receipt&&c.db->applied(appliedKey(c.job)),"actual single durable compound round");
            const auto before=c.doc.value("clips").toArray(),after=ok.document.value("clips").toArray();
            require(after.size()==before.size()&&after.at(0).toObject().value("durationMs")==3750&&
                after.at(1).toObject().value("inMs")==750&&after.at(1).toObject().value("durationMs")==3500&&
                after.at(2)==before.at(2)&&after.at(3)==before.at(3)&&ok.document.value("assets")==c.doc.value("assets"),"actual native row geometry and peers");
            require(commit(*c.db,c.pid,c.job,c.cert,c.candidate,h,[]{return true;}).status==Status::Rejected,"never replay committed grant");
            c.sources();
            const auto history=c.db->undoEntries(c.pid,false,true);
            require(history.size()==1,"one actual undoable round row");
            auto reverted=ok.document;
            const auto entry=history.first().toObject();
            const auto patch=entry.value("patch").toArray();
            const auto seq=entry.value("seq").toInteger(-1);
            require(seq>0&&!patch.isEmpty()&&Edit::replay(reverted,patch,true)==0&&
                ScopeEvidence::semanticHash(reverted)==ScopeEvidence::semanticHash(c.doc),"actual stored inverse delta");
            reverted["revision"]=ok.document.value("revision").toInteger()+1;reverted["updatedAt"]=nowISO();
            c.db->transaction([&]{c.db->saveDocument(reverted);c.db->markUndo(seq,true);});
            require(c.db->get("documents",c.pid)==reverted&&!c.db->hasSingleActiveAIRoundEdit(c.pid,c.job),"actual native Store undo");
            const auto redo=c.db->undoEntries(c.pid,true,false);
            require(redo.size()==1&&redo.first().toObject().value("seq")==seq&&redo.first().toObject().value("patch")==patch,"actual redo row");
            auto replayed=reverted;require(Edit::replay(replayed,patch,false)==0&&
                ScopeEvidence::semanticHash(replayed)==ScopeEvidence::semanticHash(ok.document),"actual stored redo delta");
            replayed["revision"]=reverted.value("revision").toInteger()+1;replayed["updatedAt"]=nowISO();
            c.db->transaction([&]{c.db->saveDocument(replayed);c.db->markUndo(seq,false);});
            c.db.reset();Store cold(c.temp.filePath("store"));
            require(cold.get("documents",c.pid)==replayed&&cold.get(receiptSpace,c.job)==ok.receipt&&
                cold.hasSingleActiveAIRoundEdit(c.pid,c.job),"actual cold Store and immutable receipt after undo/redo");
        }
        {
            Case c;auto m=std::make_shared<PP::Monitor>();const auto h=c.hold(m);m->cancelled.store(true);
            require(commit(*c.db,c.pid,c.job,c.cert,c.candidate,h,[]{return true;}).status==Status::Rejected,"cancelled held source");c.zero();c.sources();
        }
        {
            Case c;const auto h=c.hold();
            // Only replace one owned synthetic fixture, same length. Source
            // change either fails native current stamp or is prevented by
            // Windows native held sharing; both must avoid an unauthorized write.
            QFile changed(c.files[1]);const auto original=c.bytes[1];
            if(changed.open(QIODevice::WriteOnly)){
                auto data=original;data[0]='X';require(changed.write(data)==data.size(),"owned test drift");changed.close();
                require(commit(*c.db,c.pid,c.job,c.cert,c.candidate,h,[]{return true;}).status==Status::Rejected,"same-size held source drift");c.zero();
            }else{
#ifdef Q_OS_WIN
                // A held Windows object may reject the competing open.
                require(h.current(c.doc,c.cert),"actual held Windows sharing control");
#else
                require(false,"POSIX drift fixture must perform actual change");
#endif
            }
        }
        std::cout<<"Compound private Store transaction and held-byte controls passed; non-media fixture, no Studio route or AV.\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
