#include "rolecompositioncommit.h"
#include "rolecompositionheld.h"
#include <QTemporaryDir>
#include <QFile>
#include <QCoreApplication>
#include <iostream>
#include <stdexcept>
namespace R=RoleCompositionPlan;namespace P=RoleCompositionPrep;namespace C=RoleCompositionCommit;
void need(bool b,const char*m){if(!b)throw std::runtime_error(m);}
QString d(char c){return QString(64,QChar(c));}
QString sha(const QByteArray&bytes){return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());}
QByteArray read(const QJsonObject&r){QFile f(r.value("path").toString());if(!f.open(QIODevice::ReadOnly))return {};return f.readAll();}
int main(int argc,char**argv){
 QCoreApplication app(argc,argv);
 try{
    // Independent fixture-specific typed input: these are disposable media
    // metadata files plus a real authored SRT. NO actual decoder or recognition
    // claim; real Studio/producer/render tests are required separately.
    QTemporaryDir dir;need(dir.isValid(),"temporary fixture");
    QJsonArray assets;QJsonObject proofs;
    const QByteArray authored="1\n00:00:00,425 --> 00:00:01,300\nFirst line\n\n2\n00:00:03,100 --> 00:00:04,250\n第二句\n\n";
    auto asset=[&](QString id,QString name,QString kind,qint64 length,int fps,const QByteArray&bytes,char receipt){
        const auto path=dir.filePath(name);QFile f(path);need(f.open(QIODevice::WriteOnly)&&f.write(bytes)==bytes.size(),"source bytes");f.close();
        const auto canonical=QFileInfo(path).canonicalFilePath();
        QJsonObject row{{"id",id},{"kind",kind},{"path",canonical},{"durationMs",length},{"fps",fps},{"imported",true},
            {"contentId",sha(bytes)},{"size",qint64(bytes.size())},{"contentSignature",analysisFileSignature(canonical)}};
        assets.append(row);proofs[id]=R::sourceRow(row,kind,d(receipt));
    };
    asset("cliff","cliff.mp4","video",9400,24,"untouched clip A",'1');
    asset("river","river.mp4","video",8000,60,"untouched clip B",'2');
    asset("comment","comment.wav","audio",7200,0,"untouched independent audio",'3');
    asset("text","original.srt","subtitle",0,0,authored,'4');
    asset("unused","outside.mp4","video",9000,120,"unselected source",'5');
    const auto untouched=assets.at(4).toObject();proofs.remove("unused");
    QJsonObject doc{{"id","project"},{"revision",4},{"width",1080},{"height",1920},{"fps",24},
        {"fpsAutomatic",true},{"formatManual",false},{"clips",QJsonArray{}},{"assets",assets}};
    const QString ownerText="Assemble the selected cliff and river extracts with a separately placed voice and exact authored captions.";
    QJsonObject grant{{"version",2},{"project","project"},{"owner","turn"},{"job","job"},{"epoch","5"},{"revision",4},
        {"beforeHash",ScopeEvidence::snapshotHash(doc)},{"ownerHash",ScopeEvidence::promptHash(ownerText)},{"queue",d('b')},{"queueGeneration",9},{"routeHash",d('c')},
        {"sources",proofs},{"pictures",QJsonArray{QJsonObject{{"assetId","cliff"},{"timelineStartMs",0},{"sourceInMs",1250},{"durationMs",3100}},
            QJsonObject{{"assetId","river"},{"timelineStartMs",3100},{"sourceInMs",2300},{"durationMs",2700}}}},
        {"audio",QJsonArray{QJsonObject{{"assetId","comment"},{"purpose","voice"},{"track","voice"},{"timelineStartMs",650},{"sourceInMs",1000},{"durationMs",4850},{"gain",.4}}}},
        {"captions",QJsonArray{QJsonObject{{"assetId","text"},{"timelineOffsetMs",800},{"firstCueMs",425},{"maxCueEndMs",4250},{"cueCount",2},{"preserveAll",true}}}},
        {"canvas",QJsonObject{{"width",1440},{"height",1080},{"fps",24},{"resizeDimensions",true},{"fixFPS",false}}},
        {"totalMs",5800},{"protections",QJsonObject{{"preserveSourceAudio",true},{"noGenerated",true},{"noMusic",true},{"noExport",true}}}};
    need(bool(R::validate(doc,grant)),"typed schedule fixture");
    // Actual full held-object SHA and exact original text bytes on selected
    // paths; no producer claim. Only this disposable fixture is touched.
    auto monitor=std::make_shared<ProposalSourceProof::Monitor>();
    auto held=RoleCompositionHold::Sources::prepare(doc,grant,monitor);
    need(bool(held)&&held->current(doc,grant),"actual selected held source objects");
    qint64 expectedBytes=0;
    for(auto v:assets){const auto row=v.toObject();const auto id=row.value("id").toString();
        if(proofs.contains(id)){expectedBytes+=row.value("size").toInteger();need(held->bound(row,proofs.value(id).toObject()),"exact physical source proof");}
    }
    need(monitor->bytesRead.load()==expectedBytes&&held->authoredBytes(assets.at(3).toObject())==authored&&
         held->authoredBytes(untouched).isEmpty(),"only selected bytes hashed and exact held SRT preserved");
    monitor->cancelled.store(true);need(!held->current(doc,grant)&&held->authoredBytes(assets.at(3).toObject()).isEmpty(),"cancelled held proof revoked");
    held.reset();
    bool live=true,validReceipt=true;QSet<QString> seen;int cueReads=0;
    const P::Hooks hooks{[&](const auto&g,const auto&v){return live&&g==grant&&v==doc;},
        [&](const auto&row,const auto&p){const auto id=row.value("id").toString();seen.insert(id);
            return validReceipt&&proofs.contains(id)&&proofs.value(id)==p&&sha(read(row))==p.value("contentId").toString();},
        [&](const auto&row){++cueReads;return read(row);}};
    auto ok=P::prepare(doc,grant,hooks);
    need(bool(ok),qPrintable(ok.error));need(cueReads==1&&seen.size()==4&&!seen.contains("unused"),"only authorized sources qualified");
    need(ok.shadow.value("assets")==assets&&read(untouched)=="unselected source","asset and source preservation");
    need(ok.shadow.value("width")==1440&&ok.shadow.value("height")==1080&&ok.shadow.value("fps")==60&&
         ok.shadow.value("fpsAutomatic")==true&&ok.shadow.value("formatManual")==true,"dimension-only keeps native selected source FPS policy");
    auto clips=ok.shadow.value("clips").toArray();need(clips.size()==5&&Edit::filmEnd(ok.shadow)==5800,"exact output length");
    need(clips.at(0).toObject().value("inMs")==1250&&clips.at(1).toObject().value("startMs")==3100,"ordered media source and timeline clocks");
    const auto voice=clips.at(2).toObject();need(voice.value("track")=="voice"&&voice.value("startMs")==650&&
         voice.value("inMs")==1000&&voice.value("durationMs")==4850&&voice.value("volume")==.4,"independent audio placement/gain");
    const auto c1=clips.at(3).toObject(),c2=clips.at(4).toObject();
    need(c1.value("text")=="First line"&&c1.value("startMs")==1225&&c1.value("durationMs")==875&&
         c2.value("text")==QString::fromUtf8("第二句")&&c2.value("startMs")==3900&&c2.value("durationMs")==1150,"exact authored cue offset/literal");
    need(ok.authoredAssociations.size()==2&&ok.authoredAssociations.value(c1.value("id").toString()).toObject().value("sourceStartMs")==425,
         "source provenance does not masquerade as timeline time");
    live=false;need(!P::prepare(doc,grant,hooks),"withdrawn owner cannot prepare");live=true;
    validReceipt=false;need(!P::prepare(doc,grant,hooks),"stale producer cannot prepare");validReceipt=true;
    auto caption=assets.at(3).toObject();QFile f(caption.value("path").toString());
    need(f.open(QIODevice::WriteOnly|QIODevice::Truncate)&&f.write(authored+"\n")==authored.size()+1,"modify exact disposable source");f.close();
    need(!P::prepare(doc,grant,hooks),"actual changed source bytes refuse");
    need(doc.value("clips").toArray().isEmpty(),"pure shadow never mutates before document");
    need(f.open(QIODevice::WriteOnly|QIODevice::Truncate)&&f.write(authored)==authored.size(),"restore own temporary test original");f.close();
    // Actual SQLite native transaction with controlled fixture authorities.
    // No live Studio/source recognizer claim, all media are fixture bytes.
    Store db(dir.filePath("store"));db.saveDocument(doc);
    db.put("chat/project","turn",{{"id","turn"},{"role","user"},{"text",ownerText},{C::grantKey,grant}});
    db.put("jobs","job",{{"id","job"},{"projectId","project"},{"scope","project"},{"messageId","turn"},
        {"prompt",ownerText},{"stage","role_composition_prepare"},{"status","running"},{C::grantKey,grant}});
    bool inject=true,reached=false;
    C::Hooks commitHooks{[&](){
        if(inject&&db.writeTransactionActive()&&!db.get(C::receiptSpace,"job").isEmpty()){reached=true;return false;}return live;},
        hooks.ownerCurrent,hooks.sourceCurrent,[&](const auto&v){
            if(v.value("assets")!=assets)return false;
            for(auto a:assets){const auto row=a.toObject();const auto id=row.value("id").toString();
                if(proofs.contains(id)&&sha(read(row))!=proofs.value(id).toObject().value("contentId").toString())return false;}
            return true;
        },hooks.heldTextBytes,d('a')};
    const auto rolled=C::commit(db,grant,commitHooks);
    need(reached&&rolled.status==C::Status::Rejected&&db.get("documents","project")==doc&&
        db.get(C::receiptSpace,"job").isEmpty()&&!db.applied(C::appliedKey("job"))&&!db.hasRoundEdits("project","job"),"real native after-write rollback");
    inject=false;
    const auto committed=C::commit(db,grant,commitHooks);
    need(committed.status==C::Status::Committed&&committed.document.value("revision")==5&&
        db.get("documents","project")==committed.document&&db.hasSingleActiveAIRoundEdit("project","job")&&
        db.get(C::receiptSpace,"job")==committed.receipt&&db.applied(C::appliedKey("job")),"real single native Store round");
    need(C::commit(db,grant,commitHooks).status==C::Status::Rejected,"no repeated native grant");
    const auto undo=db.undoEntries("project",false,true);need(undo.size()==1,"one native history entry");
    auto reverse=committed.document;const auto entry=undo.first().toObject();
    need(Edit::replay(reverse,entry.value("patch").toArray(),true)==0&&
        ScopeEvidence::semanticHash(reverse)==ScopeEvidence::semanticHash(doc),"native undo diff exact");
    reverse["revision"]=6;reverse["updatedAt"]=nowISO();
    db.transaction([&]{db.saveDocument(reverse);db.markUndo(entry.value("seq").toInteger(),true);});
    {Store cold(dir.filePath("store"),Store::Access::ReadOnly);need(cold.get("documents","project")==reverse,"cold actual undone doc");}
    const auto redo=db.undoEntries("project",true,true);need(redo.size()==1,"one native redo entry");
    auto restored=reverse;need(Edit::replay(restored,redo.first().toObject().value("patch").toArray(),false)==0&&
        ScopeEvidence::semanticHash(restored)==ScopeEvidence::semanticHash(committed.document),"native redo row identity exact");
    restored["revision"]=7;restored["updatedAt"]=nowISO();
    db.transaction([&]{db.saveDocument(restored);db.markUndo(entry.value("seq").toInteger(),false);});
    {Store cold(dir.filePath("store"),Store::Access::ReadOnly);need(cold.get("documents","project")==restored&&
        cold.get(C::receiptSpace,"job")==committed.receipt,"cold actual redo and receipt");}
    need(read(untouched)=="unselected source"&&read(caption)==authored,"original source bytes untouched by native edit");
    std::cout<<"native shadow fixture verifies independently held exact source bytes and authorized row structure; no real recognition/render claimed\n";
    return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
