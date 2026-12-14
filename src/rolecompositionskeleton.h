#pragma once
#include "rolecompositionplan.h"
#include "core/sourceunderstandingmultirole.h"
#include <QJsonDocument>
#include <QFileInfo>
#include <QUuid>
#include <utility>

// Pure W31 kernel. No feature route, Store write, media read, provider call,
// or permission inference. Callers MUST independently obtain the current
// owner semantic certificate, destination approval, genuine recognition
// receipts and held source bytes before freezing a candidate universe.
// A returned draft is NOT a grant; native discovery and current lease/CAS
// still qualify actual selected source bytes and authored cue facts.
namespace RoleCompositionSkeleton {
namespace R=RoleCompositionPlan;
namespace M=SourceUnderstandingMultiRole;
namespace U=SourceUnderstanding;
inline constexpr int version=1;
inline constexpr qsizetype maxSlots=R::maxPictures,maxObservations=128;
inline constexpr qsizetype maxWireBytes=256*1024;
inline const QStringList observationKinds{"visual_sample","wide","close_up","movement","still"};
inline const QStringList tasteKinds{"neutral","calm","energetic"};
inline bool enabled(){return false;} // intentionally no host integration
inline bool digest(const QJsonValue&v){return R::digest(v);}
inline QByteArray wire(const QJsonObject&x){return QJsonDocument(x).toJson(QJsonDocument::Compact);}
inline QString hash(const QJsonObject&x){return U::hash(x);}
inline bool integer(const QJsonValue&v,qint64 lo,qint64 hi){return R::integer(v,lo,hi)>=lo;}
inline bool validNonce(const QString&s){
    // Fixed format; production callers generate independently for each
    // turn, not from a provider, native id, name, content hash or prompt.
    if(s.size()!=33||!s.startsWith(u'd'))return false;
    for(qsizetype i=1;i<s.size();++i)if(!QStringLiteral("0123456789abcdef").contains(s.at(i)))return false;
    return true;
}
inline QString freshNonce(){return "d"+QUuid::createUuid().toString(QUuid::Id128);}
inline bool safeIdentity(const QJsonValue&v){return v.isString()&&SourceUnderstandingCatalog::id(v.toString());}
inline bool containsPrivate(const QJsonValue&v,const QStringList&markers){
    if(v.isString()){
        const auto s=v.toString();
        for(const auto&m:markers)if(!m.isEmpty()&&(s.compare(m,Qt::CaseInsensitive)==0||
            (m.size()>=8&&s.contains(m,Qt::CaseInsensitive))))return true;
    }else if(v.isArray()){
        for(const auto&x:v.toArray())if(containsPrivate(x,markers))return true;
    }else if(v.isObject()){
        const auto o=v.toObject();
        for(auto i=o.begin();i!=o.end();++i)if(containsPrivate(i.value(),markers))return true;
    }
    return false;
}
// Only a compact *actual sampled observation* may be lowered into a
// selection prompt. Reuse the recognition layer's canonical fields and
// privacy predicate. Never infer continuous coverage, an event boundary,
// native source identity, or any authority from visual prose.
inline bool privateSemanticText(const QJsonValue&v,const QStringList&markers){
    if(M::privateValue(v,markers))return true;
    if(v.isString()){
        const auto text=v.toString().normalized(QString::NormalizationForm_C);
        static const QRegularExpression filename(R"(\.[A-Za-z0-9]{1,8}$)"),distinctive(R"([0-9_-])");
        for(auto marker:markers){
            marker=marker.normalized(QString::NormalizationForm_C).trimmed();
            if(marker.isEmpty())continue;
            if((marker.size()>=8||filename.match(marker).hasMatch()||distinctive.match(marker).hasMatch())&&
               text.contains(marker,Qt::CaseInsensitive))return true;
        }
    }else if(v.isArray())for(auto x:v.toArray())if(privateSemanticText(x,markers))return true;
    return false;
}
inline bool semanticObservation(const QJsonObject&x,qint64 at,const QStringList&markers){
    namespace E=MultimodalEvidence;
    if(!R::keys(x,{"scene","events","visibleText","timestamp"})||
       !x.value("scene").isString()||x.value("scene").toString().size()>400||
       !x.value("events").isArray()||x.value("events").toArray().size()>12||
       !x.value("visibleText").isArray()||x.value("visibleText").toArray().size()>E::maxTextRows||
       !SourceUnderstandingSlice::frameTimeCurrent({{"sampleMs",at},{"timestamp",x.value("timestamp")}})||
       privateSemanticText(x.value("scene"),markers)||privateSemanticText(x.value("events"),markers))return false;
    for(const auto&e:x.value("events").toArray())if(!E::txt(e,160))return false;
    for(const auto&v:x.value("visibleText").toArray()){
        const auto row=v.toObject();
        if(!R::keys(row,{"text","role","uncertain","box"})||!E::txt(row.value("text"),256)||
           !QStringList{"caption","title","sign","other","unknown"}.contains(row.value("role").toString())||
           !row.value("uncertain").isBool()||!E::boxValid(row.value("box"))||
           privateSemanticText(row.value("text"),markers))return false;
    }
    return !x.value("scene").toString().trimmed().isEmpty()||!x.value("events").toArray().isEmpty()||
        !x.value("visibleText").toArray().isEmpty();
}
inline bool goalShape(const QJsonValue&v){return v.isUndefined()||MultimodalEvidence::txt(v,512);}
struct Range {qint64 l=-1,r=-1;};
inline QList<Range> ranges(const QJsonValue&v,qint64 limit){
    QList<Range> result;
    if(!v.isArray()||v.toArray().isEmpty()||v.toArray().size()>256)return {};
    qint64 last=-1;
    for(const auto&x:v.toArray()){
        const auto r=x.toObject();
        const auto l=R::integer(r.value("startMs"),0,limit),end=R::integer(r.value("endMs"),1,limit);
        if(!R::keys(r,{"startMs","endMs"})||l<0||end<=l||l<last)return {};
        result.append({l,end});last=end;
    }
    return result;
}
inline bool covers(const QList<Range>&rr,qint64 l,qint64 n){
    if(!R::interval(l,n,R::maxMediaMs))return false;
    for(const auto&r:rr)if(l>=r.l&&l+n<=r.r)return true;
    return false; // never bridge unqualified gaps
}
// Optional owner-delegated prefix length. Fixed old authorities omit this
// field and still require every predeclared slot. Flexible policy is bounded
// by host, not chosen by the model; every potential slot has the same domain.
inline constexpr int maxDelegatedSlots=8,minDelegatedSegmentMs=250;
inline const QStringList delegatedGoals{"prefer coherent visual sequence","prioritize visible movement",
    "prioritize contrasting scenes","prioritize visible wide environments","prioritize visible close details",
    "prioritize visible human activities"};
inline bool delegatedGoal(const QJsonValue&goal){return goal.isString()&&delegatedGoals.contains(goal.toString());}
struct SlotBounds {qsizetype minimum=0,maximum=0;bool delegated=false;explicit operator bool()const{return minimum>0&&maximum>=minimum;}};
inline SlotBounds slotBounds(const QJsonValue&policy,qsizetype count){
    if(count<1||count>maxSlots)return {};
    if(policy.isUndefined())return {count,count,false};
    const auto o=policy.toObject();
    if(!R::keys(o,{"min","max","minDurationMs"})||!integer(o.value("min"),1,maxDelegatedSlots)||
       !integer(o.value("max"),1,maxDelegatedSlots)||o.value("minDurationMs")!=minDelegatedSegmentMs||
       o.value("max")!=count||o.value("min").toInt()>count)return {};
    return {o.value("min").toInteger(),count,true};
}
// Private authority version only. Planner wire and native RoleCompositionPlan
// both retain their existing versions. A host must separately establish and
// retain the precise owner-confirmed role basis; no provider can issue it.
inline constexpr int optionalRoleAuthorityVersion=2;
inline bool optionalRolesEnabled(){return qEnvironmentVariableIntValue("ANTCUT_ROLE_COMPOSITION_OPTIONAL_ROLES_ENABLE")==1;}
// In v2 alone, contradictory legacy flags never let a generated/library
// row masquerade as an imported role merely by setting imported=true.
inline bool optionalImportedRow(const QJsonObject&row,const QString&kind){
    return row.value("kind")==kind&&row.value("imported")==true&&Edit::isImportedAsset(row)&&
        !row.value("generated").toBool()&&!row.contains("audioLibrary")&&!row.contains("generatedSound")&&
        !row.contains("stemModel")&&!row.contains("motion")&&digest(row.value("contentId"));
}
struct OptionalRoles {
    QJsonArray audio,captions;
    QSet<QString> assets;
    QString voice,music,caption;
    qint64 total=-1;
    bool valid()const{return total>0&&!assets.isEmpty();}
};
inline OptionalRoles optionalRoles(const QJsonObject&a,const QJsonObject&doc){
    if(a.value("version")!=optionalRoleAuthorityVersion||!optionalRolesEnabled()||
       !a.value("audio").isArray()||!a.value("captions").isArray()||a.contains("caption")||
       !a.value("videos").isObject())return {};
    OptionalRoles out;out.audio=a.value("audio").toArray();out.captions=a.value("captions").toArray();
    if(out.audio.size()>2||out.captions.size()>1||(out.audio.isEmpty()&&out.captions.isEmpty()))return {};
    const auto videos=a.value("videos").toObject(),protections=a.value("protections").toObject(),canvas=a.value("canvas").toObject();
    if(videos.isEmpty()||videos.size()+out.audio.size()+out.captions.size()>R::maxSources||
       !R::keys(protections,{"preserveSourceAudio","noGenerated","noMusic","noExport"})||
       protections.value("preserveSourceAudio")!=true||protections.value("noGenerated")!=true||
       !protections.value("noMusic").isBool()||protections.value("noExport")!=true||
       canvas.value("resizeDimensions")!=false||canvas.value("fixFPS")!=false)return {};
    QHash<QString,QJsonObject> rows;
    for(auto v:doc.value("assets").toArray()){
        auto r=v.toObject();const auto id=r.value("id").toString();
        if(!safeIdentity(r.value("id"))||rows.contains(id))return {};
        rows.insert(id,r);
    }
    const auto role=[&](const QJsonObject&entry,const QString&kind){
        const auto id=entry.value("assetId").toString();const auto row=rows.value(id);
        return safeIdentity(entry.value("assetId"))&&!out.assets.contains(id)&&!videos.contains(id)&&
            optionalImportedRow(row,kind);
    };
    qint64 voiceEnd=-1;QSet<QString> audioDigests;
    for(auto v:out.audio){
        if(!v.isObject())return {};
        const auto item=v.toObject();const auto id=item.value("assetId").toString(),kind=item.value("purpose").toString();
        const auto lane=kind=="voice"?QStringLiteral("voice"):QStringLiteral("audio");
        if(!R::keys(item,{"assetId","purpose","track","timelineStartMs","sourceInMs","durationMs","gain"})||
           !QStringList{"voice","music"}.contains(kind)||item.value("track")!=lane||
           item.value("sourceInMs")!=0||!role(item,"audio")||
           (kind=="voice"?!out.voice.isEmpty():!out.music.isEmpty()))return {};
        const auto row=rows.value(id);const auto mark=row.value("libraryAudioKind").toString(),content=row.value("contentId").toString();
        if((!mark.isEmpty()&&mark!=kind)||audioDigests.contains(content))return {};
        const auto start=R::integer(item.value("timelineStartMs"),0,R::maxTimelineMs),
            n=R::integer(item.value("durationMs"),1,R::maxTimelineMs),media=R::integer(row.value("durationMs"),1,R::maxMediaMs);
        const auto gain=item.value("gain").toDouble(-1);
        if(n!=media||!R::interval(start,n,R::maxTimelineMs)||!item.value("gain").isDouble()||!std::isfinite(gain)||gain<0||gain>2)return {};
        if(kind=="voice"){out.voice=id;voiceEnd=start+n;}else out.music=id;
        audioDigests.insert(content);out.assets.insert(id);
    }
    if(protections.value("noMusic").toBool()!=out.music.isEmpty())return {};
    const auto total=a.value("total").toObject();
    if(R::keys(total,{"mode","ms"})&&total.value("mode")=="fixed")out.total=R::integer(total.value("ms"),1,R::maxTimelineMs);
    else if(R::keys(total,{"mode"})&&total.value("mode")=="voice_end"&&voiceEnd>0)out.total=voiceEnd;
    else return {};
    if(out.total<=0)return {};
    for(auto v:out.audio){const auto item=v.toObject();
        if(!R::interval(item.value("timelineStartMs").toInteger(-1),item.value("durationMs").toInteger(-1),out.total))return {};
    }
    for(auto v:out.captions){
        if(!v.isObject())return {};
        const auto item=v.toObject();
        if(!R::keys(item,{"assetId","timelineOffsetMs","preserveAll"})||item.value("preserveAll")!=true||
           !role(item,"subtitle")||!integer(item.value("timelineOffsetMs"),0,out.total-1))return {};
        out.caption=item.value("assetId").toString();out.assets.insert(out.caption);
    }
    return out;
}
struct Result {
    QJsonObject draft,binding; // private exact draft + durable binding; neither goes to provider
    QString error;
    explicit operator bool()const{return error.isEmpty()&&!draft.isEmpty()&&!binding.isEmpty();}
};
class Frozen {
    QJsonObject authority_,qualified_,doc_,projection_,acceptedDraft_,acceptedBinding_;
    QString nonce_;
    QHash<QString,QString> aliasToAsset_;
    QHash<QString,QList<Range>> domains_;
    QHash<QString,QHash<QString,qint64>> samples_;
    QList<QSet<QString>> slotDomains_;
    QStringList privateMarkers_;
    qint64 total_=-1;
    SlotBounds bounds_;
    bool consumed_=false;

