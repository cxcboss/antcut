// Unregistered source-only fixture. Real SQLite transaction/undo checks
// when run, but synthetic observations, no route/worker/media tests.
#define main recognized_creative_pure_fixture_main
#include "recognized_creative_contract_unit.cpp"
#undef main
#include "recognizedcreativehost.h"
namespace H=RecognizedCreativeHost;
int main(){
    try{
        QTemporaryDir fixture;check(fixture.isValid(),"receipt fixture");
        fixtureDirectory=fixture.path();
        for(auto name:{sourceA,sourceB}){
            QFile f(fixtureDirectory+"/"+name);check(f.open(QIODevice::WriteOnly),"fixture source");
            check(f.write("not real media")==14,"fixture bytes");f.close();
        }
        Store db(fixtureDirectory+"/store");
        auto before=doc();db.saveDocument(before);
        const auto frozen=freeze(true);const auto proposal=plan(true);
        const auto selected=frozen.select(proposal);check(bool(selected),"selected");
        auto command=selected.command;command["stepId"]="fixture-step";
        const QString id="fixture-job",pid=before.value("id").toString(),step=id+"/fixture-step";
        const QJsonObject whole{{"version",1}};
        QJsonObject job{{"id",id},{"projectId",pid},{"scope",pid},{"messageId","fixture-owner"},{"index",0},
           {"wantsExport",false},{"commands",QJsonArray{command}},{"providerWholeScopeAtSend",whole},
           {"sourceUnderstandingPlanSeal",sha(u'a')},{H::selectionKey,SourceUnderstandingCatalog::hash(selected.binding)}};
        auto after=before;Edit::apply(after,"assembleVideo",selected.command);after["revision"]=5;
        const QJsonObject native{{"version",1},{"jobId",id},{"projectId",pid},{"index",0},
           {"proofHash",ScopeEvidence::snapshotHash(whole)},{"commandHash",ScopeEvidence::snapshotHash(selected.command)},
           {"beforeHash",ScopeEvidence::snapshotHash(before)},{"afterHash",ScopeEvidence::snapshotHash(after)},
           {"beforeRevision",4},{"afterRevision",5},{"sourceUnderstandingPlanSeal",sha(u'a')}};
        const auto record=H::actualBinding(frozen,proposal,job,step,before,after,native);
        check(!record.isEmpty(),"selection-to-native map");
        auto foreign=job;foreign["projectId"]="foreign";
        check(H::actualBinding(frozen,proposal,foreign,step,before,after,native).isEmpty(),"foreign rejected");
        auto receipt=native;
        check(!H::persistActual(db,job,step,receipt,record),"outside native transaction refused");
        db.transaction([&]{
            db.saveDocument(after);db.record(pid,"AI","fixture",id,Edit::diff(before,after));
            db.markApplied("delta/"+pid+"/"+step);db.markApplied(step);
            check(H::persistActual(db,job,step,receipt,record),"atomic native mapping");
            db.put("wholeStyleWriteReceipts",step,receipt);
        });
        check(H::currentActual(db,job,step,after)==record,"native round verified");
        job["sourceUnderstandingPlanPostProof"]=sha(u'b');
        const auto held=[](){return true;};const auto stale=[](){return false;};
        check(H::semanticReceipt(db,frozen,proposal,job,step,after,reviewNonce,sha(u'c'),reviewResult(false),stale).isEmpty(),
            "lost live lease cannot review");
        const auto semantic=H::semanticReceipt(db,frozen,proposal,job,step,after,reviewNonce,sha(u'c'),reviewResult(true),held);
        check(semantic.value("review").toObject().value("semanticReviewStatus")=="contradicted","contradiction receipt retained");
        check(H::persistSemantic(db,frozen,proposal,job,step,after,reviewNonce,sha(u'c'),reviewResult(true),held),"evidence-only receipt");
        check(db.get("documents",pid)==after,"review no edit");
        check(!H::persistSemantic(db,frozen,proposal,job,step,after,reviewNonce,sha(u'c'),reviewResult(true),held),"no repeat review receipt");
        const auto seq=db.history(pid,1).first().toObject().value("seq").toInteger();
        db.markUndo(seq,true);
        check(H::currentActual(db,job,step,after).isEmpty(),"undone native round invalid");
        check(H::semanticReceipt(db,frozen,proposal,job,step,after,reviewNonce,sha(u'c'),reviewResult(false),held).isEmpty(),
            "undone native round cannot review");
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
