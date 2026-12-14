#pragma once
#include "sourceunderstanding.h"
#include <QHash>

namespace SourceUnderstandingSpeakerLink {
// Read-only request projection, never a stored v1 chunk transformation.
// Caller must independently qualify immutable raw/current grant via the
// SourceUnderstandingSlice host boundary. A raw receipt is not permission.
// Each visible row is the exact already-authorized request projection;
// originalOrdinal is the index within this chunk's immutable raw audio.
using MultimodalEvidence::Range;
struct VisibleRow { int originalOrdinal=-1; QJsonObject row; };
struct QualifiedChunk {
    Range span;
    QJsonObject rawAudio;
    QJsonArray speechRanges;  // complete cue scope (point context if granted)
    QJsonArray speakerRanges; // actual visible estimated speaker intervals
    QList<VisibleRow> speech,speakers;
};
inline QJsonObject unavailable(){return {{"version",1},{"status","unavailable"}};}
inline bool nativeLabel(const QJsonValue&v){
    // Native AudioTiming::speakerTurns assigns anonymous window-cluster
    // labels, not person names. Only the independently estimated single
    // window can be linked here. Multi-window identity is unqualified.
    static const QRegularExpression shape("^1-[1-9][0-9]{0,5}$");
    return v.isString()&&shape.match(v.toString()).hasMatch();
}
inline qint64 overlap(Range a,Range b){return qMax<qint64>(0,qMin(a.b,b.b)-qMax(a.a,b.a));}
inline bool exactSpeech(const QJsonObject&v,const QJsonObject&expected){
    for(const auto *k:{"startMs","endMs","text","origin","uncertain","status"})
        if(v.value(k)!=expected.value(k))return false;
    return true;
}
// Return only request-local speech ID -> request-local speaker alias.
// Visible speaker aliases may recur within one chunk for the same native
// label, but must never denote a different label or cross chunk identity.
// All overlap/conflict checks use complete immutable raw turns, not just the
// visible projection. Omitted evidence must not turn ambiguity into a link.
inline QJsonObject project(const QList<QualifiedChunk>&chunks){
    if(chunks.size()>SourceUnderstanding::maxChunks)return unavailable();
    QJsonArray links;QSet<qint64> speechIds,turnIds,aliases;
    qint64 lastEnd=-1;
    qsizetype seenSpeech=0,seenTurns=0;
    for(const auto&c:chunks){
        if(c.span.a<0||c.span.b<=c.span.a||c.span.b>MultimodalEvidence::maxTime||c.span.a<lastEnd||
           c.speech.size()>SourceUnderstanding::maxRows-seenSpeech||
           c.speakers.size()>SourceUnderstanding::maxRows-seenTurns)
            return unavailable();
        lastEnd=c.span.b;seenSpeech+=c.speech.size();seenTurns+=c.speakers.size();
        QList<Range> speechRanges,speakerRanges;
        if((!c.speechRanges.isEmpty()&&!SourceUnderstanding::parseRanges(c.speechRanges,speechRanges))||
           (!c.speakerRanges.isEmpty()&&!SourceUnderstanding::parseRanges(c.speakerRanges,speakerRanges)))
            return unavailable();
        const QJsonArray range{QJsonObject{{"startMs",c.span.a},{"endMs",c.span.b}}};
        const auto raw=c.rawAudio.value("speech").toArray(),turns=c.rawAudio.value("speakers").toArray();
        const auto compact=MultimodalEvidence::build({{"audio",c.rawAudio}},range,0);
        const auto projectedSpeech=compact.value("speech").toArray();
        QJsonArray estimatedTurns;
        if(compact.value("status")!="observations_only"||raw.size()!=projectedSpeech.size()||
           (!c.rawAudio.value("speakers").isUndefined()&&!c.rawAudio.value("speakers").isArray())||
           !SourceUnderstanding::boundedSpeakers(turns,c.span,estimatedTurns))return unavailable();
        QHash<QString,qint64> aliasMap;QHash<qint64,QString> reverseMap;
        QSet<int> visibleTurnOrdinals,visibleCueOrdinals;
        QSet<QString> rawLabels;
        bool labelsQualified=true;
        for(auto v:turns){const auto label=v.toObject().value("speaker");if(!nativeLabel(label))labelsQualified=false;
            rawLabels.insert(label.toString());}
        for(const auto&visible:c.speakers){
            qint64 alias,outputId;Range t;
            if(visible.originalOrdinal<0||visible.originalOrdinal>=estimatedTurns.size()||
               visibleTurnOrdinals.contains(visible.originalOrdinal)||
               !MultimodalEvidence::number(visible.row.value("speaker"),alias,SourceUnderstanding::maxRows-1)||
               !MultimodalEvidence::number(visible.row.value("id"),outputId,SourceUnderstanding::maxRows-1)||
               turnIds.contains(outputId)||!MultimodalEvidence::span(visible.row,t)||
               !MultimodalEvidence::contains(speakerRanges,t))return unavailable();
            const auto expected=estimatedTurns.at(visible.originalOrdinal).toObject();
            if(visible.row.value("startMs")!=expected.value("startMs")||visible.row.value("endMs")!=expected.value("endMs")||
               visible.row.value("origin")!=expected.value("origin"))return unavailable();
            const auto label=expected.value("speaker").toString();
            if((aliasMap.contains(label)&&aliasMap.value(label)!=alias)||
               (reverseMap.contains(alias)&&reverseMap.value(alias)!=label)||
               (!reverseMap.contains(alias)&&aliases.contains(alias)))return unavailable();
            aliasMap.insert(label,alias);reverseMap.insert(alias,label);aliases.insert(alias);
            visibleTurnOrdinals.insert(visible.originalOrdinal);turnIds.insert(outputId);
        }
        qint64 count;
        const bool qualified=c.rawAudio.value("status")=="transcribed"&&c.rawAudio.value("speakerStatus")=="estimated"&&
            labelsQualified&&MultimodalEvidence::number(c.rawAudio.value("speakerCount"),count,SourceUnderstanding::maxRows)&&
            count>0&&count==rawLabels.size();
        for(const auto&visible:c.speech){
            qint64 outputId;Range cue;
            if(visible.originalOrdinal<0||visible.originalOrdinal>=raw.size()||
               visibleCueOrdinals.contains(visible.originalOrdinal)||
               !MultimodalEvidence::number(visible.row.value("id"),outputId,SourceUnderstanding::maxRows-1)||
               speechIds.contains(outputId)||!MultimodalEvidence::span(visible.row,cue)||
               !MultimodalEvidence::contains(speechRanges,cue)||
               !exactSpeech(visible.row,projectedSpeech.at(visible.originalOrdinal).toObject()))return unavailable();
            speechIds.insert(outputId);visibleCueOrdinals.insert(visible.originalOrdinal);
            if(!qualified)continue;
            const auto native=raw.at(visible.originalOrdinal).toObject();const auto label=native.value("speaker");
            const auto sound=native.value("soundLabel");
            if(native.value("origin")!="local_asr"||!nativeLabel(label)||sound.toBool()||
               (!sound.isUndefined()&&!sound.isNull()&&!sound.isBool())||
               !aliasMap.contains(label.toString()))continue;
            // Match the existing native rule: one actual turn, not a
            // union of disconnected intervals, covers >= half the cue.
            // Any conflicting raw cluster at any overlap vetoes; hidden
            // or partial turns cannot independently establish the link.
            bool conflict=false,visibleProof=false;
            for(qsizetype i=0;i<turns.size();++i){
                const auto t=turns.at(i).toObject();Range span;
                if(!MultimodalEvidence::span(t,span))return unavailable();
                const auto amount=overlap(cue,span);
                if(amount<=0)continue;
                if(t.value("speaker")!=label){conflict=true;break;}
                if(visibleTurnOrdinals.contains(int(i))&&amount*2>=cue.b-cue.a)visibleProof=true;
            }
            if(!conflict&&visibleProof)
                links.append(QJsonObject{{"speech",outputId},{"speakerAlias",aliasMap.value(label.toString())},
                    {"origin","estimated_diarization"},{"relation","native_cue_assignment"},
                    {"identity","unknown"},{"action","review_no_automatic_edit"}});
        }
    }
    return {{"version",1},{"status","associations_only"},{"speakerAssociations",links}};
}
} // namespace SourceUnderstandingSpeakerLink
