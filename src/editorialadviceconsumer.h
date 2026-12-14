#pragma once
#include "advicefinding.h"

// Read-only terminal candidate renderer. The existing source-read host owns
// rebuild of the catalog, exact alias decoding, post-provider byte rehash,
// cancellation and publishing. This component does not invoke a provider or
// authorize edits, even when a suggestion describes a possible edit.
namespace EditorialAdvice {
inline bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_EDITORIAL_ADVICE_ENABLE")==1;}
inline bool ownerGoal(const QString&prompt){
    if(TurnExecutionContract::inspect(prompt).kind!=TurnExecutionContract::Kind::SourceRead)return false;
    const auto turn=ClauseCertificate::classify(prompt);
    if(!turn.complete)return false;
    bool advisory=false;
    for(const auto&s:turn.spans){
        if(s.act==ClauseCertificate::Act::EditNow)return false;
        if(s.act!=ClauseCertificate::Act::QueryNow)continue;
        const auto t=ClauseCertificate::masked(prompt,s);
        const bool here=ClauseCertificate::adviceDelivery(t)||ObservationNeed::reviewPredicate(t);
        if(!here)return false; // a distinct factual question retains strict answer
        advisory=true;
    }
    return advisory;
}
inline bool eligibleScope(const QJsonObject&scope){
    if(scope.value("strict")!=true||scope.value("ranges").toObject().isEmpty())return false;
    const auto modes=scope.value("modes").toObject();
    if(modes.value("exactFact").toBool()||modes.value("captionCompare").toBool()||
       !modes.value("literalQuery").toString().isEmpty())return false;
    const auto needs=scope.value("requirements").toArray();
    if(needs.isEmpty())return false;
    for(auto v:needs){
        const auto need=v.toObject();
        if(need.value("speech").toBool()||need.value("visualText").toBool()||need.value("captionCompare").toBool()||
           need.value("exactFact").toBool()||!need.value("literalQuery").toString().isEmpty()||
           !(need.value("visualScene").toBool()||need.value("visualTone").toBool()))return false;
    }
    return true;
}
struct Sample {
    QString id,asset,modality,tone;
    qint64 start=-1,end=-1;
    bool uncertain=true;
    qint64 timelineStart=-1,timelineEnd=-1;
};
inline QString measuredSceneTone(const QString&literal){
    // Do not expose OCR, local classification/description, or raw audio.
    const auto prefix=QStringLiteral("本机抽帧平均色调：");
    if(!literal.startsWith(prefix))return {};
    const auto tone=literal.mid(prefix.size()).section(QStringLiteral("；"),0,0);
    return NativeVisualEvidence::knownTone(tone)?tone:QString{};
}
inline Sample sample(const QJsonObject&row,const QJsonObject&scope,const QJsonObject&catalog){
    Sample s;
    const auto modality=row.value("modality").toString(),asset=row.value("assetId").toString();
    // Speech transcription is deliberately excluded: a review is not an
    // affirmative grant to quote it. No generic audio metric is currently
    // represented in this strict catalog; do not invent one.
    if(modality!="visual_scene"&&modality!="visual_tone")return {};
    const auto ranges=scope.value("ranges").toObject().value(asset).toArray();
    const auto start=row.value("startMs").toInteger(-1),end=row.value("endMs").toInteger(-1);
    if(asset.isEmpty()||ranges.isEmpty()||start<0||end<start||!row.value("uncertain").isBool())return {};
    const auto mode=scope.value("assetModes").toObject().value(asset).toObject();
    const auto purpose=modality=="visual_scene"?"visualScene":"visualTone";
    if(mode.value(purpose)!=true)return {};
    bool bounded=false;
    for(auto v:ranges){
        const auto r=v.toObject();const auto a=r.value("startMs").toInteger(-1),b=r.value("endMs").toInteger(-1);
        if(a<0||b<=a)return {};
        bounded|=a<=start&&end<b;
    }
    int count=0;
    for(auto v:catalog.value("proofs").toArray()){
        const auto p=v.toObject();if(p.value("assetId")!=asset)continue;
        if(p.value("sourceRanges")!=ranges||!VisualTextEvidence::actualDigest(p.value("sourceDigest").toString())||
           !VisualTextEvidence::actualDigest(p.value("recordHash").toString())||p.value("ref").toString().isEmpty()||
           p.value("signature").toString().isEmpty())return {};
        ++count;
    }
    bool authorized=false;
    for(auto v:catalog.value("requirements").toArray()){
        const auto p=v.toObject();
        authorized|=p.value("assets").toArray().contains(asset)&&p.value(purpose)==true;
    }
    QString tone;
    const auto literal=row.value("literal").toString();
    if(modality=="visual_scene"){
        if(start!=end)return {};
        tone=measuredSceneTone(literal);
    }else{
        static const QRegularExpression pattern(QStringLiteral(R"(^授权范围内本机抽帧平均色调（[1-9][0-9]*个采样时点）：([^、]{1,8})$)"));
        const auto m=pattern.match(literal);
        if(m.hasMatch()&&NativeVisualEvidence::knownTone(m.captured(1)))tone=m.captured(1);
    }
    if(!bounded||count!=1||!authorized||tone.isEmpty())return {};
    s={row.value("id").toString(),asset,modality,tone,start,end,row.value("uncertain").toBool()};
    // Report only a uniquely mapped placed timeline position. A reused
    // source can occupy several windows; never guess which occurrence.
    int matches=0;
    for(auto v:scope.value("timelineWindows").toArray()){
        const auto w=v.toObject();
        if(w.value("assetId")!=asset||!scope.value("timelineRows").toArray().contains(w.value("clipId")))continue;
        const auto in=w.value("sourceIn").toInteger(-1),span=w.value("sourceSpan").toInteger(-1),
             at=w.value("startMs").toInteger(-1),duration=w.value("durationMs").toInteger(-1);
        const auto rate=w.value("speed").toDouble();
        if(in<0||span<=0||at<0||duration<=0||!std::isfinite(rate)||rate<=0||rate>10||
           start<in||end<in||end-in>=span||duration>std::numeric_limits<qint32>::max()||
           at>std::numeric_limits<qint32>::max()-duration)continue;
        const auto x=double(start-in)/rate,y=double(end-in)/rate;
        if(!std::isfinite(x)||!std::isfinite(y)||x<0||y<0||y>=duration)continue;
        s.timelineStart=at+qBound(qint64(0),qRound64(x),duration);
        s.timelineEnd=at+qBound(qint64(0),qRound64(y),duration);
        ++matches;
    }
    if(matches!=1)s.timelineStart=s.timelineEnd=-1;
    return s;
}
// Candidate is exactly a typed category and observation IDs selected by the
// independent alias decoder (decoded native row IDs never re-egress). Use no
// user/model authored prose in this renderer. Return empty on any violation;
// caller must distinguish rejected candidate from verified ordinary answer.
inline QJsonObject renderCandidate(const QString&prompt,const QJsonObject&scope,const QJsonObject&catalog,
                            const QJsonObject&decoded,const QJsonObject&candidate){
    if(!ownerGoal(prompt)||!eligibleScope(scope)||catalog.value("version")!=1||
       catalog.value("scopeHash")!=ScopeEvidence::snapshotHash(scope)||
       catalog.value("modes")!=scope.value("modes")||catalog.value("requirements")!=scope.value("requirements")||
       !AdviceFinding::exactKeys(candidate,{"version","kind","observations"})||candidate.value("version")!=1||
       !candidate.value("observations").isArray()||
       !AdviceFinding::exactKeys(decoded,{"reply","commands","creativeReadRawCommands","readEvidenceRejected","readOnlyDisposition","readEvidenceSelections"})||
       decoded.value("commands")!=QJsonArray{}||decoded.value("creativeReadRawCommands")!=QJsonArray{}||
       decoded.value("readEvidenceRejected")!=false||decoded.value("readOnlyDisposition")!="answer")return {};
    const auto selections=decoded.value("readEvidenceSelections").toArray(),ids=candidate.value("observations").toArray();
    if(selections.isEmpty()||selections.size()>2||ids.size()!=selections.size())return {};
    QSet<QString> seen;QList<Sample> samples;QSet<QString> tones;
    for(auto v:selections){
        const auto selected=v.toObject();
        const auto id=selected.value("id").toString();
        if(id.isEmpty()||seen.contains(id)||!ids.contains(id)||!AdviceFinding::exactKeys(selected,{"id","modality","startMs","endMs","literal"}))return {};
        QJsonObject actual;
        for(auto row:catalog.value("rows").toArray()){
            if(row.toObject().value("id")!=id)continue;
            if(!actual.isEmpty())return {};actual=row.toObject();
        }
        for(auto k:{"id","modality","startMs","endMs","literal"})if(actual.isEmpty()||actual.value(k)!=selected.value(k))return {};
        const auto s=sample(actual,scope,catalog);
        if(s.id.isEmpty())return {};
        samples.append(s);seen.insert(id);tones.insert(s.tone);
    }
    const auto kind=candidate.value("kind").toString();
    QString suggestion;
    if(kind=="palette_consistency_trial"&&tones.size()>1)
        suggestion=QStringLiteral("如果想让镜头衔接更统一，可以先预览相邻镜头的色温和白平衡，再比较保留反差与统一色调的效果。");
    else if(kind=="palette_contrast_trial"&&tones.size()>1)
        suggestion=QStringLiteral("如果想突出段落变化，可以先保留样本之间的色彩反差，比较它是否有助于区分场景。");
    else if(kind=="palette_preserve_trial"&&tones.size()==1)
        suggestion=QStringLiteral("如果想保留目前的色彩氛围，可以先以这些样本作为参考，再检查其余镜头是否需要调整。");
    else if(kind=="visual_continuity_review")
        suggestion=QStringLiteral("如果想改善画面衔接，可以先按现有顺序预览相邻镜头，对照主体位置、方向和色彩变化；只有看见跳变时才考虑调整。");
    else return {};
    QStringList lines;
    int n=0;
    for(const auto&s:samples){
        const auto time=s.timelineStart>=0?
            QStringLiteral("时间线采样位置 %1–%2 ms").arg(s.timelineStart).arg(s.timelineEnd):
            QStringLiteral("原片采样时点 %1–%2 ms").arg(s.start).arg(s.end);
        lines.append(QStringLiteral("样本 %1（%2）平均色调：%3。").arg(++n).arg(time,s.tone));
    }
    lines.append(QStringLiteral("仅依据已核对的抽帧样本，未确认完整镜头内容或整片效果。"));
    lines.append(QStringLiteral("建议：")+suggestion);
    return {{"reply",lines.join("\n")},{"needsInput",false},{"hostVerified",true},{"advisoryOnly",true},
        {"coverage","partial_sample"},{"commands",QJsonArray{}},{"requiresTimelineEdit",false}};
}
// This is a second independent live binding, in addition to the caller's
// actual source-byte proof and catalog reconstitution. It cannot supply
// either source validity or authority. Consume exactly once.
class Frozen {
    AdviceFinding::Basis basis_; AdviceFinding::Live live_;
    QString prompt_; QJsonObject scope_,catalog_; bool consumed_=false;
    bool current()const{const auto b=live_?live_():std::nullopt;return b&&*b==basis_;}
public:
    Frozen()=default; Frozen(const Frozen&)=delete; Frozen&operator=(const Frozen&)=delete;
    Frozen(Frozen&&o)noexcept{*this=std::move(o);}
    Frozen&operator=(Frozen&&o)noexcept{
        if(this==&o)return *this;
        basis_=std::move(o.basis_);live_=std::move(o.live_);prompt_=std::move(o.prompt_);
        scope_=std::move(o.scope_);catalog_=std::move(o.catalog_);consumed_=o.consumed_;o.consumed_=true;return *this;
    }
    static Frozen freeze(const QString&prompt,const QJsonObject&scope,const QJsonObject&catalog,
                         const AdviceFinding::Basis&basis,AdviceFinding::Live live){
        Frozen f;f.basis_=basis;f.live_=std::move(live);
        if(!f.current()||!ownerGoal(prompt)||!eligibleScope(scope)||basis.ownerHash!=ScopeEvidence::promptHash(prompt)||
           basis.publicProject.isEmpty()||basis.scratchProject.isEmpty()||basis.publicProject==basis.scratchProject||
           basis.owner.isEmpty()||basis.publicRevision<0||basis.scratchRevision<0||
           !VisualTextEvidence::actualDigest(basis.publicHash)||!VisualTextEvidence::actualDigest(basis.scratchHash)||
           basis.scopeHash!=ScopeEvidence::snapshotHash(scope)||basis.catalogHash!=ScopeEvidence::snapshotHash(catalog)||
           scope.value("projectId")!=basis.publicProject||scope.value("strict")!=true||
           scope.value("ranges").toObject().isEmpty()||catalog.value("version")!=1||
           catalog.value("scopeHash")!=basis.scopeHash||catalog.value("turnId")!=basis.owner||
           catalog.value("projectId")!=basis.scratchProject||catalog.value("revision").toInteger(-1)!=basis.scratchRevision||
           catalog.value("modes").toObject().value("strict")!=true)return {};
        const auto ranges=scope.value("ranges").toObject();
        QSet<QString> verified;
        for(auto value:catalog.value("proofs").toArray()){
            const auto proof=value.toObject();const auto aid=proof.value("assetId").toString();
            if(aid.isEmpty()||verified.contains(aid)||!ranges.contains(aid)||proof.value("sourceRanges")!=ranges.value(aid)||
               !VisualTextEvidence::actualDigest(proof.value("sourceDigest").toString())||
               !VisualTextEvidence::actualDigest(proof.value("recordHash").toString())||
               proof.value("ref").toString().isEmpty()||proof.value("signature").toString().isEmpty())return {};
            verified.insert(aid);
        }
        if(verified.size()!=ranges.size()||!f.current())return {};
        f.prompt_=prompt;f.scope_=scope;f.catalog_=catalog;return f;
    }
    bool ready()const{return !consumed_&&!catalog_.isEmpty()&&current();}
    QJsonObject evaluate(const QJsonObject&decoded,const QJsonObject&candidate){
        if(!ready())return {};consumed_=true;
        const auto answer=renderCandidate(prompt_,scope_,catalog_,decoded,candidate);
        return current()?answer:QJsonObject{};
    }
};
} // namespace EditorialAdvice
