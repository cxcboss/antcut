#pragma once

#include "sourceunderstandingslice.h"
#include <QChar>

// Local advisory only. Consumes already-authorized source evidence; never
// edits the stored fusion, authorizes a change or proves rendered coverage.
// Literal keys stay local. Only flags, cue ordinals and times reach the display.
namespace CaptionComparisonReview {
namespace E = MultimodalEvidence;
namespace S = SourceUnderstandingSlice;
struct SourceSpeechHint {
    qint64 sampleMs;
    E::Range cue;
    bool speechUncertain;
};
namespace Detail {
inline char32_t punctuation(char32_t c) {
    switch(c){
    case U'，': return U',';
    case U'：': return U':';
    case U'；': return U';';
    case U'！': return U'!';
    case U'？': return U'?';
    default: return 0;
    }
}
inline bool plain(char32_t c) {
    const auto kind=QChar::category(c);
    return kind!=QChar::Other_Control&&kind!=QChar::Other_Format&&kind!=QChar::Other_Surrogate&&
        kind!=QChar::Separator_Line&&kind!=QChar::Separator_Paragraph&&c!=0xfffc&&c!=0xfffd&&
        !(c>=0xfdd0&&c<=0xfdef)&&(c&0xffff)<0xfffe;
}
inline bool numeric(char32_t c) {
    static const auto written=QStringLiteral("零〇一二两兩三四五六七八九十百千万萬亿億兆壹贰貳叁參肆伍陆陸柒捌玖拾佰仟廿卅");
    return QChar::isNumber(c)||(c<=0xffff&&written.contains(QChar(char16_t(c))));
}
inline bool nearNumber(const QList<uint>&text,qsizetype at,int step) {
    for(auto i=at+step;i>=0&&i<text.size();i+=step)
        if(!QChar::isSpace(text.at(i)))return numeric(text.at(i));
    return false;
}
} // namespace Detail

// Same letters, digits, punctuation and spacing; only selected fullwidth
// marks become their exact ASCII counterparts outside numeric contexts.
// No trimming, case folding, substring, approximate, language or number match.
inline QString localComparisonKey(const QString&text) {
    if(text.isEmpty()||text.size()>256||QString::fromUtf8(text.toUtf8())!=text)return {};
    const auto chars=text.toUcs4();
    QString result=text;
    int letters=0;qsizetype utf16=0;
    for(qsizetype i=0;i<chars.size();++i){
        const auto c=chars.at(i);
        if(!Detail::plain(c))return {};
        if(QChar::isLetter(c))++letters;
        if(const auto p=Detail::punctuation(c);p&&!Detail::nearNumber(chars,i,-1)&&!Detail::nearNumber(chars,i,1))
            result[utf16]=QChar(char16_t(p));
        utf16+=c>0xffff?2:1;
    }
    return letters>=2?result:QString{};
}
inline bool exactCaptionSample(const QJsonObject&frame,qint64&at) {
    return frame["origin"]=="provider_frame_observation"&&frame["coverage"]=="sample_point_only"&&
        frame["timestamp"].toObject()["status"]=="exact"&&S::frameTimeCurrent(frame)&&
        E::number(frame["sampleMs"],at,E::maxTime-1);
}
inline bool captionForReview(const QJsonObject&frame,const QJsonObject&label) {
    // A non-uncertain producer role with scene context is still only a
    // candidate observation. Never substitute a sign, title or missing role.
    return label["role"]=="caption"&&label["uncertain"]==false&&
        E::txt(label["text"],256)&&E::txt(frame["scene"],400);
}

// Consume exactly the v1 Range slice already issued for one frozen source
// by querySelected. Caller retains source, receipt and owner custody; no
// comparison uses any missing/sliced-out cross-modal link or a nearby cue.
inline QList<SourceSpeechHint> sourceSpeechHints(const QJsonObject&slice) {
    if(slice["version"]!=1||slice["status"]!="observations_only"||
       slice["scopeRestricted"]!=false||slice["recommendationsOnly"]!=true||slice["unsampledTime"]!="unknown"||
       slice["visualCoverage"]!="sample_points_only"||slice["speechCoverage"]!="observed_cue_intervals_only"||
       !slice["requestedRanges"].isArray()||!slice["frames"].isArray()||!slice["speech"].isArray()||
       !slice["links"].isArray())return {};
    const auto frames=slice["frames"].toArray(),speech=slice["speech"].toArray(),links=slice["links"].toArray();
    const auto ranges=slice["requestedRanges"].toArray();
    if(frames.size()>SourceUnderstanding::maxRows||speech.size()>SourceUnderstanding::maxRows||
       ranges.isEmpty()||ranges.size()>E::maxRangeCount||links.size()>E::maxLinks)return {};
    QList<E::Range> scope;
    for(auto v:ranges){
        E::Range range;
        if(!v.isObject()||!E::span(v.toObject(),range)||(!scope.isEmpty()&&range.a<scope.last().b))return {};
        scope.append(range);
    }
    QList<SourceSpeechHint> out;
    QSet<qint64> linked;
    qsizetype total=0;
    for(auto v:links){
        const auto link=v.toObject();
        qint64 sid;
        if(!v.isObject()||!E::number(link["speech"],sid)||sid>=speech.size()||linked.contains(sid)||
           link["coverage"]!="sample_points_only"||link["action"]!="review_no_automatic_edit"||
           (link["relation"]!="review_only"&&link["relation"]!="duplicate_candidate")||
           !link["matchingSamples"].isArray()||!link["reviewSamples"].isArray())return {};
        linked.insert(sid);
        const auto cue=speech.at(qsizetype(sid)).toObject();
        E::Range interval;
        if(cue["id"]!=sid||cue["origin"]!="local_asr"||cue["status"]!="estimate_not_verified"||
           !cue["uncertain"].isBool()||!E::txt(cue["text"],2000)||!E::span(cue,interval)||
           !E::contains(scope,interval))return {};
        const auto literal=cue["text"].toString(), key=localComparisonKey(literal);
        QList<SourceSpeechHint> possible;
        QSet<quint64> seen;
        bool unresolved=false;
        for(bool exact:{true,false}){
            const auto refs=link[exact?"matchingSamples":"reviewSamples"].toArray();
            if(refs.size()>E::maxLinks-total)return {};
            total+=refs.size();
            for(auto ref:refs){
                const auto row=ref.toObject();
                qint64 f,t;
                if(!ref.isObject()||row.size()!=3||!E::number(row["frame"],f)||f>=frames.size()||
                   !E::number(row["text"],t,E::maxTextRows-1))return {};
                const auto token=(quint64(f)<<16)|quint64(t);
                if(seen.contains(token))return {};
                seen.insert(token);
                const auto frame=frames.at(qsizetype(f)).toObject();
                const auto text=frame["visibleText"].toArray();
                if(frame["id"]!=f||!frame["visibleText"].isArray()||text.size()>E::maxTextRows||t>=text.size())return {};
                const auto caption=text.at(qsizetype(t)).toObject();
                const auto relation=row["relation"];
                if(!exact&&relation=="other_text"){
                    if(caption["role"]=="caption")return {};
                    continue;
                }
                if(caption["id"]!=t||caption["role"]!="caption"||!caption["uncertain"].isBool()||
                   !E::txt(caption["text"],256)||
                   (exact?!row["decodedImageIdentityAvailable"].isBool():
                      (relation!="uncertain_match"&&relation!="caption_text_differs"))||
                   (!exact&&relation=="caption_text_differs"&&link["relation"]!="review_only"))return {};
                const auto visual=caption["text"].toString();
                const bool speechUncertain=cue["uncertain"].toBool(),
                    visualCandidate=captionForReview(frame,caption);
                qint64 at;
                if(exact&&(speechUncertain||!visualCandidate))return {};
                // Do not make a surviving candidate hide a competing caption
                // difference from this cue, or promote confidence for an
                // unavailable timestamp. Signs are never paired above.
                if(!visualCandidate||key.isEmpty()||localComparisonKey(visual)!=key||
                   (!exact&&relation=="caption_text_differs"&&visual==literal)||
                   !exactCaptionSample(frame,at)||at<interval.a||at>=interval.b){
                    unresolved=true;continue;
                }
                possible.append({at,interval,speechUncertain});
            }
        }
        if(seen.isEmpty())return {};
        if(!unresolved)out.append(possible);
    }
    return out;
}

// For the local preview only: bind one authored cue to one intersecting
// external-audio estimate on the same zero-based clock. Never report a
// speaker, invented timing, proof of accuracy or a decision to edit.
// All times are half-open; touching, interleaved or merely grazing windows
// are not enough. The caller has validated the selected file receipts.
struct LocalTextDifference {
    qsizetype cue=0;
    qint64 startMs=-1,estimateMs=-1;
    bool uncertain=false;
};
// Prioritize wording differences over a trailing sentence mark or spaces.
// This filter never widens the strict sample match or changes either text.
inline QString wordingKey(const QString&text){
    auto key=localComparisonKey(text).trimmed();
    if(key.size()>=2&&QStringLiteral("。.!?").contains(key.back())&&
       !Detail::numeric(key.at(key.size()-2).unicode())){
        key.chop(1);
        key=key.trimmed();
    }
    return key;
}
inline LocalTextDifference localTextDifference(const QJsonArray&authored,const QJsonObject&audio,
                                               const QList<bool>&spokenRows,qint64 duration){
    if(duration<=0||duration>E::maxTime||authored.isEmpty()||authored.size()>SourceUnderstanding::maxRows||
       audio["coverage"]!="decoded_pcm_interval_only"||audio["speechCoverage"]!="estimates_only_unobserved_time_unknown"||
       !audio["speech"].isArray())return {};
    const auto speech=audio["speech"].toArray();
    if(speech.isEmpty()||speech.size()>SourceUnderstanding::maxRows||spokenRows.size()!=speech.size())return {};
    QList<E::Range> written,heard;
    written.reserve(authored.size());heard.reserve(speech.size());
    for(const auto&v:authored){
        const auto cue=v.toObject();qint64 a,n;
        if(!E::number(cue["startMs"],a,duration)||!E::number(cue["durationMs"],n,duration-a)||!n||
           (!written.isEmpty()&&written.last().b>a)||!cue["text"].isString())return {};
        written.append({a,a+n});
    }
    for(const auto&v:speech){
        const auto row=v.toObject();E::Range window;
        if(row["id"]!=qint64(heard.size())||row["origin"]!="local_asr"||row["status"]!="estimate_not_verified"||
           !row["uncertain"].isBool()||!E::txt(row["text"],4096)||!E::span(row,window)||window.b>duration||
           (!heard.isEmpty()&&heard.last().b>window.a))return {};
        heard.append(window);
    }
    const auto midpointInside=[](E::Range a,E::Range b){
        return 2*b.a<=a.a+a.b&&a.a+a.b<2*b.b;
    };
    qsizetype j=0;
    for(qsizetype i=0;i<written.size();++i){
        const auto cue=written.at(i);
        while(j<heard.size()&&heard.at(j).b<=cue.a)++j;
        if(j==heard.size())break;
        const auto audioSpan=heard.at(j);
        if(!spokenRows.at(j)||!E::intersects(cue,audioSpan)||
           (i>0&&written.at(i-1).b>audioSpan.a)||(i+1<written.size()&&written.at(i+1).a<audioSpan.b)||
           (j+1<heard.size()&&heard.at(j+1).a<cue.b)||
           !midpointInside(cue,audioSpan)||!midpointInside(audioSpan,cue))continue;
        const auto estimate=speech.at(j).toObject();
        const auto a=wordingKey(authored.at(i).toObject()["text"].toString());
        const auto b=wordingKey(estimate["text"].toString());
        if(!a.isEmpty()&&!b.isEmpty()&&a!=b)
            return {i+1,cue.a,audioSpan.a,estimate["uncertain"].toBool()};
    }
    return {};
}
} // namespace CaptionComparisonReview