    static bool fixedCanvas(const QJsonObject&c,const QJsonObject&doc){
        return R::keys(c,{"width","height","fps","resizeDimensions","fixFPS"})&&
            c.value("resizeDimensions").isBool()&&c.value("fixFPS").isBool()&&
            integer(c.value("width"),2,8192)&&integer(c.value("height"),2,8192)&&
            c.value("width").toInt()%2==0&&c.value("height").toInt()%2==0&&integer(c.value("fps"),1,120)&&
            (c.value("resizeDimensions").toBool()||(c.value("width")==doc.value("width")&&c.value("height")==doc.value("height")))&&
            (c.value("fixFPS").toBool()||c.value("fps")==doc.value("fps"));
    }
    static bool fixedProtection(const QJsonObject&p){
        // W31 first slice has one voice and one authored caption, no music.
        return R::keys(p,{"preserveSourceAudio","noGenerated","noMusic","noExport"})&&
            p.value("preserveSourceAudio")==true&&p.value("noGenerated")==true&&
            p.value("noMusic")==true&&p.value("noExport")==true;
    }
    bool sameBasis(const QJsonObject&currentAuthority,const QJsonObject&currentQualified,const QJsonObject&currentDoc)const{
        // Inputs from the independently requalified native host, NEVER an
        // echoed provider response. Equality alone doesn't attest bytes.
        return !projection_.isEmpty()&&currentAuthority==authority_&&currentQualified==qualified_&&currentDoc==doc_;
    }
public:
    Frozen()=default;
    Frozen(const Frozen&)=delete;Frozen&operator=(const Frozen&)=delete;
    Frozen(Frozen&&other) noexcept { *this=std::move(other); }
    Frozen&operator=(Frozen&&other) noexcept {
        if(this==&other)return *this;
        authority_=std::move(other.authority_);qualified_=std::move(other.qualified_);doc_=std::move(other.doc_);
        projection_=std::move(other.projection_);acceptedDraft_=std::move(other.acceptedDraft_);
        acceptedBinding_=std::move(other.acceptedBinding_);nonce_=std::move(other.nonce_);
        aliasToAsset_=std::move(other.aliasToAsset_);domains_=std::move(other.domains_);
        samples_=std::move(other.samples_);slotDomains_=std::move(other.slotDomains_);
        privateMarkers_=std::move(other.privateMarkers_);total_=other.total_;bounds_=other.bounds_;consumed_=other.consumed_;
        other.consumed_=true;other.projection_=QJsonObject{};
        return *this;
    }
    // Certificate shape (private):
    // owner/job/project/epoch/revision/beforeHash/ownerHash/queue/queueGeneration/routeHash,
    // total {mode:"fixed",ms} OR {mode:"voice_end"}, audio exact full interval,
    // caption {assetId,timelineOffsetMs,preserveAll}, slots [{assets:[nativeId,...]}],
    // videos {nativeId:[{startMs,endMs},...]}, canvas/protections, optional finite taste.
    // Qualified universe {seal, sources:{nativeId:{proof, ranges, observations}
    // for visuals; {proof, sourceDurationMs} for full voice; {proof, cueCount,
    // firstCueMs, maxCueEndMs} for authored captions}}; all producer facts
    // must come from real independent discovery, never a model candidate.
    // proof matches R::sourceRow; video observations are independently scoped
    // sample positions and optional canonical bounded semantics. The actual
    // host must call with requireSemantic=true; the old structural test-only
    // mode remains exact and does not authorize model dispatch.
    static Frozen freeze(const QJsonObject&authority,const QJsonObject&qualified,const QJsonObject&doc,
                         const QString&nonce,bool requireSemantic=false){
        Frozen f;
        auto a=authority;const auto taste=a.take("taste"),goal=a.take("goal"),policy=a.take("slotPolicy");
        const bool optional=a.value("version")==optionalRoleAuthorityVersion;
        const bool authorityShape=optional?R::keys(a,{"version","project","owner","job","epoch","revision","beforeHash","ownerHash","queue","queueGeneration","routeHash",
            "total","audio","captions","slots","videos","canvas","protections"}):
            R::keys(a,{"version","project","owner","job","epoch","revision","beforeHash","ownerHash","queue","queueGeneration","routeHash",
            "total","audio","caption","slots","videos","canvas","protections"});
        if(!authorityShape||(!optional&&a.value("version")!=version)||!validNonce(nonce)||!R::keys(qualified,{"seal","sources"})||!digest(qualified.value("seal"))||
            !qualified.value("sources").isObject()||!SourceUnderstandingPlan::emptyDraft(doc)||
            a.value("project")!=doc.value("id")||!safeIdentity(a.value("project"))||!safeIdentity(a.value("owner"))||!safeIdentity(a.value("job"))||
            !digest(a.value("beforeHash"))||a.value("beforeHash")!=ScopeEvidence::snapshotHash(doc)||
            !digest(a.value("ownerHash"))||!digest(a.value("queue"))||!digest(a.value("routeHash"))||
            !integer(a.value("queueGeneration"),1,2147483647)||!integer(a.value("revision"),0,2147483647)||a.value("revision")!=doc.value("revision"))return {};
        bool epochOK=false;const auto epoch=a.value("epoch").toString().toULongLong(&epochOK);
        if(!epochOK||a.value("epoch")!=QString::number(epoch))return {};
        if((!taste.isUndefined()&&(!taste.isString()||!tasteKinds.contains(taste.toString())))||!goalShape(goal))return {};
        if(!fixedCanvas(a.value("canvas").toObject(),doc)||(!optional&&!fixedProtection(a.value("protections").toObject()))||
            !a.value("videos").isObject()||!a.value("slots").isArray())return {};
        const auto video=a.value("videos").toObject(),sources=qualified.value("sources").toObject();
        const auto slotRows=a.value("slots").toArray();f.bounds_=slotBounds(policy,slotRows.size());
        const auto roles=optional?optionalRoles(a,doc):OptionalRoles{};
        if(optional&&(!requireSemantic||!roles.valid()))return {};
        const auto count=optional?roles.assets.size():2;
        if(!f.bounds_||(f.bounds_.delegated&&(!requireSemantic||!delegatedGoal(goal)))||video.isEmpty()||video.size()+count>R::maxSources||slotRows.isEmpty()||slotRows.size()>maxSlots||sources.size()!=video.size()+count)return {};
        const auto audio=a.value("audio").toObject(),caption=a.value("caption").toObject(),total=a.value("total").toObject();
        if(!optional&&(!R::keys(audio,{"assetId","purpose","track","timelineStartMs","sourceInMs","durationMs","gain"})||
            audio.value("purpose")!="voice"||audio.value("track")!="voice"||audio.value("sourceInMs")!=0||
            !audio.value("gain").isDouble()||!std::isfinite(audio.value("gain").toDouble())||audio.value("gain").toDouble()<0||audio.value("gain").toDouble()>2||
            !R::keys(caption,{"assetId","timelineOffsetMs","preserveAll"})||caption.value("preserveAll")!=true||
            !safeIdentity(audio.value("assetId"))||!safeIdentity(caption.value("assetId"))))return {};
        const auto au=audio.value("assetId").toString(),ca=caption.value("assetId").toString();
        if(!optional&&(au==ca||video.contains(au)||video.contains(ca)))return {};
        QHash<QString,QJsonObject> rows;
        QStringList markers{a.value("project").toString(),a.value("owner").toString(),a.value("job").toString(),
            a.value("beforeHash").toString(),a.value("ownerHash").toString(),a.value("queue").toString(),a.value("routeHash").toString(),
            qualified.value("seal").toString()};
        QStringList labels{doc.value("name").toString()};
        for(const auto&v:doc.value("assets").toArray()){
            const auto row=v.toObject();const auto id=row.value("id").toString();
            if(!safeIdentity(row.value("id"))||rows.contains(id))return {};
            rows.insert(id,row);
            for(const auto*k:{"id","path","contentId"})markers.append(row.value(k).toString());
            for(const auto*k:{"name","fileName"})labels.append(row.value(k).toString());
            const QFileInfo file(row.value("path").toString());labels.append(file.fileName());labels.append(file.completeBaseName());
        }
        const auto proofOK=[&](const QString&id,const QString&kind){
            const auto entry=sources.value(id).toObject(),proof=entry.value("proof").toObject(),row=rows.value(id);
            const bool shape=kind=="video"?R::keys(entry,{"proof","ranges","observations"}):
                kind=="audio"?R::keys(entry,{"proof","sourceDurationMs"}):R::keys(entry,{"proof","cueCount","firstCueMs","maxCueEndMs"});
            if(!shape||(optional&&!optionalImportedRow(row,kind))||
                !digest(proof.value("receipt"))||proof!=R::sourceRow(row,kind,proof.value("receipt").toString())||
                row.value("generated").toBool()||row.contains("generatedSound")||row.contains("stemModel"))return false;
            markers.append(proof.value("receipt").toString());markers.append(proof.value("rowHash").toString());
            markers.append(proof.value("contentId").toString());
            return true;
        };
        if(optional){
            f.total_=roles.total;
            if(f.bounds_.delegated&&f.total_<f.bounds_.minimum*minDelegatedSegmentMs)return {};
            for(auto v:roles.audio){
                const auto item=v.toObject();const auto id=item.value("assetId").toString();
                if(!proofOK(id,"audio")||sources.value(id).toObject().value("sourceDurationMs")!=item.value("durationMs"))return {};
            }
            for(auto v:roles.captions){
                const auto item=v.toObject();const auto id=item.value("assetId").toString();
                if(!proofOK(id,"subtitle"))return {};
                const auto cue=sources.value(id).toObject();
                const auto first=R::integer(cue.value("firstCueMs"),0,R::maxTimelineMs),
                    end=R::integer(cue.value("maxCueEndMs"),1,R::maxTimelineMs),
                    offset=R::integer(item.value("timelineOffsetMs"),0,f.total_-1);
                if(offset<0||first<0||end<=first||end>f.total_-offset||!integer(cue.value("cueCount"),1,R::maxCues))return {};
            }
        }else{
            if(!proofOK(au,"audio")||!proofOK(ca,"subtitle"))return {};
            const auto mark=rows.value(au).value("libraryAudioKind").toString();
            if(!mark.isEmpty()&&mark!="voice")return {};
            const auto duration=R::integer(audio.value("durationMs"),1,R::maxTimelineMs),
                start=R::integer(audio.value("timelineStartMs"),0,R::maxTimelineMs);
            if(duration!=R::integer(rows.value(au).value("durationMs"),1,R::maxMediaMs)||
                sources.value(au).toObject().value("sourceDurationMs")!=duration||
                !R::interval(start,duration,R::maxTimelineMs))return {};
            if(R::keys(total,{"mode","ms"})&&total.value("mode")=="fixed")f.total_=R::integer(total.value("ms"),1,R::maxTimelineMs);
            else if(R::keys(total,{"mode"})&&total.value("mode")=="voice_end")f.total_=start+duration;
            else return {};
            const auto offset=R::integer(caption.value("timelineOffsetMs"),0,f.total_-1);
            const auto cueProof=sources.value(ca).toObject();
            const auto first=R::integer(cueProof.value("firstCueMs"),0,R::maxTimelineMs),
                end=R::integer(cueProof.value("maxCueEndMs"),1,R::maxTimelineMs);
            if((f.bounds_.delegated&&f.total_<f.bounds_.minimum*minDelegatedSegmentMs)||!R::interval(start,duration,f.total_)||offset<0||first<0||end<=first||end>f.total_-offset||
                !integer(cueProof.value("cueCount"),1,R::maxCues))return {};
        }
        // Gather all native proof markers before examining any variable
        // semantic text; a frame from the first source must not disclose a
        // later source's receipt/row hash. A goal is an owner-derived taste
        // constraint only; it never enlarges the candidate domain.
        for(auto it=video.begin();it!=video.end();++it)if(!proofOK(it.key(),"video"))return {};
        const auto textMarkers=markers+labels;
        if(!goal.isUndefined()&&privateSemanticText(goal,textMarkers))return {};
        if(!requireSemantic&&!goal.isUndefined())return {};
        QJsonArray opaqueVideos;
        QHash<QString,QString> idToAlias;
        for(auto it=video.begin();it!=video.end();++it){
            const auto id=it.key();
            if(!rows.contains(id)||sources.value(id).toObject().value("ranges")!=it.value())return {};
            const auto media=R::integer(rows.value(id).value("durationMs"),1,R::maxMediaMs);
            const auto rr=ranges(it.value(),media);
            if(media<0||rr.isEmpty())return {};
            const auto alias=nonce+"_v"+QString::number(opaqueVideos.size());
            idToAlias[id]=alias;f.aliasToAsset_[alias]=id;f.domains_[alias]=rr;
            const auto observations=sources.value(id).toObject().value("observations");
            if(!observations.isArray()||observations.toArray().isEmpty()||observations.toArray().size()>maxObservations)return {};
            QJsonArray publicSamples;QSet<qint64> times;QList<bool> covered(rr.size(),false);
            for(const auto&v:observations.toArray()){
                const auto sample=v.toObject();const auto kind=sample.value("kind").toString();
                const auto ms=R::integer(sample.value("sampleMs"),0,media-1);
                const bool semantic=sample.contains("semantic");
                if(!(semantic?R::keys(sample,{"sampleMs","kind","semantic"}):R::keys(sample,{"sampleMs","kind"}))||
                   !observationKinds.contains(kind)||!covers(rr,ms,1)||times.contains(ms)||
                   (requireSemantic&&!semantic)||
                   (semantic&&!semanticObservation(sample.value("semantic").toObject(),ms,textMarkers)))return {};
                times.insert(ms);
                for(qsizetype i=0;i<rr.size();++i)if(ms>=rr.at(i).l&&ms<rr.at(i).r)covered[i]=true;
                const auto sampleAlias=alias+"_o"+QString::number(publicSamples.size());
                f.samples_[alias][sampleAlias]=ms;
                QJsonObject publicSample{{"observation",sampleAlias},{"sampleMs",ms},{"kind",kind}};
                if(semantic){
                    publicSample["semantic"]=sample.value("semantic");
                    publicSample["coverage"]="sample_point_only";
                    publicSample["origin"]="provider_frame_observation";
                }
                publicSamples.append(publicSample);
            }
            if(requireSemantic)for(bool b:covered)if(!b)return {};
            opaqueVideos.append(QJsonObject{{"source",alias},{"ranges",it.value()},{"observations",publicSamples}});
        }
        QJsonArray publicSlots;QSet<QString> unionIds;
        for(const auto&v:slotRows){
            const auto slot=v.toObject();const auto ids=slot.value("assets");
            if(!R::keys(slot,{"assets"})||!ids.isArray()||ids.toArray().isEmpty()||ids.toArray().size()>video.size())return {};
            QJsonArray aliases;QSet<QString> domain;
            for(const auto&x:ids.toArray()){
                const auto id=x.toString(),alias=idToAlias.value(id);
                if(!x.isString()||alias.isEmpty()||domain.contains(alias))return {};
                domain.insert(alias);unionIds.insert(id);aliases.append(alias);
            }
            if(f.bounds_.delegated&&domain.size()!=video.size())return {};
            f.slotDomains_.append(domain);
            publicSlots.append(QJsonObject{{"slot",nonce+"_s"+QString::number(publicSlots.size())},{"sources",aliases}});
        }
        if(unionIds.size()!=video.size())return {}; // no unneeded source disclosure
        // Strict allowlist: no names, native IDs, hashes, route, authored
        // text, voice transcript or private history on wire. Only explicit
        // optional owner goal and scoped canonical sampled evidence.
        QJsonObject projection{{"version",version},{"dispatch",nonce},{"writeAuthority",false},
            {"totalMs",f.total_},{"slots",publicSlots},{"videos",opaqueVideos}};
        if(!taste.isUndefined())projection["taste"]=taste;
        if(f.bounds_.delegated)projection["slotPolicy"]=policy;
        if(!goal.isUndefined())projection["goal"]=goal;
        if(requireSemantic)projection["unobservedTime"]="unknown";
        if(containsPrivate(projection,markers)||wire(projection).size()>maxWireBytes)return {};
        f.authority_=authority;f.qualified_=qualified;f.doc_=doc;f.nonce_=nonce;f.projection_=projection;
        f.privateMarkers_=textMarkers;
        return f;
    }
    bool frozen()const{return !projection_.isEmpty()&&!consumed_;}
    QJsonObject providerProjection()const{return frozen()?projection_:QJsonObject{};}
    // Caller must supply the current actual immutable native basis at each
    // transition. Once consumed, even a rejected or stale reply cannot retry.
    Result consume(const QByteArray&raw,const QJsonObject&currentAuthority,const QJsonObject&currentQualified,
                   const QJsonObject&currentDoc){
        const auto reject=[](const QString&e)->Result{return {{},{},e};};
        if(!frozen())return reject("already_consumed_or_invalid");
        consumed_=true;
        if(!sameBasis(currentAuthority,currentQualified,currentDoc))return reject("stale_basis");
        if(raw.size()>maxWireBytes)return reject("candidate_size");
        const auto candidate=M::parseStrict(raw);
        if(!R::keys(candidate,{"version","dispatch","segments"})||candidate.value("version")!=version||
            candidate.value("dispatch")!=nonce_||!candidate.value("segments").isArray()||
            (candidate.value("segments").toArray().size()<bounds_.minimum||candidate.value("segments").toArray().size()>bounds_.maximum)||
            containsPrivate(candidate,privateMarkers_))return reject("candidate_shape_or_dispatch");
        QJsonArray exactPictures;QHash<QString,QList<Range>> usedContent;
        qint64 cursor=0;
        for(const auto&v:candidate.value("segments").toArray()){
            const auto piece=v.toObject();const auto alias=piece.value("source").toString();
            if(!R::keys(piece,{"slot","source","sourceInMs","durationMs","timelineStartMs","observation"})||
                piece.value("slot")!=nonce_+"_s"+QString::number(exactPictures.size())||
                !slotDomains_.at(exactPictures.size()).contains(alias))return reject("slot_order_or_source");
            const auto id=aliasToAsset_.value(alias),sample=piece.value("observation").toString();
            const auto in=R::integer(piece.value("sourceInMs"),0,R::maxMediaMs),
                n=R::integer(piece.value("durationMs"),1,R::maxTimelineMs),at=R::integer(piece.value("timelineStartMs"),0,R::maxTimelineMs);
            if(id.isEmpty()||at!=cursor||(bounds_.delegated&&n<minDelegatedSegmentMs)||!R::interval(at,n,total_)||!covers(domains_.value(alias),in,n)||
                !samples_.value(alias).contains(sample))return reject("range_or_clock");
            const auto ms=samples_.value(alias).value(sample);
            if(ms<in||ms>=in+n)return reject("observation_outside_segment");
            const auto content=qualified_.value("sources").toObject().value(id).toObject().value("proof").toObject().value("contentId").toString();
            for(const auto&r:usedContent.value(content))if(R::overlaps(in,in+n,r.l,r.r))return reject("overlapping_same_content");
            usedContent[content].append({in,in+n});
            exactPictures.append(QJsonObject{{"assetId",id},{"sourceInMs",in},{"durationMs",n},{"timelineStartMs",at}});cursor+=n;
        }
        if(cursor!=total_)return reject("incomplete_total");
        // Exact draft input accepted by V2 qualify (NOT R::validate until
        // native qualification adds source receipts, generation, cue facts).
        QJsonObject draft{{"version",R::version},{"pictures",exactPictures},
            {"audio",authority_.value("version")==optionalRoleAuthorityVersion?authority_.value("audio"):QJsonValue(QJsonArray{authority_.value("audio")})},
            {"captions",authority_.value("version")==optionalRoleAuthorityVersion?authority_.value("captions"):QJsonValue(QJsonArray{authority_.value("caption")})},
            {"canvas",authority_.value("canvas")},{"protections",authority_.value("protections")},{"totalMs",total_}};
        for(const auto*k:{"project","owner","job","epoch","revision","beforeHash","ownerHash","queue"})draft[k]=authority_.value(k);
        const auto candidateHash=QString::fromLatin1(QCryptographicHash::hash(raw,QCryptographicHash::Sha256).toHex());
        QJsonObject binding{{"version",version},{"dispatch",nonce_},{"authorityHash",hash(authority_)},
            {"qualifiedHash",hash(qualified_)},{"projectionHash",hash(projection_)},{"candidateHash",candidateHash},
            {"destinationRouteHash",authority_.value("routeHash")},{"queueGeneration",authority_.value("queueGeneration")}};
        draft["routeHash"]=hash(binding);binding["draftHash"]=hash(draft);
        acceptedDraft_=draft;acceptedBinding_=binding;
        return {draft,binding,{}};
    }
    // Verify the exact durable record against the independently retained
    // accepted result and current actual basis. Host must enforce persisted
    // one-shot consumption and real lease/receipt checks across restart.
    bool bindingCurrent(const QJsonObject&durableBinding,const QJsonObject&durableDraft,
                        const QJsonObject&currentAuthority,const QJsonObject&currentQualified,const QJsonObject&currentDoc)const{
        return consumed_&&!acceptedBinding_.isEmpty()&&!acceptedDraft_.isEmpty()&&sameBasis(currentAuthority,currentQualified,currentDoc)&&
            acceptedBinding_==durableBinding&&acceptedDraft_==durableDraft&&
            durableBinding.value("dispatch")==nonce_&&durableBinding.value("authorityHash")==hash(authority_)&&
            durableBinding.value("qualifiedHash")==hash(qualified_)&&durableBinding.value("projectionHash")==hash(projection_)&&
            durableBinding.value("destinationRouteHash")==authority_.value("routeHash")&&
            durableBinding.value("queueGeneration")==authority_.value("queueGeneration")&&
            durableBinding.value("draftHash")==hash(durableDraft)&&digest(durableBinding.value("candidateHash"));
    }
};
} // RoleCompositionSkeleton
