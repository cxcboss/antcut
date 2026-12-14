// Source-only synthetic Store/selection fixture. Not an actual helper/media
// qualification and deliberately unregistered until independent review.
#define main recognized_creative_pure_fixture_main
#include "recognized_creative_contract_unit.cpp"
#undef main
#include "selectedreviewacquisition.h"
namespace A=SelectedReviewAcquisition;
namespace H=RecognizedCreativeHost;
int main(){
    try{
        QTemporaryDir fixture;check(fixture.isValid(),"receipt fixture");fixtureDirectory=fixture.path();
        for(auto name:{sourceA,sourceB}){QFile f(fixtureDirectory+"/"+name);
            check(f.open(QIODevice::WriteOnly)&&f.write("synthetic only")==14,"fixture file");}
        const QJsonObject profile{{"videoStream",0},{"videoTimebaseNumerator",1},{"videoTimebaseDenominator",1000}};
        QJsonObject bindings,held,proofs;
        for(const auto&aid:{sourceA,sourceB}){
            const auto digest=aid==sourceA?sha(u'a'):sha(u'b');
            const QJsonObject original{{"sha256",digest},{"ok",true}};
            auto proof=sourceProof();proof["heldHash"]=A::C::hash(original);proof["profileHash"]=A::C::hash(profile);
            held[aid]=original;proofs[aid]=proof;
            bindings[aid]=QJsonObject{{"digest",digest},{"profile",profile},{"receipt",proof.value("receiptHash")}};
        }
        const QJsonObject seal{{"sources",bindings},{"heldHash",A::C::hash(held)}};
        Store db(fixtureDirectory+"/store");auto before=doc();db.saveDocument(before);
        const auto frozen=freeze(true,spec(),projection(),proofs);const auto proposal=plan(true);
        const auto selected=frozen.select(proposal);check(bool(selected),"selected");
        auto command=selected.command;command["stepId"]="fixture-step";
        const QString id="fixture-job",pid=before.value("id").toString(),step=id+"/fixture-step";
        const QJsonObject whole{{"version",1}};
        QJsonObject job{{"id",id},{"projectId",pid},{"scope",pid},{"messageId","fixture-owner"},{"index",0},
            {"status","running"},{"wantsExport",false},{"commands",QJsonArray{command}},{"providerWholeScopeAtSend",whole},
            {"sourceUnderstandingPlanSeal",A::C::hash(seal)},{H::selectionKey,A::C::hash(selected.binding)}};
        auto after=before;Edit::apply(after,"assembleVideo",selected.command);after["revision"]=5;
        QJsonObject receipt{{"version",1},{"jobId",id},{"projectId",pid},{"index",0},
            {"proofHash",ScopeEvidence::snapshotHash(whole)},{"commandHash",ScopeEvidence::snapshotHash(selected.command)},
            {"beforeHash",ScopeEvidence::snapshotHash(before)},{"afterHash",ScopeEvidence::snapshotHash(after)},
            {"beforeRevision",4},{"afterRevision",5},{"sourceUnderstandingPlanSeal",A::C::hash(seal)}};
        const auto record=H::actualBinding(frozen,proposal,job,step,before,after,receipt);
        check(!record.isEmpty(),"actual mapping");
        db.transaction([&]{db.saveDocument(after);db.record(pid,"AI","fixture",id,Edit::diff(before,after));
            db.markApplied("delta/"+pid+"/"+step);db.markApplied(step);
            check(H::persistActual(db,job,step,receipt,record),"atomic native mapping");db.put("wholeStyleWriteReceipts",step,receipt);});
        job["index"]=1;job["sourceUnderstandingPlanPostProof"]=A::C::hash({{"seal",job.value("sourceUnderstandingPlanSeal")},
            {"after",receipt.value("afterHash")},{"nativeReceipt",A::C::hash(receipt)},{"sourceBytes",A::C::hash(held)}});
        db.put("jobs",id,job);
        bool live=true;A::E::Input in;in.live=[&]{return live;};
        in.verifiedPoint=[](const QString&,const QJsonObject&){return false;};in.verifiedInterval=in.verifiedPoint;
        for(const auto&v:after.value("clips").toArray())in.demands[v.toObject().value("id").toString()]={A::E::Visual::Temporal};
        qunsetenv(A::E::flag);check(!A::freeze(db,job,step,after,seal,held,1,in).valid,"default off");
        qputenv(A::E::flag,"1");const auto s=A::freeze(db,job,step,after,seal,held,1,in);
        check(s.valid&&!s.overBudget&&s.groups.size()==2&&s.groups.first().cells.size()==3,"actual selected interval bounded groups");
        auto bad=job;bad["sourceUnderstandingPlanPostProof"]=sha(u'f');check(!A::freeze(db,bad,step,after,seal,held,1,in).valid,"not persisted job");
        auto g=s.groups.first();auto cell=g.cells.first();A::P::Point p;p.exact=true;p.cell=cell;p.sampleMs=cell.target;p.pts=cell.target;
        p.numerator=1;p.denominator=1000;check(A::profileClock(g,p),"exact clock compatible");
        p.denominator=3000;p.pts=1;check(!A::profileClock(g,p),"nonrepresentable native rational clock");
        A::P::Outcome result{A::P::Status::Ready,{}};for(auto c:g.cells){A::P::Point miss;miss.cell=c;result.points.append(miss);}
        const auto capture=A::receive(g,result);check(capture&&capture->size()==3&&!capture->first().point.exact,"honest missing points");
        live=false;check(!A::freeze(db,job,step,after,seal,held,1,in).valid,"cancelled cannot acquire");live=true;
        const auto seq=db.history(pid,1).first().toObject().value("seq").toInteger();db.markUndo(seq,true);
        check(!A::freeze(db,job,step,after,seal,held,1,in).valid,"undone round denied");
        check(db.get(H::reviewSpace,step).isEmpty()&&db.get("documents",pid)==after,"no reviewer or timeline mutation");
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
