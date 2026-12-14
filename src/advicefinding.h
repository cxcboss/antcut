#pragma once
#include "turnexecutioncontract.h"
#include "core/readevidence.h"
#include <functional>
#include <optional>

// Independent, host-only prospective read-only postprocessor. It cannot
// grant a source observation, a write target, a provider transport or a
// terminal state. A future Studio caller must use the existing sealed read
// scope/current held-source lease and opaque alias decoder. This contract
// accepts the already decoded exact selection plus a small typed finding,
// never provider-authored factual prose or a native executable command.
namespace AdviceFinding {
struct Basis {
    QString publicProject,scratchProject,owner,ownerHash,publicHash,scratchHash,scopeHash,catalogHash;
    qint64 publicRevision=-1,scratchRevision=-1;
    quint64 epoch=0;
    bool operator==(const Basis&)const=default;
};
using Live=std::function<std::optional<Basis>()>;
inline bool exactKeys(const QJsonObject&o,const QSet<QString>&keys){
    if(o.size()!=keys.size())return false;
    for(auto it=o.constBegin();it!=o.constEnd();++it)if(!keys.contains(it.key()))return false;
    return true;
}
inline bool ownerGoal(const QString&prompt){
    const auto turn=TurnExecutionContract::inspect(prompt);
    if(turn.kind!=TurnExecutionContract::Kind::SourceRead)return false;
    const auto clauses=ClauseCertificate::classify(prompt);bool advice=false,color=false;
    if(!clauses.complete)return false;
    for(const auto&span:clauses.spans){
        if(span.act==ClauseCertificate::Act::EditNow)return false;
        if(span.act!=ClauseCertificate::Act::QueryNow)continue;
        const auto text=ClauseCertificate::masked(prompt,span);
        const bool advisory=ClauseCertificate::adviceDelivery(text)||ObservationNeed::reviewPredicate(text);
        advice|=advisory;
        color|=advisory&&ObservationNeed::matches(text,"色调|色彩|配色");
    }
    return advice&&color;
}
class Frozen {
    Basis basis_;Live live_;QJsonObject scope_,catalog_;bool consumed_=false;
    bool current()const{const auto b=live_?live_():std::nullopt;return b&&*b==basis_;}
    static QString tone(const QJsonObject&row){
        const auto literal=row.value("literal").toString();
        static const QRegularExpression text(QStringLiteral(R"(^授权范围内本机抽帧平均色调（[1-9][0-9]*个采样时点）：([^、]{1,8})$)"));
        const auto m=text.match(literal);
        const auto color=m.captured(1);
        return NativeVisualEvidence::knownTone(color)?color:QString();
    }
    bool proof(const QJsonObject&row)const{
        const auto aid=row.value("assetId").toString();const auto ranges=scope_.value("ranges").toObject().value(aid).toArray();
        if(aid.isEmpty()||ranges.isEmpty()||row.value("modality")!="visual_tone"||
            row.value("uncertain")!=false||tone(row).isEmpty())return false;
        const auto start=row.value("startMs").toInteger(-1),end=row.value("endMs").toInteger(-1);
        if(start<0||end<start)return false;
        bool bounded=false;for(auto v:ranges){
            const auto r=v.toObject();const auto a=r.value("startMs").toInteger(-1),b=r.value("endMs").toInteger(-1);
            if(a<0||b<=a)return false;bounded|=a<=start&&end<b;
        }
        int count=0;for(auto v:catalog_.value("proofs").toArray()){
            const auto p=v.toObject();if(p.value("assetId")!=aid)continue;
            if(p.value("sourceRanges")!=ranges||!VisualTextEvidence::actualDigest(p.value("sourceDigest").toString())||
               !VisualTextEvidence::actualDigest(p.value("recordHash").toString())||p.value("ref").toString().isEmpty()||
               p.value("signature").toString().isEmpty())return false;
            ++count;
        }
        int purposes=0;for(auto v:catalog_.value("requirements").toArray()){
            const auto p=v.toObject();if(!p.value("assets").toArray().contains(aid))continue;
            if(!p.value("visualTone").toBool()||p.value("speech").toBool()||p.value("visualText").toBool()||p.value("visualScene").toBool())return false;
            ++purposes;
        }
        return bounded&&count==1&&purposes>=1;
    }
public:
    Frozen()=default;Frozen(const Frozen&)=delete;Frozen&operator=(const Frozen&)=delete;
    Frozen(Frozen&&other) noexcept {*this=std::move(other);}
    Frozen&operator=(Frozen&&other)noexcept{
        if(this==&other)return *this;
        basis_=std::move(other.basis_);live_=std::move(other.live_);
        scope_=std::move(other.scope_);catalog_=std::move(other.catalog_);consumed_=other.consumed_;
        other.consumed_=true;other.scope_={};other.catalog_={};return *this;
    }
    static Frozen freeze(const QString&prompt,const QJsonObject&scope,const QJsonObject&catalog,
                         const Basis&basis,Live live){
        Frozen f;f.basis_=basis;f.live_=std::move(live);
        if(!f.current()||!ownerGoal(prompt)||basis.ownerHash!=ScopeEvidence::promptHash(prompt)||
           basis.publicProject.isEmpty()||basis.scratchProject.isEmpty()||basis.publicProject==basis.scratchProject||
           basis.owner.isEmpty()||basis.publicRevision<0||basis.scratchRevision<0||
           !VisualTextEvidence::actualDigest(basis.publicHash)||!VisualTextEvidence::actualDigest(basis.scratchHash)||
           basis.scopeHash!=ScopeEvidence::snapshotHash(scope)||basis.catalogHash!=ScopeEvidence::snapshotHash(catalog)||
           scope.value("projectId")!=basis.publicProject||scope.value("strict")!=true||
           scope.value("ranges").toObject().size()!=2||catalog.value("version")!=1||
           catalog.value("scopeHash")!=basis.scopeHash||catalog.value("turnId")!=basis.owner||
           catalog.value("projectId")!=basis.scratchProject||catalog.value("revision").toInteger(-1)!=basis.scratchRevision||
           catalog.value("modes").toObject().value("strict")!=true||
           catalog.value("modes").toObject().value("visualTone")!=true)return {};
        QSet<QString> expected,authorized;
        const auto ranges=scope.value("ranges").toObject(),modes=scope.value("assetModes").toObject();
        if(modes.size()!=2||catalog.value("proofs").toArray().size()!=2)return {};
        for(auto it=ranges.constBegin();it!=ranges.constEnd();++it){
            const auto m=modes.value(it.key()).toObject();
            if(it.value().toArray().isEmpty()||m.value("visualTone")!=true||m.value("speech").toBool()||
               m.value("visualText").toBool()||m.value("visualScene").toBool())return {};
            expected.insert(it.key());
        }
        for(auto v:catalog.value("requirements").toArray()){
            const auto r=v.toObject();
            if(r.value("visualTone")!=true||r.value("speech").toBool()||r.value("visualText").toBool()||r.value("visualScene").toBool()||
               !r.value("assets").isArray()||r.value("assets").toArray().isEmpty())return {};
            for(auto a:r.value("assets").toArray()){
                const auto id=a.toString();if(!expected.contains(id))return {};authorized.insert(id);
            }
        }
        if(authorized!=expected)return {};
        f.scope_=scope;f.catalog_=catalog;
        if(!f.current())return {};return f;
    }
    bool ready()const{return !consumed_&&!catalog_.isEmpty()&&current();}
    // The finding is a typed choice only; the selected observations were
    // decoded from one-time aliases by an existing independent read gate.
    // Different measured tones remain separate source-specific sample facts,
    // not an uncertain guess about one common color or whole-video quality.
    QJsonObject evaluate(const QJsonObject&finding,const QJsonObject&decoded){
        if(!ready())return {};consumed_=true;
        if(!exactKeys(finding,{"version","kind"})||finding.value("version")!=1||
           !QStringList{"tone_consistency_trial","retain_sample_palette"}.contains(finding.value("kind").toString())||
           !exactKeys(decoded,{"reply","commands","creativeReadRawCommands","readEvidenceRejected","readOnlyDisposition","readEvidenceSelections"})||
           decoded.value("commands")!=QJsonArray{}||decoded.value("creativeReadRawCommands")!=QJsonArray{}||
           decoded.value("readEvidenceRejected")!=false||decoded.value("readOnlyDisposition")!="answer"||
           decoded.value("readEvidenceSelections").toArray().size()!=2)return {};
        QJsonArray facts;QSet<QString> aids,tones;QStringList lines;int index=0;
        for(auto v:decoded.value("readEvidenceSelections").toArray()){
            const auto choice=v.toObject();if(!exactKeys(choice,{"id","modality","startMs","endMs","literal"}))return {};
            QJsonObject row;for(auto item:catalog_.value("rows").toArray()){
                const auto r=item.toObject();if(r.value("id")!=choice.value("id"))continue;
                if(!row.isEmpty())return {};row=r;
            }
            for(auto k:{"id","modality","startMs","endMs","literal"})if(row.isEmpty()||row.value(k)!=choice.value(k))return {};
            const auto aid=row.value("assetId").toString();if(aids.contains(aid)||!proof(row))return {};
            aids.insert(aid);tones.insert(tone(row));
            const auto label=QStringLiteral("样本 %1").arg(++index);
            facts.append(QJsonObject{{"label",label},{"clock","source_sample"},{"startMs",row.value("startMs")},
                {"endMs",row.value("endMs")},{"literal",row.value("literal")}});
            lines.append(QStringLiteral("%1（原片采样时点 %2–%3 ms）：%4。")
                .arg(label).arg(row.value("startMs").toInteger()).arg(row.value("endMs").toInteger()).arg(tone(row)));
        }
        const auto kind=finding.value("kind").toString();
        if((kind=="tone_consistency_trial"&&tones.size()!=2)||(kind=="retain_sample_palette"&&tones.size()!=1)||!current())return {};
        const auto recommendation=kind=="tone_consistency_trial"?
            QStringLiteral("建议：如果希望整片色调统一，可先分别预览两段的色温和白平衡，再决定是否调整。"):
            QStringLiteral("建议：如果目标是统一色调，可先保留这两处样本当前的色彩关系，并检查其余镜头。");
        lines.append(QStringLiteral("仅指实际抽取的样本，不代表整段或具体物体。"));
        lines.append(recommendation);
        return {{"version",1},{"kind","advice_only"},{"facts",facts},{"recommendation",recommendation},
            {"reply",lines.join("\n")},{"commands",QJsonArray{}},{"requiresTimelineEdit",false}};
    }
};
} // namespace AdviceFinding
