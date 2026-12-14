#pragma once
#include "sourceunderstanding.h"
#include <QHash>
#include <QJsonDocument>

// Versioned, read-only projection for a *new* host-authorized query over
// previously recognized source data. It does not change SourceUnderstanding
// v1 storage, query or publish semantics. A cache entry is not permission:
// the host MUST provide a freshly qualified Grant (current bytes, actual
// project/owner turn/asset row, current source/profile and permitted raw refs).
// No model-created grant, filesystem path or raw/chunk identity may leave here.
namespace SourceUnderstandingSlice {
using SourceUnderstanding::Grant;
using MultimodalEvidence::Range;
inline constexpr int version=1;
inline constexpr int maxSourceOrdinal=1000000;
inline constexpr qsizetype maxRawBytes=32*1024*1024;
inline constexpr qsizetype maxOutputBytes=2*1024*1024;
enum class Mode { Range, Search, Point, NearestVisual };
struct Request {
    Mode mode=Mode::Range;
    QJsonArray requestedRanges; // half-open source-ms intervals, sorted/non-overlapping
    qint64 pointMs=-1;
    QString lexical;
    int sourceOrdinal=0; // opaque host assignment for this query only
    // Only for Point: independently authorized context for complete speech
    // cues intersecting the point. Without it a point means exactly one ms.
    QJsonArray cueContext;
};
inline QJsonObject unavailable(){return {{"version",version},{"status","unavailable"}};}
inline QJsonArray jsonRanges(const QList<Range>&rs){
    QJsonArray result;
    for(const auto&r:rs)result.append(QJsonObject{{"startMs",r.a},{"endMs",r.b}});
    return result;
}
inline QList<Range> intersection(const QList<Range>&a,const QList<Range>&b){
    QList<Range> result;
    qsizetype i=0,j=0;
    while(i<a.size()&&j<b.size()){
        const Range r{qMax(a[i].a,b[j].a),qMin(a[i].b,b[j].b)};
        if(r.a<r.b){
            if(!result.isEmpty()&&result.last().b==r.a)result.last().b=r.b;
            else result.append(r);
        }
        if(a[i].b<b[j].b)++i;else ++j;
    }
    return result;
}
inline bool intersects(const QList<Range>&rs,Range r){
    return std::any_of(rs.cbegin(),rs.cend(),[r](Range x){return MultimodalEvidence::intersects(x,r);});
}
inline bool allContained(const QList<Range>&allowed,const QList<Range>&rs){
    return std::all_of(rs.cbegin(),rs.cend(),[&](Range r){return MultimodalEvidence::contains(allowed,r);});
}
inline bool pointIn(const QList<Range>&rs,qint64 at){
    return at<MultimodalEvidence::maxTime&&MultimodalEvidence::contains(rs,{at,at+1});
}
inline bool privateText(const QJsonValue&v,const QStringList&markers){
    static const QRegularExpression shape(QStringLiteral(
        R"rx((?i)(?:file://|https?://[^\s]+@|/(?:Users|home|private|tmp|var|Volumes)/|(?:^|[\s"'])/(?:[^\s/]+/)+[^\s]*|[a-z]:[\\/]|\\\\|[a-f0-9]{64}))rx"));
    if(v.isString())return shape.match(v.toString()).hasMatch()||v.toString().contains(QChar(0))||
        MultimodalEvidence::privateLiteral(v,markers);
    if(v.isArray())for(const auto&x:v.toArray()){if(privateText(x,markers))return true;}
    if(v.isObject()){
        const auto o=v.toObject();
        for(auto it=o.begin();it!=o.end();++it)if(privateText(it.value(),markers))return true;
    }
    return false;
}
inline bool frameTimeCurrent(const QJsonObject&f){
    qint64 at;
    if(!MultimodalEvidence::number(f["sampleMs"],at)||at>=MultimodalEvidence::maxTime)return false;
    const auto t=f["timestamp"].toObject();
    if(t["status"]=="unavailable")return t.size()==1;
    qint64 pts,n,d,e=0;
    constexpr qint64 safeJson=9007199254740991LL;
    if(t["status"]!="exact"||t.size()!=(t.contains("epoch")?5:4)||
       !MultimodalEvidence::number(t["pts"],pts,safeJson)||
       !MultimodalEvidence::number(t["timeBaseNumerator"],n,1000000000)||n==0||
       !MultimodalEvidence::number(t["timeBaseDenominator"],d,1000000000)||d==0||
       (t.contains("epoch")&&!MultimodalEvidence::number(t["epoch"],e,safeJson))||e||
       pts>std::numeric_limits<qint64>::max()/n/1000)return false;
    return pts*n*1000/d==at;
}
// Independently reconstruct the stored compact chunk from its immutable raw
// receipt. Checking chunk/index hashes alone would accept a forged index and
// a different, self-consistent compact chunk referencing valid raw evidence.
inline bool reconstruct(const Grant&g,const QString&ref,const QJsonObject&raw,Range t,const QJsonObject&candidate){
    const auto audio=raw["audio"].toObject();
    if(audio["status"]=="cancelled"||audio["status"]=="source_changed")return false;
    const auto fusion=MultimodalEvidence::build(raw,jsonRanges({t}),0);
    if(fusion["status"]!="observations_only"||
       MultimodalEvidence::privateLiteral(fusion,{g.digest,ref})||
       (g.profile["videoStream"].isNull()&&!fusion["frames"].toArray().isEmpty())||
       (g.profile["audioStream"].isNull()&&!fusion["speech"].toArray().isEmpty()))return false;
    const auto rawFrames=raw["segments"].toArray(),compactFrames=fusion["frames"].toArray();
    if(rawFrames.size()!=compactFrames.size())return false;
    for(qsizetype i=0;i<rawFrames.size();++i){
        const auto source=rawFrames.at(i).toObject(),f=compactFrames.at(i).toObject();
        const auto identity=source["visualSampleIdentity"].toObject();
        // New scope pilot accepts only actual decoded sample receipts,
        // not legacy observations without a declared JPEG identity. An
        // unavailable native rational timestamp remains explicitly unknown.
        if(!source["visualSampleIdentity"].isObject()||identity.size()!=2||
           !MultimodalEvidence::frameDigest(identity["jpegSha256"])||
           !identity["timestamp"].isObject()||identity["timestamp"]!=f["timestamp"]||
           !frameTimeCurrent(f))return false;
    }
    QJsonArray levels,speakers;
    if((!audio["levels"].isUndefined()&&!audio["levels"].isArray())||
       (!audio["speakers"].isUndefined()&&!audio["speakers"].isArray())||
       !SourceUnderstanding::boundedLevels(audio["levels"].toArray(),t,levels)||
       !SourceUnderstanding::boundedSpeakers(audio["speakers"].toArray(),t,speakers)||
       (g.profile["audioStream"].isNull()&&(!levels.isEmpty()||!speakers.isEmpty())))return false;
    const QSet<QString> statuses{"transcribed","silence","no_clear_words","no_audio_track","unavailable"};
    const QSet<QString> speakerStatuses{"estimated","silence","separate_windows","uncertain"};
    const auto state=audio["status"].toString(),speakerState=audio["speakerStatus"].toString();
    const QJsonObject expected{{"version",SourceUnderstanding::version},{"digest",g.digest},{"profile",g.profile},
        {"rawRef",ref},{"startMs",t.a},{"endMs",t.b},{"fusion",fusion},{"metrics",levels},{"speakers",speakers},
        {"audioStatus",statuses.contains(state)?state:QString("unknown")},
        {"diarizationStatus",speakerStatuses.contains(speakerState)?speakerState:QString("unknown")}};
    return expected==candidate;
}
// A selected-batch host supplies exact chunk/ref/span tuples from its sealed
// catalogue receipts, never from the global index or a caller's prompt.
// The index remains a validated existence proof; unrelated rows are only
// metadata and do not participate in overlap or payload loading.
struct ScopedChunk { QString rawRef; Range interval; };
using ScopedChunks=QHash<QString,ScopedChunk>;
inline bool indexMatchesScope(const QJsonObject&index,const ScopedChunks&scope,const QSet<QString>&rawRefs,
                              const QList<Range>&ranges){
    const auto rows=index["chunks"].toArray();
    if(scope.isEmpty()||scope.size()>SourceUnderstanding::maxChunks||scope.size()!=rawRefs.size()||
       index["version"]!=SourceUnderstanding::version||!index["chunks"].isArray()||
       rows.size()>SourceUnderstanding::maxChunks)return false;
    QSet<QString> seen,found,raws;
    for(auto v:rows){
        const auto row=v.toObject();const auto cid=row["id"].toString();Range interval;
        if(!v.isObject()||row.size()!=3||!SourceUnderstanding::fingerprint(cid)||
           !MultimodalEvidence::span(row,interval)||seen.contains(cid))return false;
        seen.insert(cid);
        const auto exact=scope.constFind(cid);
        if(exact==scope.cend())continue;
        if(exact->interval.a!=interval.a||exact->interval.b!=interval.b||
           !intersects(ranges,interval)||!rawRefs.contains(exact->rawRef)||raws.contains(exact->rawRef))return false;
        for(const auto&other:found){
            const auto known=scope.value(other).interval;
            const Range common{qMax(known.a,interval.a),qMin(known.b,interval.b)};
            if(common.a<common.b&&intersects(ranges,common))return false;
        }
        raws.insert(exact->rawRef);found.insert(cid);
    }
    return found.size()==scope.size()&&raws==rawRefs;
}
inline QJsonObject queryImpl(Store&db,const Grant&g,const Request&q,const ScopedChunks*scope){
    QList<Range> allowed,requested,context;
    if(!SourceUnderstanding::grantValid(g,allowed)||q.sourceOrdinal<0||q.sourceOrdinal>maxSourceOrdinal||
       !SourceUnderstanding::parseRanges(q.requestedRanges,requested))return unavailable();
    const bool point=q.mode==Mode::Point,nearest=q.mode==Mode::NearestVisual,search=q.mode==Mode::Search;
    if(!point&&!nearest&&!search&&q.mode!=Mode::Range)return unavailable();
    if(search?(q.lexical.trimmed().isEmpty()||q.lexical.size()>128):!q.lexical.isEmpty())return unavailable();
    if(point||nearest){
        if(requested.size()!=1||q.pointMs<0||q.pointMs>=MultimodalEvidence::maxTime||
           !allContained(allowed,requested)||!pointIn(requested,q.pointMs))return unavailable();
        if(point&&(requested[0].a!=q.pointMs||requested[0].b!=q.pointMs+1))return unavailable();
    }else if(q.pointMs!=-1)return unavailable();
    if(!q.cueContext.isEmpty()){
        if(!point||!SourceUnderstanding::parseRanges(q.cueContext,context)||
           !allContained(allowed,context)||context.size()!=1||!pointIn(context,q.pointMs))return unavailable();
    }
    const auto effective=intersection(requested,allowed);
    if(effective.isEmpty()||effective.size()>MultimodalEvidence::maxRangeCount)return unavailable();
    const auto cueRanges=context.isEmpty()?effective:context;
    const auto indexId=SourceUnderstanding::indexKey(g);
    const auto index=db.get(SourceUnderstanding::indexSpace,indexId);
    const auto indexRows=index["chunks"].toArray();
    if(!index.isEmpty()&&(index["version"]!=SourceUnderstanding::version||!index["chunks"].isArray()||
       indexRows.size()>SourceUnderstanding::maxChunks))return unavailable();
    if(scope&&(q.mode!=Mode::Range||q.requestedRanges!=g.allowedRanges||
       !indexMatchesScope(index,*scope,g.currentRawRefs,effective)||!g.current()))return unavailable();
    struct Chunk{Range t;QString id;QJsonObject data;};
    QList<Chunk> chunks;
    QStringList markers{g.digest,g.project,g.owner,g.asset,indexId};
    for(auto it=g.profile.begin();it!=g.profile.end();++it)if(it.value().isString())markers.append(it.value().toString());
    qsizetype bytes=0;
    QSet<QString> seen;
    for(const auto&v:indexRows){
        const auto item=v.toObject();Range t;
        const auto id=item["id"].toString();
        if(!v.isObject()||item.size()!=3||!SourceUnderstanding::fingerprint(id)||
           !MultimodalEvidence::span(item,t)||seen.contains(id))return unavailable();
        seen.insert(id);
        // An explicit context can authorize a complete intersecting speech
        // cue, but a cue MUST intersect the one-ms point. No other modality
        // is broadened by the context.
        if(!intersects(effective,t)||(scope&&!scope->contains(id)))continue;
        if(scope&&!g.current())return unavailable();
        const auto chunk=db.get(SourceUnderstanding::chunkSpace,id);
        if(chunk.isEmpty()||SourceUnderstanding::hash(chunk)!=id||chunk["version"]!=SourceUnderstanding::version||
           chunk["digest"]!=g.digest||chunk["profile"]!=g.profile||
           chunk["startMs"]!=item["startMs"]||chunk["endMs"]!=item["endMs"])return unavailable();
        const auto ref=chunk["rawRef"].toString();
        // Do not read raw content when its exact receipt was not freshly
        // granted; unrelated/stale raw refs grant no observation rights.
        if(scope&&scope->value(id).rawRef!=ref)return unavailable();
        if(!g.currentRawRefs.contains(ref))continue;
        QJsonObject raw;
        if(!SourceUnderstanding::rawCurrent(db,g,ref,raw))return unavailable();
        const auto rawBytes=QJsonDocument(raw).toJson(QJsonDocument::Compact).size();
        const auto chunkBytes=QJsonDocument(chunk).toJson(QJsonDocument::Compact).size();
        if(rawBytes>maxRawBytes-bytes||chunkBytes>maxRawBytes-bytes-rawBytes)return unavailable();
        bytes+=rawBytes+chunkBytes;
        if(!reconstruct(g,ref,raw,t,chunk))return unavailable();
        markers.append(id);markers.append(ref);
        for(auto k:{"path","fileName","contentId"})markers.append(raw[k].toString());
        for(const auto&r:raw["audio"].toObject()["speakers"].toArray())markers.append(r.toObject()["speaker"].toString());
        for(const auto&r:raw["segments"].toArray()){
            const auto row=r.toObject();
            markers.append(row["visualProvider"].toString());
            markers.append(row["visualObservation"].toObject()["frameId"].toString());
            markers.append(row["visualSampleIdentity"].toObject()["jpegSha256"].toString());
        }
        chunks.append({t,id,chunk});
    }
    std::sort(chunks.begin(),chunks.end(),[](const auto&a,const auto&b){return a.t.a<b.t.a;});
    // Conflicting eligible snapshots are not arbitrarily selected, even
    // when each is individually immutable. Caller must grant one current
    // nonoverlapping set. Overlap outside a disjoint query is irrelevant.
    for(qsizetype i=0;i<chunks.size();++i)for(qsizetype j=i+1;j<chunks.size();++j){
        const Range common{qMax(chunks[i].t.a,chunks[j].t.a),qMin(chunks[i].t.b,chunks[j].t.b)};
        if(common.a<common.b&&intersects(effective,common))return unavailable();
    }
    QJsonArray frames,speech,metrics,speakers,links;
    QJsonObject nearestRow;
    qint64 nearestDistance=std::numeric_limits<qint64>::max();
    const auto matches=[&](const QString&s){return !search||s.contains(q.lexical,Qt::CaseInsensitive);};
    bool exceeded=false;
    const auto append=[&](QJsonArray&rows,QJsonObject row){
        if(rows.size()>=SourceUnderstanding::maxRows){exceeded=true;return;}
        row["id"]=int(rows.size());rows.append(row);
    };
    int speakerOrdinal=0;
    for(const auto&chunk:chunks){
        const auto c=chunk.data,fusion=c["fusion"].toObject();
        QHash<int,int> frameMap,speechMap;
        QHash<QString,int> speakerMap; // estimated labels are local to one chunk
        for(const auto&v:fusion["frames"].toArray()){
            auto f=v.toObject();const auto at=f["sampleMs"].toInteger();
            if(!pointIn(effective,at))continue;
            QString hay=f["scene"].toString();
            for(const auto&e:f["events"].toArray())hay+=" "+e.toString();
            for(const auto&e:f["visibleText"].toArray())hay+=" "+e.toObject()["text"].toString();
            if(!matches(hay))continue;
            const auto oldId=f["id"].toInt();
            if(nearest){
                const auto distance=qAbs(at-q.pointMs);
                if(distance<nearestDistance||(distance==nearestDistance&&at<nearestRow["sampleMs"].toInteger())){
                    nearestDistance=distance;nearestRow=f;
                }
            }else{
                frameMap.insert(oldId,int(frames.size()));append(frames,f);
            }
        }
        if(nearest)continue;
        for(const auto&v:fusion["speech"].toArray()){
            auto row=v.toObject();Range t;
            if(!MultimodalEvidence::span(row,t)||!intersects(effective,t)||
               !MultimodalEvidence::contains(cueRanges,t)||!matches(row["text"].toString()))continue;
            const auto oldId=row["id"].toInt();
            if(point){row["overlapsPoint"]=true;row["timingInterpretation"]="intersecting_cue_not_word_at_exact_ms";}
            speechMap.insert(oldId,int(speech.size()));append(speech,row);
        }
        for(const auto&v:c["metrics"].toArray()){
            const auto row=v.toObject();Range t;
            if(!search&&MultimodalEvidence::span(row,t)&&MultimodalEvidence::contains(effective,t))append(metrics,row);
        }
        for(const auto&v:c["speakers"].toArray()){
            auto row=v.toObject();Range t;
            // Do not expose raw diarization labels; lexical speaker search
            // requires a future explicit local alias contract, not raw IDs.
            if(search||!MultimodalEvidence::span(row,t)||!MultimodalEvidence::contains(effective,t))continue;
            const auto label=row["speaker"].toString();
            if(!speakerMap.contains(label))speakerMap[label]=speakerOrdinal++;
            row["speaker"]=speakerMap.value(label);
            append(speakers,row);
        }
        for(const auto&v:fusion["links"].toArray()){
            auto link=v.toObject();
            const auto sid=link["speech"].toInt();
            if(!speechMap.contains(sid))continue;
            bool complete=true;
            for(const auto&key:{"matchingSamples","reviewSamples"}){
                QJsonArray remapped;
                for(const auto&e:link[key].toArray()){
                    auto ref=e.toObject();const auto old=ref["frame"].toInt();
                    if(!frameMap.contains(old)){complete=false;break;}
                    ref["frame"]=frameMap.value(old);remapped.append(ref);
                }
                if(!complete)break;
                link[key]=remapped;
            }
            // Keep the exact original relation, and only if all matching
            // and review rows survived. Never recompute/promote a candidate
            // from a subset that might conceal a contradictory caption.
            if(complete){link["speech"]=speechMap.value(sid);append(links,link);}
        }
    }
    if(exceeded||db.get(SourceUnderstanding::indexSpace,indexId)!=index||!g.current())return unavailable();
    const bool hasRows=!nearestRow.isEmpty()||!frames.isEmpty()||!speech.isEmpty()||!metrics.isEmpty()||!speakers.isEmpty();
    QJsonObject out{{"version",version},{"status",hasRows?"observations_only":"unknown"},{"source",q.sourceOrdinal},
        {"requestedRanges",jsonRanges(effective)},{"scopeRestricted",!allContained(allowed,requested)},{"frames",frames},{"speech",speech},{"metrics",metrics},
        {"speakers",speakers},{"links",links},{"unsampledTime","unknown"},{"recommendationsOnly",true},
        {"visualCoverage",frames.isEmpty()&&nearestRow.isEmpty()?"no_samples_or_unavailable":"sample_points_only"},
        {"speechCoverage",speech.isEmpty()?"no_cues_or_unavailable":"observed_cue_intervals_only"},
        {"metricCoverage",metrics.isEmpty()?"no_metrics_or_unavailable":"observed_complete_intervals_only"},
        {"speakerCoverage",speakers.isEmpty()?"no_speaker_rows_or_unavailable":"estimated_complete_intervals_only"}};
    if(!nearestRow.isEmpty()){
        nearestRow["id"]=0;nearestRow["distanceMs"]=nearestDistance;
        nearestRow["coverage"]="nearest_sample_not_continuous";out["nearestVisual"]=nearestRow;
    }
    if(!context.isEmpty())out["speechContextRanges"]=jsonRanges(context);
    if(privateText(out,markers)||QJsonDocument(out).toJson(QJsonDocument::Compact).size()>maxOutputBytes||!g.current())
        return unavailable();
    return out;
}
inline QJsonObject query(Store&db,const Grant&g,const Request&q){return queryImpl(db,g,q,nullptr);}
inline QJsonObject querySelected(Store&db,const Grant&g,const Request&q,const ScopedChunks&scope){
    return queryImpl(db,g,q,&scope);
}
} // namespace SourceUnderstandingSlice
