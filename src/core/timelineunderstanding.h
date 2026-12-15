#pragma once

#include "edits.h"
#include "transitions.h"
#include "../scopeevidence.h"
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QRegularExpression>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

// A read-through view of the current editable document. It does not create
// an alternative timeline, a render receipt, or a source-reading permission.
// Only the native host may freeze explicit owner-authorized clip/source IDs;
// the model cannot construct or expand this scope.
namespace TimelineUnderstandingProjection {
inline constexpr int version=1;
// A bounded integer-ms domain makes exact integer affine products portable
// (including MSVC). Longer or malformed timelines are explicitly unknown.
inline constexpr qint64 maxMs=3000000000LL;
struct Interval {
    qint64 start=0,end=0;
    bool operator==(const Interval&) const=default;
};
inline bool valid(Interval i) { return i.start>=0&&i.end>i.start&&i.end<=maxMs; }
inline QJsonObject json(Interval i) {return {{"startMs",i.start},{"endMs",i.end}};}
inline Interval intersect(Interval a,Interval b) {return {qMax(a.start,b.start),qMin(a.end,b.end)};}
inline bool contains(Interval a,Interval b) {return valid(a)&&valid(b)&&a.start<=b.start&&b.end<=a.end;}
inline bool integer(const QJsonValue&v,qint64 min=0,qint64 max=maxMs){
    if(!v.isDouble())return false;
    const auto n=v.toDouble();return std::isfinite(n)&&n>=double(min)&&n<=double(max)&&std::trunc(n)==n;
}
inline bool digest(const QString&s){
    static const QRegularExpression re(QStringLiteral("^[a-f0-9]{64}$"));return re.match(s).hasMatch();
}
inline bool safeId(const QString&s){
    static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9_-]{1,96}$"));
    return re.match(s).hasMatch()&&!digest(s.toLower());
}
inline bool safeText(const QString&s,qsizetype max){
    // Do not expose local paths/credentials or content hashes as timeline
    // metadata. Ordinary user-authored caption text remains local if withheld.
    static const QRegularExpression privateValue(QStringLiteral(
        R"rx((?i)(?:file://|https?://[^\s]+@|/(?:Users|home|private|tmp|var|Volumes)/|(?:^|[\s"'])/(?:[^\s/]+/)+[^\s]*|[a-z]:[\\/]|\\\\|[a-f0-9]{64}))rx"));
    return s.size()<=max&&!privateValue.match(s).hasMatch()&&!s.contains(QChar(0));
}
inline bool exactRowMap(const QJsonArray&array,QHash<QString,QJsonObject>&out) {
    if(array.size()>20000)return false;
    for(const auto&v:array){
        if(!v.isObject())return false;
        const auto row=v.toObject();const auto id=row["id"].toString();
        if(id.isEmpty()||out.contains(id))return false;
        out.insert(id,row);
    }
    return true;
}
inline std::optional<Interval> range(const QJsonObject&o,const char*start,const char*length){
    if(!integer(o[start])||!integer(o[length],1))return std::nullopt;
    const qint64 a=o[start].toInteger(),span=o[length].toInteger();
    if(span>maxMs-a)return std::nullopt;
    return Interval{a,a+span};
}
inline QJsonObject numericFields(const QJsonObject&o,std::initializer_list<const char*>keys){
    QJsonObject out;
    for(auto k:keys){const auto v=o[k];if(v.isDouble()&&std::isfinite(v.toDouble()))out[k]=v;}
    return out;
}
inline void addNumeric(QJsonObject&out,const QJsonObject&o,std::initializer_list<const char*>keys){
    for(auto k:keys){const auto v=o[k];if(v.isDouble()&&std::isfinite(v.toDouble()))out[k]=v;}
}
inline void addBool(QJsonObject&out,const QJsonObject&o,std::initializer_list<const char*>keys){
    for(auto k:keys)if(o[k].isBool())out[k]=o[k];
}
inline void addId(QJsonObject&out,const QJsonObject&o,std::initializer_list<const char*>keys){
    for(auto k:keys)if(o[k].isString()&&safeId(o[k].toString()))out[k]=o[k];
}
inline void addText(QJsonObject&out,const QJsonObject&o,std::initializer_list<const char*>keys,qsizetype max){
    for(auto k:keys)if(o[k].isString()&&safeText(o[k].toString(),max))out[k]=o[k];
}
inline void addColor(QJsonObject&out,const QJsonObject&o,std::initializer_list<const char*>keys){
    static const QRegularExpression color(QStringLiteral("^#[a-fA-F0-9]{6}([a-fA-F0-9]{2})?$"));
    for(auto k:keys)if(o[k].isString()&&color.match(o[k].toString()).hasMatch())out[k]=o[k];
}

// This is privately supplied from a independently qualified source store;
// a metadata or provider ID is NOT source-byte proof. The caller MUST obtain
// currentContentIds by a separate authorized actual-byte qualification at
// this query/plan, not from an old cache or from the model. This module
// compares those proofs and scoped ranges, and never opens files itself.
struct SourceReference {
    QString assetId,assetRowHash,storageReference,observedContentId;
    Interval observedRange;
};
struct PrivateReference {
    QString alias,assetId,storageReference;
    Interval allowedRange;
};
struct Projection {
    bool current=false;
    QString reason;
    QJsonObject payload; // sole candidate for provider-facing projection
    QList<PrivateReference> privateReferences; // never serialize to provider
};

struct NominalMap {
    Interval timeline,source;
    qint64 sourceSpan=0,timelineSpan=0;
};
inline bool unsupportedRate(const QJsonObject&c){
    for(auto k:{"reverse","reversed","isReversed","reversePlayback","timeMap","timeWarp","speedCurve","rateCurve","speedRamp","transitionHold"})
        if(c.contains(k)&&c[k]!=false&&!c[k].isNull())return true;
    return false;
}
inline std::optional<NominalMap> nominal(const QJsonObject&c,const QJsonObject&a){
    // Native Edit::sourceSpan, AV composition and portable rateOf all use
    // stored sourceDurationMs, otherwise round(timeline duration * speed).
    // The native renderer may intersect track ranges, hold a first frame,
    // round PTS, adjust transitions, and apply effects; those are not known
    // from this nominal metadata.
    if(unsupportedRate(c)||a["kind"]=="image"||!integer(a["durationMs"],1))return std::nullopt;
    const auto timeline=range(c,"startMs","durationMs");
    if(!timeline||!integer(c["inMs"]))return std::nullopt;
    const auto length=timeline->end-timeline->start;
    const auto speed=c["speed"].toDouble(1);
    if(c.contains("speed")&&(!c["speed"].isDouble()||!std::isfinite(speed)||speed<=0))return std::nullopt;
    qint64 span=0;
    if(c.contains("sourceDurationMs")){
        if(!integer(c["sourceDurationMs"],1))return std::nullopt;
        span=c["sourceDurationMs"].toInteger();
    }else{
        const auto product=double(length)*speed;
        if(!std::isfinite(product)||product<.5||product>double(maxMs))return std::nullopt;
        span=qRound64(product);
    }
    // The portable backend clamps its rendered rate at .01..100.
    // Do not present a unified nominal native map if it would diverge.
    if(span<=0||span*100<length||span>length*100)return std::nullopt;
    const auto in=c["inMs"].toInteger(),available=a["durationMs"].toInteger();
    if(in>available||span>available-in)return std::nullopt;
    return NominalMap{*timeline,{in,in+span},span,length};
}
inline qint64 ceilProduct(qint64 a,qint64 b,qint64 divisor){
    const auto product=a*b; // each bounded by maxMs; product fits qint64
    return product/divisor+(product%divisor!=0);
}
inline Interval timelineSamples(const NominalMap&m,Interval allowed){
    // For integer timeline milliseconds t, a <= source(t) < b iff
    // ceil((a-sourceStart)*timelineSpan/sourceSpan) <= offset <
    // ceil((b-sourceStart)*timelineSpan/sourceSpan). Continuous boundaries
    // can be reconstructed using the exact rational anchors in the row.
    return {m.timeline.start+ceilProduct(allowed.start-m.source.start,m.timelineSpan,m.sourceSpan),
            m.timeline.start+ceilProduct(allowed.end-m.source.start,m.timelineSpan,m.sourceSpan)};
}
inline QJsonValue sampleRangeJson(const NominalMap&m,Interval allowed){
    const auto samples=timelineSamples(m,allowed);
    // A sub-millisecond projected interval may have no integer sample;
    // preserve exact continuous affine anchors without inventing a sample.
    return valid(samples)?QJsonValue(json(samples)):QJsonValue(QJsonValue::Null);
}
inline QJsonObject metadata(const QJsonObject&c,const QJsonObject&a,const QSet<QString>&allowed){
    const auto track=c["track"].toString();
    QJsonObject out{{"id",c["id"]},{"track",track},{"disabled",c["disabled"].toBool()},
                    {"renderedEffectStatus","not_observed"}};
    addNumeric(out,c,{"startMs","durationMs","videoLaneOrder"});
    if(c["videoLane"].toString().isEmpty())out["videoLane"]="";
    else addId(out,c,{"videoLane"});
    if(track=="video"||track=="audio"||track=="voice"){
        const bool audioDetached=c["audioDetached"].toBool();
        out["audioDetached"]=audioDetached;
        if(!a.isEmpty()&&a["kind"]!="image"){
            if(a["hasAudio"].isBool())out["sourceAudioDeclared"]=a["hasAudio"];
            else out["sourceAudioDeclared"]=QJsonValue::Null;
        }
        if(!c.contains("volume")||c["volume"].isDouble()){
            const double volume=c["volume"].toDouble(1);
            if(std::isfinite(volume)&&volume>=0&&volume<=4){out["volume"]=volume;out["muted"]=volume==0;}
        }
        if(c["disabled"].toBool())out["audioRouteStatus"]="disabled";
        else if(audioDetached)out["audioRouteStatus"]="detached";
        else if(a.isEmpty())out["audioRouteStatus"]="source_not_authorized";
        else if(a["kind"]=="image"||a["hasAudio"]==false)out["audioRouteStatus"]="no_audio_declared";
        else if(out["muted"]==true)out["audioRouteStatus"]="volume_zero";
        else out["audioRouteStatus"]="metadata_only";
        addNumeric(out,c,{"mixDb","fadeInMs","fadeOutMs"});
        // Native AudioMix::curve falls back to legacy fades when explicit
        // audio fade fields are absent. Keep declared and effective metadata
        // separate; no claim of decoded audible gain.
        if(!c.contains("audioFadeInMs")||integer(c["audioFadeInMs"]))
            out["audioFadeInMs"]=c["audioFadeInMs"].toInteger(c["fadeInMs"].toInteger());
        if(!c.contains("audioFadeOutMs")||integer(c["audioFadeOutMs"]))
            out["audioFadeOutMs"]=c["audioFadeOutMs"].toInteger(c["fadeOutMs"].toInteger());
        addId(out,c,{"audioTimbre","audioStem","libraryAudioKind"});
        if(allowed.contains(c["separatedFrom"].toString()))addId(out,c,{"separatedFrom"});
        if(c["audioEffects"].isArray()&&c["audioEffects"].toArray().size()<=64){
            QJsonArray effects;for(auto v:c["audioEffects"].toArray())if(safeId(v.toString()))effects.append(v);
            if(effects.size()==c["audioEffects"].toArray().size())out["audioEffects"]=effects;
        }
        if(c["mixEnvelope"].isArray()&&c["mixEnvelope"].toArray().size()<=256){
            QJsonArray envelope;bool safe=true;
            for(auto v:c["mixEnvelope"].toArray()){
                const auto point=v.toObject();
                if(!integer(point["atMs"])||!point["db"].isDouble()||!std::isfinite(point["db"].toDouble())){safe=false;break;}
                envelope.append(QJsonObject{{"atMs",point["atMs"]},{"db",point["db"]}});
            }
            if(safe)out["mixEnvelope"]=envelope;
        }
    }
    if(track=="video"){
        addNumeric(out,c,{"scaleX","scaleY","positionX","positionY","rotation","opacity","temperature","tint",
            "saturation","brightness","contrast","highlights","shadows","whites","blacks","sharpness","vignette"});
        addBool(out,c,{"flipX"});
        if(c["look"].isObject()){
            const auto look=c["look"].toObject();auto safe=numericFields(look,{"brightness","contrast","saturation"});
            addId(safe,look,{"preset"});out["look"]=safe;
        }
        if(c["transition"].isObject()){
            const auto transition=c["transition"].toObject();QJsonObject safe;
            addId(safe,transition,{"id"});addNumeric(safe,transition,{"durationMs"});
            if(allowed.contains(transition["fromClipId"].toString()))addId(safe,transition,{"fromClipId"});
            if(transition["motion"].isObject())safe["motion"]=numericFields(transition["motion"].toObject(),{"zoom","x","y"});
            out["declaredTransition"]=safe;
        }
    }else if(track=="subtitle"){
        if(c["text"].isString()&&safeText(c["text"].toString(),4096)){out["text"]=c["text"];out["captionTextStatus"]="available";}
        else out["captionTextStatus"]="withheld_or_unknown";
        for(auto k:Edit::captionAppearanceKeys){
            const auto v=c[k];if(v.isDouble()&&std::isfinite(v.toDouble()))out[k]=v;
            else if(v.isBool())out[k]=v;
        }
        addColor(out,c,{"color","backplateColor","outlineColor"});
        addText(out,c,{"fontFamily","verticalAlign","horizontalAlign","outlineJoin"},128);
        // Association is document metadata, not proof of actual spoken text.
        for(auto k:{"transcribedFrom","pairId"})if(allowed.contains(c[k].toString()))addId(out,c,{k});
    }else if(track=="sticker"){
        addId(out,c,{"stickerId"});addText(out,c,{"stickerText"},512);
        addNumeric(out,c,{"stickerX","stickerY","stickerWidth","stickerHeight","stickerPadding","stickerFontSize","stickerRadius","stickerMotion","stickerMotionMs","stickerScale","stickerRotation","stickerTextOpacity",
            "stickerBackgroundOpacity","stickerOpacity"});
        addColor(out,c,{"stickerColor","stickerTextColor","stickerBackgroundColor"});
        if(c["graphic"].isObject())out["graphicConfigured"]=true;
    }
    return out;
}

class FrozenScope {
    QString project_,documentHash_;
    qint64 revision_=-1;
    QHash<QString,QString> clipHashes_,assetHashes_;
    QHash<QString,QList<Interval>> sourceRanges_;
    bool valid_=false;
public:
    static FrozenScope freeze(const QJsonObject&document,const QString&ownerProjectId,qint64 ownerRevision,
                              const QSet<QString>&allowedClipIds,
                              const QHash<QString,QList<Interval>>&allowedSourceRanges){
        FrozenScope result;
        if(!safeId(ownerProjectId)||document["id"]!=ownerProjectId||
           !integer(document["revision"],0,9007199254740991LL)||document["revision"].toInteger()!=ownerRevision)return result;
        result.documentHash_=ScopeEvidence::snapshotHash(document);
        if(!digest(result.documentHash_))return result;
        QHash<QString,QJsonObject> clips,assets;
        if(!document["clips"].isArray()||!document["assets"].isArray()||
           !exactRowMap(document["clips"].toArray(),clips)||!exactRowMap(document["assets"].toArray(),assets)||
           allowedClipIds.size()>20000||allowedSourceRanges.size()>20000)return result;
        for(const auto&id:allowedClipIds){
            if(!safeId(id)||!clips.contains(id))return result;
            result.clipHashes_[id]=ScopeEvidence::snapshotHash(clips[id]);
            if(!digest(result.clipHashes_[id]))return result;
        }
        for(auto it=allowedSourceRanges.constBegin();it!=allowedSourceRanges.constEnd();++it){
            const auto&id=it.key();const auto&a=assets.value(id);
            if(!safeId(id)||a.isEmpty()||!integer(a["durationMs"],1)||it.value().isEmpty()||it.value().size()>20000)return result;
            auto ranges=it.value();std::sort(ranges.begin(),ranges.end(),[](Interval x,Interval y){return x.start<y.start||(x.start==y.start&&x.end<y.end);});
            QList<Interval> merged;
            for(auto interval:ranges){
                if(!valid(interval)||interval.end>a["durationMs"].toInteger())return result;
                if(!merged.isEmpty()&&interval.start<=merged.last().end)merged.last().end=qMax(merged.last().end,interval.end);
                else merged.append(interval);
            }
            result.sourceRanges_[id]=merged;result.assetHashes_[id]=ScopeEvidence::snapshotHash(a);
            if(!digest(result.assetHashes_[id]))return result;
        }
        result.project_=ownerProjectId;result.revision_=ownerRevision;result.valid_=true;return result;
    }

    Projection project(const QJsonObject&document,const QList<SourceReference>&references={},
                       const QHash<QString,QString>&currentContentIds={}) const {
        Projection out;
        if(!valid_||document["id"]!=project_||document["revision"].toInteger(-1)!=revision_||
           ScopeEvidence::snapshotHash(document)!=documentHash_){out.reason="stale_or_invalid_scope";return out;}
        QHash<QString,QJsonObject> clips,assets;
        if(!exactRowMap(document["clips"].toArray(),clips)||!exactRowMap(document["assets"].toArray(),assets)){
            out.reason="invalid_rows";return out;}
        QSet<QString> allowed;
        for(auto it=clipHashes_.constBegin();it!=clipHashes_.constEnd();++it){
            if(ScopeEvidence::snapshotHash(clips.value(it.key()))!=it.value()){out.reason="stale_clip";return out;}
            allowed.insert(it.key());
        }
        for(auto it=assetHashes_.constBegin();it!=assetHashes_.constEnd();++it)
            if(ScopeEvidence::snapshotHash(assets.value(it.key()))!=it.value()){out.reason="stale_asset";return out;}
        // Referenced evidence may only be used for the independently verified
        // current content identity and authorized source interval. No path,
        // hash, or original private storage key leaves this module.
        QHash<QString,QList<SourceReference>> qualified;
        qsizetype work=0;
        if(references.size()>20000){out.reason="reference_budget";return out;}
        for(const auto&ref:references){
            if(!assetHashes_.contains(ref.assetId)||ref.assetRowHash!=assetHashes_.value(ref.assetId)||
               !digest(ref.observedContentId)||currentContentIds.value(ref.assetId)!=ref.observedContentId||
               ref.storageReference.isEmpty()||ref.storageReference.size()>1024||!valid(ref.observedRange))continue;
            bool scoped=false;for(auto i:sourceRanges_.value(ref.assetId)){
                if(++work>1000000){out.reason="projection_budget";return out;}
                scoped|=contains(i,ref.observedRange);
            }
            if(scoped)qualified[ref.assetId].append(ref);
        }
        // Native active transitions use neighboring clips, including
        // synthetic outgoing holds. No sole-source rendered claim across
        // those rows. Even a stored but unsupported transition stays unknown.
        QSet<QString> transitionRows,primaryRows;
        bool timingSafe=true;
        for(auto v:document["clips"].toArray()){
            const auto c=v.toObject();
            if(c["track"]=="video"&&c["videoLane"].toString().isEmpty()&&!c["disabled"].toBool()&&
               c["opacity"].toDouble(1)>0){
                primaryRows.insert(c["id"].toString());timingSafe&=bool(range(c,"startMs","durationMs"));
            }
        }
        if(timingSafe){
            for(const auto&cut:Transition::cuts(document))if(cut.kind!=Transition::Kind::None){
                transitionRows.insert(cut.leftId);transitionRows.insert(cut.rightId);}
        }else transitionRows=primaryRows; // malformed neighbor: no native cut calculation
        QJsonArray rows;QHash<QByteArray,QString> aliasByReference;
        qsizetype projectedMaps=0;
        const auto budgetFailure=[] {Projection failure;failure.reason="projection_budget";return failure;};
        const QSet<QString> tracks{"video","audio","voice","subtitle","sticker"};
        for(auto v:document["clips"].toArray()){
            const auto c=v.toObject();const auto id=c["id"].toString();
            if(!allowed.contains(id))continue;
            const auto track=c["track"].toString(),aid=c["assetId"].toString();
            if(!tracks.contains(track)){rows.append(QJsonObject{{"id",id},{"mappingStatus","unknown_track"}});continue;}
            const auto a=sourceRanges_.contains(aid)?assets.value(aid):QJsonObject{};
            auto row=metadata(c,a,allowed);
            row["scopedOrder"]=rows.size(); // order of authorized rows only
            row["mappingStatus"]="unknown";
            if(track=="subtitle"||track=="sticker")row["mappingStatus"]="not_applicable";
            else if(c["disabled"].toBool()||(track=="video"&&c["opacity"].toDouble(1)<=0))
                row["mappingStatus"]="inactive";
            else if(a.isEmpty())row["mappingStatus"]="source_not_authorized";
            else if(transitionRows.contains(id)||(c.contains("transition")&&c["transition"].isObject()))
                row["mappingStatus"]="unknown_transition";
            else if(a["kind"]=="image")row["mappingStatus"]="still_time_unknown";
            else if(auto m=nominal(c,a)){
                QJsonArray maps;
                for(auto authorized:sourceRanges_.value(aid)){
                    if(++work>1000000)return budgetFailure();
                    const auto overlap=intersect(m->source,authorized);if(!valid(overlap))continue;
                    if(++projectedMaps>50000)return budgetFailure();
                    QJsonObject mapped{{"sourceRange",json(overlap)},{"timelineSampleRange",sampleRangeJson(*m,overlap)},
                        {"sourceAnchorMs",m->source.start},{"timelineAnchorMs",m->timeline.start},
                        {"sourceSpanMs",m->sourceSpan},{"timelineSpanMs",m->timelineSpan}};
                    QJsonArray refs;QSet<QString> mappedAliases;
                    for(const auto&ref:qualified.value(aid)){
                        if(++work>1000000)return budgetFailure();
                        // A reference to a broader interval is not projected
                        // as though its contents had been clipped or observed.
                        if(!contains(overlap,ref.observedRange))continue;
                        const auto key=QJsonDocument(QJsonObject{{"asset",aid},{"ref",ref.storageReference},
                            {"range",json(ref.observedRange)}}).toJson(QJsonDocument::Compact);
                        auto alias=aliasByReference.value(key);
                        if(alias.isEmpty()){
                            alias=QString("source%1").arg(out.privateReferences.size());
                            aliasByReference.insert(key,alias);
                            out.privateReferences.append({alias,aid,ref.storageReference,ref.observedRange});
                        }
                        if(!mappedAliases.contains(alias)){
                            mappedAliases.insert(alias);
                            refs.append(QJsonObject{{"alias",alias},{"sourceRange",json(ref.observedRange)},
                                {"timelineSampleRange",sampleRangeJson(*m,ref.observedRange)}});
                        }
                    }
                    if(!refs.isEmpty())mapped["sourceEvidence"]=refs;
                    maps.append(mapped);
                }
                if(!maps.isEmpty()){
                    row["assetId"]=aid;row["mappingStatus"]="nominal_affine";row["sourceMappings"]=maps;
                }else row["mappingStatus"]="source_outside_authorized_range";
            }else row["mappingStatus"]="unknown_rate_or_bounds";
            rows.append(row);
        }
        out.current=true;out.payload={{"version",version},{"projectId",project_},{"revision",revision_},
            {"timeSemantics","half_open_nominal_metadata"},{"clips",rows}};
        return out;
    }
};
} // namespace TimelineUnderstandingProjection
