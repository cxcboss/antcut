#pragma once
#include "sourceanalysis.h"
#include "multimodalevidence.h"
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QList>
#include <functional>
#include <stdexcept>

namespace SourceUnderstanding {
using MultimodalEvidence::Range;
inline const QString chunkSpace="sourceUnderstanding/v1/chunks",
    indexSpace="sourceUnderstanding/v1/current", hypothesisSpace="sourceUnderstanding/v1/hypotheses";
inline constexpr int version=1,maxChunks=128,maxRows=4096;
inline QString hash(const QJsonObject &o){
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(o).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
}
inline bool fingerprint(const QString &s){
    static const QRegularExpression p("^[0-9a-f]{64}$");
    return p.match(s).hasMatch();
}
inline bool profileValid(const QJsonObject&p) {
    // These fingerprints MUST be prepared from non-secret host configuration.
    // Do not hash API tokens or store arbitrary provider connection objects.
    if(p.size()!=17||p["version"]!=version)return false;
    for(const auto *key:{"decoderFingerprint","samplingFingerprint","visualFingerprint",
                        "asrFingerprint","asrParamsFingerprint","diarizerFingerprint","resampleFingerprint","streamDescriptorFingerprint"})
        if(!p[key].isString()||!fingerprint(p[key].toString()))return false;
    for(const auto *kind:{"video","audio"}){
        const QString k=QString::fromLatin1(kind);qint64 stream,num,den;
        const auto st=p[k+"Stream"],n=p[k+"TimebaseNumerator"],d=p[k+"TimebaseDenominator"],offset=p[k+"StartOffsetMs"];
        if(st.isNull()){if(!n.isNull()||!d.isNull()||!offset.isNull())return false;}
        else if(!MultimodalEvidence::number(st,stream,1000000000)||
                !MultimodalEvidence::number(n,num,1000000000)||num==0||
                !MultimodalEvidence::number(d,den,1000000000)||den==0||!offset.isDouble()||
                !std::isfinite(offset.toDouble())||std::abs(offset.toDouble())>MultimodalEvidence::maxTime||std::floor(offset.toDouble())!=offset.toDouble())return false;
    }
    if(p["videoStream"].isNull()&&p["audioStream"].isNull())return false;
    return true;
}
inline bool parseRanges(const QJsonArray&a,QList<Range>&out){
    if(a.isEmpty()||a.size()>MultimodalEvidence::maxRangeCount)return false;
    for(const auto &v:a){
        Range r;
        if(!v.isObject()||!MultimodalEvidence::span(v.toObject(),r)||
           (!out.isEmpty()&&r.a<out.last().b))return false;
        if(!out.isEmpty()&&r.a==out.last().b)out.last().b=r.b;else out.append(r);
    }
    return true;
}
struct Grant{
    QString project,owner,asset,digest;
    QJsonObject profile;
    QJsonArray allowedRanges;
    QSet<QString> currentRawRefs; // freshly authorized immutable snapshots
    // Mandatory host validation of current bytes, scope, model config and authority.
    // This callback is not replaced by a persistent digest match.
    std::function<bool()> current;
};
inline bool grantValid(const Grant&g,QList<Range>&ranges){
    return !g.project.isEmpty()&&!g.owner.isEmpty()&&!g.asset.isEmpty()&&
        fingerprint(g.digest)&&profileValid(g.profile)&&parseRanges(g.allowedRanges,ranges)&&
        g.currentRawRefs.size()<=maxChunks&&g.current&&g.current();
}
inline QString indexKey(const Grant&g){
    return hash({{"digest",g.digest},{"profile",g.profile}});
}
inline bool rawCurrent(Store&db,const Grant&g,const QString&ref,QJsonObject&raw){
    if(!g.currentRawRefs.contains(ref)||!ref.startsWith(g.digest+"/"))return false;
    raw=db.get(SourceAnalysis::dataSpace,ref);
    return !raw.isEmpty()&&ref==g.digest+"/"+hash(raw);
}
inline QJsonObject unavailable(){return {{"version",version},{"status","unavailable"}};}
inline bool boundedLevels(const QJsonArray&rows,Range chunk,QJsonArray&out){
    if(rows.size()>maxRows)return false;
    for(const auto&v:rows){
        const auto r=v.toObject();Range t;
        if(!v.isObject()||!MultimodalEvidence::span(r,t)||t.a<chunk.a||t.b>chunk.b||
           !r["rmsDbfs"].isDouble()||!r["peakDbfs"].isDouble())return false;
        double rms=r["rmsDbfs"].toDouble(),peak=r["peakDbfs"].toDouble();
        if(!std::isfinite(rms)||!std::isfinite(peak)||rms< -120||peak>0||rms>peak)return false;
        out.append(QJsonObject{{"startMs",t.a},{"endMs",t.b},{"rmsDbfs",rms},{"peakDbfs",peak},{"origin","decoded_audio_metric"}});
    }
    return true;
}
inline bool boundedSpeakers(const QJsonArray&rows,Range chunk,QJsonArray&out){
    if(rows.size()>maxRows)return false;
    QSet<QString> labels;
    for(const auto&v:rows){
        const auto r=v.toObject();Range t;
        if(!v.isObject()||!MultimodalEvidence::span(r,t)||t.a<chunk.a||t.b>chunk.b||
           !MultimodalEvidence::opaque(r["speaker"]))return false;
        labels.insert(r["speaker"].toString());
        out.append(QJsonObject{{"startMs",t.a},{"endMs",t.b},{"speaker",r["speaker"]},{"origin","estimated_diarization"}});
    }
    return true;
}
// Publication uses the exact immutable raw observation already stored by
// SourceAnalysis. A caller must first independently validate decoded sample
// membership, stream/timebase, provider profile, and source freshness.
inline QString publish(Store&db,const Grant&g,const QString&ref,const QJsonObject&requested){
    QList<Range> allowed;Range chunk;
    if(!grantValid(g,allowed)||!MultimodalEvidence::span(requested,chunk)||!MultimodalEvidence::contains(allowed,chunk))return {};
    QString result;
    db.transaction([&]{
        if(!g.current())throw StoreError("source authorization changed");
        QJsonObject raw;
        if(!rawCurrent(db,g,ref,raw))return;
        const auto audio=raw["audio"].toObject();
        if(audio["status"]=="cancelled"||audio["status"]=="source_changed")return;
        const auto scope=QJsonArray{QJsonObject{{"startMs",chunk.a},{"endMs",chunk.b}}};
        const auto fusion=MultimodalEvidence::build(raw,scope,0);
        if(fusion["status"]!="observations_only"||MultimodalEvidence::privateLiteral(fusion,QStringList{g.digest,ref}))return;
        if((g.profile["videoStream"].isNull()&&!fusion["frames"].toArray().isEmpty())||
           (g.profile["audioStream"].isNull()&&!fusion["speech"].toArray().isEmpty()))return;
        QJsonArray levels,speakers;
        if((!audio["levels"].isUndefined()&&!audio["levels"].isArray())||
           (!audio["speakers"].isUndefined()&&!audio["speakers"].isArray())||
           !boundedLevels(audio["levels"].toArray(),chunk,levels)||
           !boundedSpeakers(audio["speakers"].toArray(),chunk,speakers)||
           (g.profile["audioStream"].isNull()&&(!levels.isEmpty()||!speakers.isEmpty())))return;
        const auto status=audio["status"].toString();
        const QSet<QString> statuses{"transcribed","silence","no_clear_words","no_audio_track","unavailable"};
        const QSet<QString> speakerStatuses{"estimated","silence","separate_windows","uncertain"};
        const QJsonObject compact{{"version",version},{"digest",g.digest},{"profile",g.profile},{"rawRef",ref},
            {"startMs",chunk.a},{"endMs",chunk.b},{"fusion",fusion},{"metrics",levels},{"speakers",speakers},
            {"audioStatus",statuses.contains(status)?status:QString("unknown")},
            {"diarizationStatus",speakerStatuses.contains(audio["speakerStatus"].toString())?audio["speakerStatus"]:QJsonValue("unknown")}};
        const auto id=hash(compact),idx=indexKey(g);
        const auto old=db.get(chunkSpace,id);
        if(!old.isEmpty()&&old!=compact)throw StoreError("immutable chunk conflict");
        auto index=db.get(indexSpace,idx);auto rows=index["chunks"].toArray();QJsonArray updated;
        for(const auto&v:rows){
            const auto item=v.toObject();Range t;
            if(!MultimodalEvidence::span(item,t))throw StoreError("invalid chunk index");
            if(item["id"]==id)continue;
            updated.append(item);
        }
        if(updated.size()>=maxChunks)throw StoreError("too many understanding chunks");
        updated.append(QJsonObject{{"id",id},{"startMs",chunk.a},{"endMs",chunk.b}});
        if(old.isEmpty())db.put(chunkSpace,id,compact);
        db.put(indexSpace,idx,{{"version",version},{"chunks",updated}});
        if(!g.current())throw StoreError("source authorization changed");
        result=id;
    });
    return result;
}
inline QList<QJsonObject> records(Store&db,const Grant&g,const QList<Range>&allowed){
    QList<QJsonObject> result;
    const auto index=db.get(indexSpace,indexKey(g));
    if(index["version"]!=version||index["chunks"].toArray().size()>maxChunks)return result;
    for(const auto&v:index["chunks"].toArray()){
        const auto i=v.toObject(); const auto id=i["id"].toString(); const auto r=db.get(chunkSpace,id);
        QJsonObject raw;Range t;
        if(!fingerprint(id)||hash(r)!=id||r["version"]!=version||r["digest"]!=g.digest||
           r["profile"]!=g.profile||!rawCurrent(db,g,r["rawRef"].toString(),raw)||
           !MultimodalEvidence::span(r,t)||!MultimodalEvidence::contains(allowed,t)||
           i["startMs"]!=r["startMs"]||i["endMs"]!=r["endMs"])continue;
        auto row=r; row["privateChunkId"]=id;result.append(row);
    }
    std::sort(result.begin(),result.end(),[](const auto&a,const auto&b){return a["startMs"].toInteger()<b["startMs"].toInteger();});
    // Multiple authorized overlapping raw refs are ambiguous; never choose
    // one based on insertion order or silently expose duplicate observations.
    for(qsizetype i=1;i<result.size();++i)
        if(result[i]["startMs"].toInteger()<result[i-1]["endMs"].toInteger())return {};
    return result;
}
enum class Mode { Point, Range, Search };
struct Query{Mode mode; qint64 startMs,endMs; QString lexical; int sourceOrdinal=0;};
inline QJsonObject query(Store&db,const Grant&g,const Query&q){
    QList<Range> allowed;
    if(!grantValid(g,allowed)||q.sourceOrdinal<0||q.startMs<0||q.startMs>=MultimodalEvidence::maxTime)return unavailable();
    const Range requested{q.startMs,q.mode==Mode::Point?q.startMs+1:q.endMs};
    if(requested.b<=requested.a||!MultimodalEvidence::contains(allowed,requested)||
       (q.mode==Mode::Search&&(q.lexical.trimmed().isEmpty()||q.lexical.size()>128)))return unavailable();
    const auto chunks=records(db,g,allowed);
    QJsonArray speech,metrics,speakers,frames,coverage,linkRows;
    QJsonObject nearest; qint64 best=std::numeric_limits<qint64>::max();
    int chunkOrdinal=0;bool truncated=false,partialCues=false;
    const auto matches=[&](QString text){return q.mode!=Mode::Search||text.contains(q.lexical,Qt::CaseInsensitive);};
    const auto append=[&](QJsonArray &array,QJsonObject row){if(array.size()>=maxRows){truncated=true;return false;}array.append(row);return true;};
    for(const auto&c:chunks){
        Range t;MultimodalEvidence::span(c,t);
        const int ci=chunkOrdinal++;
        if(!MultimodalEvidence::intersects(t,requested))continue;
        append(coverage,{{"startMs",qMax(t.a,requested.a)},{"endMs",qMin(t.b,requested.b)},
            {"audioStatus",c["audioStatus"]},{"diarizationStatus",c["diarizationStatus"]},{"visualCoverage",c["fusion"].toObject()["visualCoverage"]}});
        const auto fusion=c["fusion"].toObject();
        QSet<int> visibleSpeech,visibleFrame;
        for(const auto&v:fusion["frames"].toArray()){
            auto f=v.toObject();const auto at=f["sampleMs"].toInteger();QString all=f["scene"].toString();
            for(const auto&e:f["events"].toArray())all+=" "+e.toString();
            for(const auto&e:f["visibleText"].toArray())all+=" "+e.toObject()["text"].toString();
            f["chunk"]=ci;
            if(q.mode==Mode::Point){
                const auto distance=qAbs(at-q.startMs);
                if(distance<best){best=distance;nearest=f;nearest["distanceMs"]=distance;}
            }else if(at>=requested.a&&at<requested.b&&matches(all)){
                if(append(frames,f))visibleFrame.insert(f["id"].toInt());
            }
        }
        for(const auto&pair:{qMakePair(QString("speech"),fusion["speech"].toArray()),
                              qMakePair(QString("metrics"),c["metrics"].toArray()),
                              qMakePair(QString("speakers"),c["speakers"].toArray())}){
            for(const auto&v:pair.second){
                auto row=v.toObject();Range r;
                if(!MultimodalEvidence::span(row,r)||!MultimodalEvidence::intersects(r,requested))continue;
                // A point asks for the intersecting actual cue, not a 1ms
                // transcript excerpt. Only an entirely authorized cue may
                // carry its literal; its verified interval is retained.
                if(!MultimodalEvidence::contains(allowed,r)){partialCues=true;continue;}
                if(q.mode==Mode::Point){
                    row["overlapsPoint"]=true;
                    if(pair.first=="speech")row["timingInterpretation"]="intersecting_cue_not_word_at_exact_ms";
                }else if(r.a<requested.a||r.b>requested.b){
                    partialCues=true;continue;
                }
                if(q.mode==Mode::Search&&!matches(row["text"].toString()+" "+row["speaker"].toString()))continue;
                row["chunk"]=ci;
                if(pair.first=="speech"){if(append(speech,row))visibleSpeech.insert(row["id"].toInt());}
                else if(pair.first=="metrics")append(metrics,row);
                else append(speakers,row);
            }
        }
        // Links are only returned if all referenced observations are in this
        // result; a projected subset must not imply missing evidence.
        for(const auto&v:fusion["links"].toArray()){
            auto link=v.toObject(); if(!visibleSpeech.contains(link["speech"].toInt()))continue;
            bool all=true;
            for(const auto&key:{"matchingSamples","reviewSamples"})
                for(const auto&e:link[key].toArray())if(!visibleFrame.contains(e.toObject()["frame"].toInt()))all=false;
            if(all){link["chunk"]=ci;append(linkRows,link);}
        }
    }
    if(!g.current())return unavailable();
    QJsonObject out{{"version",version},{"status",coverage.isEmpty()?"unknown":"observations_only"},{"source",q.sourceOrdinal},
        {"frames",frames},{"speech",speech},{"metrics",metrics},{"speakers",speakers},{"links",linkRows},
        {"analyzedChunkIntersections",coverage},{"missingCoverage","unknown"},{"partialCuesOmitted",partialCues},{"truncated",truncated}};
    if(!nearest.isEmpty()){nearest["coverage"]="nearest_sample_not_continuous";out["nearestVisual"]=nearest;}
    return out;
}
// Derived claims never replace source facts. References are host-private,
// immutable chunk IDs and must be current under the same grant.
inline QString appendHypothesis(Store&db,const Grant&g,const QString&chunkId,QString evidenceKind,int evidenceOrdinal,QString statement){
    QList<Range> allowed;
    if(!grantValid(g,allowed)||statement.trimmed().isEmpty()||statement.size()>2000)return {};
    bool found=false;
    if(evidenceOrdinal<0||(evidenceKind!="frames"&&evidenceKind!="speech"&&evidenceKind!="metrics"&&evidenceKind!="speakers"))return {};
    for(const auto&r:records(db,g,allowed))if(r["privateChunkId"]==chunkId){
        const auto arr=(evidenceKind=="frames"||evidenceKind=="speech"?r["fusion"].toObject():r)[evidenceKind].toArray();
        found=evidenceOrdinal<arr.size();
    }
    if(!found)return {};
    QString id;
    db.transaction([&]{
        if(!g.current())throw StoreError("source authorization changed");
        const QJsonObject h{{"version",version},{"kind","derived_hypothesis_not_fact"},{"scope",hash({{"project",g.project},{"owner",g.owner},{"asset",g.asset},{"source",indexKey(g)}})},
            {"chunk",chunkId},{"evidenceKind",evidenceKind},{"evidenceOrdinal",evidenceOrdinal},{"statement",statement}};
        id=hash(h);const auto old=db.get(hypothesisSpace,id);
        if(!old.isEmpty()&&old!=h)throw StoreError("immutable hypothesis conflict");
        if(old.isEmpty())db.put(hypothesisSpace,id,h);
        if(!g.current())throw StoreError("source authorization changed");
    });
    return id;
}
}
