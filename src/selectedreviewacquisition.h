#pragma once
#include "recognizedcreativehost.h"
#include "core/selectedreviewevidence.h"
#include "selectedreviewframeprocess.h"
#include <memory>
#include <QPointer>

// Private selected-source acquisition seam. No Studio registration, provider
// projection, Store mutation, semantic observations or rendered output.
namespace SelectedReviewAcquisition {
namespace H=RecognizedCreativeHost;
namespace E=SelectedReviewEvidence;
namespace P=SelectedReviewFrameProcess;
namespace C=SourceUnderstandingCatalog;
struct Group {
    QString clip,asset,digest,profileHash;
    qint64 begin=-1,end=-1, timeNumerator=0,timeDenominator=0;
    QList<P::Cell> cells;
};
struct Selection {
    QString project,job,owner,step,recordHash,bindingHash,nativeReceiptHash,postProof;
    qint64 revision=-1;
    quint64 epoch=0;
    QList<Group> groups;
    bool valid=false,overBudget=false;
};
// All arguments originate in the running native host, never UI/model data.
// `live` must check the exact owner/project/route/epoch and current held
// original, including the monotonic cancellation token. The caller must
// derive demands locally and independently verify any reused observations.
inline Selection freeze(const Store&db,const QJsonObject&job,const QString&step,
                        const QJsonObject&actual,const QJsonObject&seal,
                        const QJsonObject&held,quint64 epoch,E::Input input){
    Selection out;
    if(!E::enabled()||!epoch||!input.live||!input.live()||db.get("jobs",job.value("id").toString())!=job||
       job.value("status")!="running"||job.value("index")!=1||job.value("wantsExport")!=false||
       !H::K::digest(job.value("sourceUnderstandingPlanPostProof"))||
       job.value("sourceUnderstandingPlanSeal")!=C::hash(seal)||seal.value("heldHash")!=C::hash(held))return out;
    const auto record=H::currentActual(db,job,step,actual);
    if(record.isEmpty())return out;
    const auto binding=record.value("actualBinding").toObject();
    const auto receipt=db.get("wholeStyleWriteReceipts",step);
    if(job.value("sourceUnderstandingPlanPostProof")!=C::hash({{"seal",job.value("sourceUnderstandingPlanSeal")},
        {"after",receipt.value("afterHash")},{"nativeReceipt",C::hash(receipt)},{"sourceBytes",C::hash(held)}}))return {};
    input.actual=actual;input.actualBinding=binding;input.receipt=H::baseReceipt(receipt);
    const auto plan=E::qualify(input);
    if(!plan.valid)return {};
    out.project=job.value("projectId").toString();out.job=job.value("id").toString();out.owner=job.value("messageId").toString();
    out.step=step;out.epoch=epoch;out.revision=actual.value("revision").toInteger(-1);
    out.recordHash=C::hash(record);out.bindingHash=C::hash(binding);out.nativeReceiptHash=C::hash(input.receipt);
    out.postProof=job.value("sourceUnderstandingPlanPostProof").toString();
    out.valid=true;out.overBudget=plan.overBudget;
    if(plan.overBudget)return out;
    const auto sources=seal.value("sources").toObject();
    QHash<QString,qsizetype> index;
    for(auto v:binding.value("selected").toArray()){
        const auto part=v.toObject(),proof=part.value("privateSourceProof").toObject();
        const auto cid=part.value("clipId").toString(),aid=part.value("assetId").toString();
        const auto row=C::assetRow(actual,aid),source=sources.value(aid).toObject(),original=held.value(aid).toObject();
        const auto profile=source.value("profile").toObject();
        const auto digest=row.value("contentId").toString();
        if(!H::K::digest(digest)||source.value("digest")!=digest||original.value("sha256")!=digest||original.value("ok")!=true||
           proof.value("heldHash")!=C::hash(original)||proof.value("profileHash")!=C::hash(profile)||
           proof.value("receiptHash")!=source.value("receipt")||proof.value("videoStream")!=profile.value("videoStream")||
           proof.value("videoTimeBaseNumerator")!=profile.value("videoTimebaseNumerator")||
           proof.value("videoTimeBaseDenominator")!=profile.value("videoTimebaseDenominator"))return {};
        Group group;group.clip=cid;group.asset=aid;group.digest=digest;group.profileHash=C::hash(profile);
        group.begin=part.value("inMs").toInteger(-1);group.end=group.begin+part.value("durationMs").toInteger(-1);
        group.timeNumerator=proof.value("videoTimeBaseNumerator").toInteger(-1);
        group.timeDenominator=proof.value("videoTimeBaseDenominator").toInteger(-1);
        if(group.begin<0||group.end> P::maxClock||group.timeNumerator<=0||group.timeDenominator<=0||index.contains(cid))return {};
        index[cid]=out.groups.size();out.groups.append(group);
    }
    qsizetype total=0;
    for(auto v:plan.requests){
        const auto req=v.toObject();
        if(req.value("kind")!="source_sample")continue; // other modalities remain unfulfilled
        const auto cid=req.value("clip").toString();if(!index.contains(cid))return {};
        auto &g=out.groups[index.value(cid)];const auto cell=req.value("cell").toObject();
        const P::Cell p{cell.value("startMs").toInteger(-1),cell.value("endMs").toInteger(-1),cell.value("targetMs").toInteger(-1)};
        if(req.value("asset")!=g.asset||p.begin<g.begin||p.end>g.end||p.begin>=p.end||p.target<p.begin||p.target>=p.end||
           (!g.cells.isEmpty()&&g.cells.last().end>p.begin))return {};
        g.cells.append(p);++total;
    }
    QList<Group> requested;for(const auto&g:out.groups)if(!g.cells.isEmpty())requested.append(g);
    out.groups=requested;
    if(total>E::maxNewFrames||out.groups.size()>2){out.overBudget=true;out.groups.clear();}
    if(!input.live())return {};
    return out;
}
// Compare native rational clocks exactly, WITHOUT rounding to ms or
// changing their recorded numerator/denominator. Only integer-representable
// ticks in the sealed profile qualify; large/unrepresentable values remain unknown.
inline bool profileClock(const Group&g,const P::Point&p){
    if(!p.exact||p.pts<0||p.numerator<=0||p.denominator<=0||g.timeNumerator<=0||g.timeDenominator<=0)return false;
    constexpr auto cap=std::numeric_limits<qint64>::max();
    if(p.pts>cap/p.numerator||p.pts*p.numerator>cap/g.timeDenominator||p.denominator>cap/g.timeNumerator)return false;
    const auto n=p.pts*p.numerator*g.timeDenominator,d=p.denominator*g.timeNumerator;
    return d>0&&n%d==0;
}
struct Capture {QString clip,asset,sourceDigest;P::Point point;};
// This is a raw source capture, never a semantic frame observation. A
// missing clock-compatible point is explicitly missing; no fabricated image.
inline std::optional<QList<Capture>> receive(const Group&g,const P::Outcome&result){
    if(result.status!=P::Status::Ready||result.points.size()!=g.cells.size())return {};
    QList<Capture> out;
    for(qsizetype i=0;i<g.cells.size();++i){
        auto p=result.points.at(i);const auto c=g.cells.at(i);
        if(p.cell.begin!=c.begin||p.cell.end!=c.end||p.cell.target!=c.target)return {};
        if(!profileClock(g,p)){p=P::Point{};p.cell=c;}
        out.append({g.clip,g.asset,g.digest,std::move(p)});
    }
    return out;
}
// Callbacks must hold staged file and attested helper/decoder bytes, prove
// physical offline isolation, check complete original/staged/helper bytes
// before+after and recompute the current receipt/route/epoch. This seam does
// not provide those proofs or start a product route yet. It intentionally
// leaves the old reviewer untouched until actual qualification completes.
class BatchGate {
    Selection s_;
    QElapsedTimer clock_;
    int deadlineMs_;
    struct State {
        qsizetype next=0;bool busy=false,retired=false;QList<Capture> captures;
        QPointer<QObject> parent;
        QPointer<P::Session> session;
        void retire(){retired=true;busy=false;captures.clear();}
    };
    std::shared_ptr<State> state_=std::make_shared<State>();
public:
    explicit BatchGate(Selection selection,int deadlineMs):s_(std::move(selection)),deadlineMs_(qMin(deadlineMs,P::hardMs)){clock_.start();}
    BatchGate(const BatchGate&)=delete;BatchGate&operator=(const BatchGate&)=delete;
    // Future Studio must own exactly one gate per native step plus
    // generation; copying a Selection or constructing another gate is NOT
    // a new lease. This isolated class cannot establish host uniqueness.
    ~BatchGate(){retire();}
    void retire(){
        auto state=state_;state->retire();
        if(state->session)state->session->cancel();
    }
    bool retired()const{return state_->retired;}
    // A successful intermediate completion exposes no raw prefix. The host
    // can only consume the aggregate after all selected batches complete.
    using Done=std::function<void(P::Status,bool,QList<Capture>)>;
    P::Session *startBatch(QObject*parent,
                              const P::Config&config,const P::Lease&lease,
                              P::Current current,P::FastLive fast,const std::function<bool()>&offlineAttested,
                              Done done){
    const auto& s=s_;const auto index=state_->next;
    if(state_->retired||state_->busy||index>=s.groups.size())return nullptr;
    qsizetype total=0;for(const auto&g:s.groups)total+=g.cells.size();
    if(s.groups.size()>2||total>E::maxNewFrames){retire();return nullptr;}
    if(!parent||(state_->parent&&state_->parent!=parent)||deadlineMs_<=0||clock_.elapsed()>=deadlineMs_||!E::enabled()||!s.valid||s.overBudget||
       !offlineAttested||!offlineAttested()||!current||!fast||!fast()||!done){retire();return nullptr;}
    const auto&g=s.groups.at(index);
    const P::Batch batch{lease.stagedPath,g.begin,g.end,g.cells};
    const auto req=P::request(batch);
    if(req.isEmpty()||lease.project!=s.project||lease.job!=s.job||lease.owner!=s.owner||lease.step!=s.step||
       lease.epoch!=s.epoch||lease.revision!=s.revision||lease.actualBindingHash!=s.bindingHash||
       lease.nativeReceiptHash!=s.nativeReceiptHash||lease.sourceDigest!=g.digest||lease.stagedDigest!=g.digest||
       lease.profileHash!=g.profileHash||lease.requestHash!=P::sha(QJsonDocument(req).toJson(QJsonDocument::Compact)))return nullptr;
    // Session validates the complete independently reconstructed lease at
    // launch and completion. Offline capability is also monotonic live.
    auto guard=[state=state_,fast=std::move(fast),offlineAttested]{return !state->retired&&fast()&&offlineAttested();};
    auto bounded=config;bounded.remainingMs=qMin(config.remainingMs,int(deadlineMs_-clock_.elapsed()));
    if(bounded.remainingMs<=0){retire();return nullptr;}
    const auto state=state_;
    if(!state->parent){
        state->parent=parent;
        QObject::connect(parent,&QObject::destroyed,[weak=std::weak_ptr<State>(state)]{if(auto held=weak.lock())held->retire();});
    }
    state->busy=true;++state->next;
    const auto issued=state->next;const auto last=issued==s.groups.size();
    auto *session=new P::Session(parent,batch,bounded,lease,std::move(current),std::move(guard),
        [state,g,last,done=std::move(done)](P::Outcome result) mutable {
            if(state->retired)return;
            state->busy=false;state->session=nullptr;
            auto received=receive(g,result);
            if(!received){state->retire();
                done(result.status==P::Status::Ready?P::Status::InvalidResponse:result.status,true,{});return;}
            state->captures.append(*received);
            if(last){auto captured=std::move(state->captures);state->retire();done(P::Status::Ready,true,std::move(captured));}
            else done(P::Status::Ready,false,{});
        });
    state->session=session;
    QObject::connect(session,&QObject::destroyed,[weak=std::weak_ptr<State>(state),issued]{
        if(auto held=weak.lock();held&&held->busy&&held->next==issued)held->retire();
    });
    return session;
    }
};
}
