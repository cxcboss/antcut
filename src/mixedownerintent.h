#pragma once
#include "clausecertificate.h"
#include "core/sourceunderstandingmultirole.h"
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QVariant>
#include <cmath>
#include <algorithm>

// Host-private finite grammar. All action, role, source, time, gain and
// destination operands are owner text, never a model/ASR suggestion. This
// parser grants no writes and supports only the existing native full/zero
// audio + authored-SRT composition contract. Unknown text remains a hold.
namespace MixedOwnerIntent {
enum class State { Other, NeedsChoice, Ready };
struct Syntax {
    State state=State::Other;
    bool allPictures=false,fullAudio=false,zeroAudio=false,zeroCaption=false;
    bool pairedCaption=false,originalCaption=false,action=false,consent=false;
    QStringList pictures;
    QString audio,track,caption,question;
    double gain=-1;
};
struct Selection {
    State state=State::Other;
    QVariantList pictures;
    QString audio,track,caption,question;
    double gain=-1;
};
inline bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_SOURCE_UNDERSTANDING_MULTIROLE_DIRECT_ENABLE")==1;}
inline QString name(QString s){return s.normalized(QString::NormalizationForm_C).trimmed();}
inline QChar quoteEnd(QChar c){
    if(c==u'《')return u'》';
    return ClauseCertificate::quoteEnd(c);
}
struct Clauses {QStringList rows;QString masked;bool complete=false,question=false;};
// Preserve full-width/ASCII punctuation inside literal filenames, and never
// turn an interrogative into an imperative by dropping its punctuation.
inline Clauses clauses(QString text){
    Clauses out;
    if(text.isEmpty()||text.size()>2048||text.contains(QChar(0)))return out;
    out.masked=text;QChar end;qsizetype at=0;
    for(qsizetype i=0;i<text.size();++i){
        const QChar c=text.at(i);
        if(!end.isNull()){
            out.masked[i]=u' ';if(c==end)end=QChar();
            continue;
        }
        end=quoteEnd(c);
        if(!end.isNull()){out.masked[i]=u' ';continue;}
        if(c==u'?'||c==u'？')out.question=true;
        if(QStringLiteral("，,；;。！!？?\n").contains(c)){
            const auto s=text.mid(at,i-at).trimmed();if(!s.isEmpty())out.rows.append(s);at=i+1;
        }
        if(out.rows.size()>16)return out;
    }
    if(!end.isNull())return out;
    const auto tail=text.mid(at).trimmed();if(!tail.isEmpty())out.rows.append(tail);
    out.complete=!out.rows.isEmpty()&&out.rows.size()<=16;
    return out;
}
inline bool exact(const QString&s,const char*expr){return QRegularExpression(QString::fromUtf8(expr)).match(s).hasMatch();}
inline QString lead(QString s){
    // Courtesy/current action markers do not alter the semantic operands.
    s=s.trimmed();
    static const QRegularExpression r(QStringLiteral(R"(^(?:(?:请(?:你|您)?|帮我|替我|麻烦(?:你|您)?|本次|这次|立即|现在|然后|并且)\s*)+)"));
    s.remove(r);return s.trimmed();
}
// Extract exactly one or more literal labels and the untouched suffix.
// Path/ID/digest lookup is deliberately not a locator. A normalized
// displayed basename may resolve only within the current imported document.
inline bool literals(const QString&s,QStringList&result,QString&suffix){
    qsizetype i=0;
    while(i<s.size()){
        while(i<s.size()&&s.at(i).isSpace())++i;
        if(i>=s.size())return false;
        const auto close=quoteEnd(s.at(i));if(close.isNull())return false;
        const auto end=s.indexOf(close,i+1);if(end<0)return false;
        const auto label=name(s.mid(i+1,end-i-1));
        if(label.isEmpty()||label.size()>128||label.contains(u'/')||label.contains(u'\\')||label.contains(u'\n')||
           label.contains(QChar(0))||label==u"."||label==u".."||result.contains(label))return false;
        result.append(label);i=end+1;
        while(i<s.size()&&s.at(i).isSpace())++i;
        // A conjunction belongs to the literal list only when another
        // quoted label actually follows. Otherwise it starts the untouched
        // semantic suffix (e.g. 与该音频配套), not a missing second label.
        if(i<s.size()&&QStringLiteral("、和与").contains(s.at(i))){
            auto next=i+1;while(next<s.size()&&s.at(next).isSpace())++next;
            if(next<s.size()&&!quoteEnd(s.at(next)).isNull()){i=next;continue;}
        }
        suffix=s.mid(i).trimmed();return true;
    }
    return false;
}
inline bool setOnce(bool&slot){if(slot)return false;slot=true;return true;}
inline Syntax parse(const QString&text){
    Syntax p;const auto list=clauses(text);
    const auto m=list.masked;
    // This branch is only for requests about imported external roles, not
    // ordinary creative auto-narration/caption generation or picture-only.
    const bool audioRoot=m.contains(QRegularExpression(QStringLiteral(R"(外部音频|已导入音频|旁白轨|音频轨|配乐轨|音频\s*放(?:到|入))")));
    const bool captionRoot=m.contains(QRegularExpression(QStringLiteral(R"(字幕素材|已导入字幕|字幕\s*(?:与|和|放(?:到|入)|从)|字幕原文|字幕\s*配套)")));
    if(!audioRoot||!captionRoot)return p;
    const bool composeRoot=m.contains(QRegularExpression(QStringLiteral(R"((?:生成|制作|创建|做|编排|剪成)[^，。；！？!?\n]{0,20}(?:草稿|成片|视频)|素材编排)")));
    if(!composeRoot)return p;
    // Keep questions/advice/deferred/negative commands local to their
    // established existing route. A complete mixed command containing a
    // contradictory clause cannot be promoted; return a local question.
    const auto need=[&](const QString&question){p.state=State::NeedsChoice;p.question=question;return p;};
    if(!list.complete)return need(QStringLiteral("请明确素材编排范围。"));
    const bool exactAction=std::any_of(list.rows.cbegin(),list.rows.cend(),[](const QString&s){
        return exact(lead(s),R"(^(?:生成|制作|创建|做|剪成)(?:一份|一个|一条)?可编辑(?:的)?(?:视频)?草稿$)");
    });
    if(!exactAction&&exact(lead(list.rows.first()),R"(^(?:如何|怎么|怎样|为什么|请问|想了解|不要|别|暂时不要|稍后|以后|如果|假如|等我).*)"))return Syntax{};
    if(list.question||m.contains(QRegularExpression(QStringLiteral(R"(如何|怎么|怎样|是否|能否|如果|假如|等我|稍后|以后|确认后|只想知道|建议)"))))
        return need(QStringLiteral("请确认是否现在编排。"));
    bool unknown=false;
    for(const auto&raw:list.rows){
        const auto s=lead(raw);
        if(exact(s,R"(^(?:生成|制作|创建|做|剪成)(?:一份|一个|一条)?可编辑(?:的)?(?:视频)?草稿$)")){
            if(!setOnce(p.action))unknown=true;continue;
        }
        if(exact(s,R"(^(?:用|使用|选用)(?:当前项目|本项目|当前)?(?:的)?(?:全部|所有)(?:已识别|已分析)(?:的)?(?:视频素材|视频|画面)$)")){
            if(p.allPictures||!p.pictures.isEmpty())unknown=true;else p.allPictures=true;continue;
        }
        // A quoted title/list is an independent, complete source selector.
        static const QRegularExpression video(QStringLiteral(R"(^(?:用|使用|选用)(?:当前项目|本项目|当前)?(?:的)?(?:已识别)?(?:的)?(?:视频素材|视频|画面)\s*)"));
        auto match=video.match(s);
        if(match.hasMatch()){
            QStringList names;QString rest;
            if(!p.pictures.isEmpty()||p.allPictures||!literals(s.mid(match.capturedEnd()),names,rest)||!rest.isEmpty())unknown=true;
            else p.pictures=names;continue;
        }
        static const QRegularExpression ar(QStringLiteral(R"(^(?:把|将|用)(?:外部|已导入)?音频\s*)"));
        match=ar.match(s);
        if(match.hasMatch()){
            QStringList names;QString rest;
            if(!p.audio.isEmpty()||!literals(s.mid(match.capturedEnd()),names,rest)||names.size()!=1){unknown=true;continue;}
            if(exact(rest,R"(^(?:放到|放入|置于|用作|作为)(?:独立)?(?:旁白轨|旁白音轨)$)"))p.track="voice";
            else if(exact(rest,R"(^(?:放到|放入|置于|用作|作为)(?:独立)?(?:音频轨|音轨|配乐轨)$)"))p.track="audio";
            else {unknown=true;continue;}
            p.audio=names.first();continue;
        }
        if(exact(s,R"(^(?:音频|旁白|外部音频|该音频)(?:使用|保留|播放)?(?:原始)?(?:全长|整段|完整时长)$)")){
            if(!setOnce(p.fullAudio))unknown=true;continue;
        }
        if(exact(s,R"(^(?:音频|旁白|外部音频|该音频)(?:从|自)(?:0秒|零秒|0毫秒|零毫秒|零点)(?:开始|起播|起)$)")){
            if(!setOnce(p.zeroAudio))unknown=true;continue;
        }
        static const QRegularExpression volume(QStringLiteral(R"(^(?:音频|旁白|外部音频|该音频)(?:的)?音量(?:设为|设置为|调到|为|保持)?\s*(\d{1,3}(?:\.\d{1,3})?)\s*[%％]$)"));
        match=volume.match(s);
        if(match.hasMatch()){
            bool ok=false;const double value=match.captured(1).toDouble(&ok)/100.0;
            if(p.gain>=0||!ok||!std::isfinite(value)||value<0||value>2)unknown=true;else p.gain=value;
            continue;
        }
        if(exact(s,R"(^(?:音频|旁白|外部音频|该音频)(?:保持|使用|保留)原音量$)")){
            if(p.gain>=0)unknown=true;else p.gain=1;continue;
        }
        static const QRegularExpression sr(QStringLiteral(R"(^(?:(?:把|将|用|使用)\s*)?(?:已导入)?字幕(?:素材)?\s*)"));
        match=sr.match(s);
        if(match.hasMatch()){
            QStringList names;QString rest;
            if(literals(s.mid(match.capturedEnd()),names,rest)&&names.size()==1&&
               exact(rest,R"(^(?:与|和)(?:该|这条|所选|上述)音频(?:配套|配对|匹配)$)")){
                if(!p.caption.isEmpty()||!setOnce(p.pairedCaption))unknown=true;else p.caption=names.first();continue;
            }
        }
        if(exact(s,R"(^(?:字幕|该字幕)(?:从|自)(?:0秒|零秒|0毫秒|零毫秒|零点)(?:开始|起|起播)$)")){
            if(!setOnce(p.zeroCaption))unknown=true;continue;
        }
        if(exact(s,R"(^(?:字幕|该字幕)(?:使用|保留|保持)(?:原文(?:和原时码)?|原时码和原文)$)")){
            if(!setOnce(p.originalCaption))unknown=true;continue;
        }
        if(exact(s,R"(^(?:我)?(?:允许|授权)(?:将|把)?(?:所选|这些)画面摘要、语音估计(?:、|和|及)字幕原文(?:发送|提供|分享)给(?:当前|本次选定)(?:的)?(?:模型|API模型)$)")||
           exact(s,R"(^(?:我)?(?:允许|授权)(?:发送|提供|分享)(?:所选|这些)画面摘要、语音估计(?:、|和|及)字幕原文给(?:当前|本次选定)(?:的)?(?:模型|API模型)$)")){
            if(!setOnce(p.consent))unknown=true;continue;
        }
        // These two independent protective clauses exactly match native
        // guarantees; no other protection is silently discarded.
        if(exact(s,R"(^(?:保留|保持)(?:所选)?(?:视频|画面)?原声(?:不变|原样)?$)")||
           exact(s,R"(^(?:不要|不|无需|不必|不用)(?:自动)?导出$)"))continue;
        unknown=true;
    }
    if(unknown)return need(QStringLiteral("请明确未支持的编排要求。"));
    if(!p.action)return need(QStringLiteral("请确认生成可编辑草稿。"));
    if(!p.allPictures&&p.pictures.isEmpty())return need(QStringLiteral("请选择已识别的视频。"));
    if(p.audio.isEmpty()||p.track.isEmpty())return need(QStringLiteral("请选择音频和对应轨道。"));
    if(!p.fullAudio||!p.zeroAudio)return need(QStringLiteral("请确认音频全长且零起点。"));
    if(p.gain<0)return need(QStringLiteral("请指定外部音频音量。"));
    if(p.caption.isEmpty()||!p.pairedCaption)return need(QStringLiteral("请选择配套字幕素材。"));
    if(!p.zeroCaption||!p.originalCaption)return need(QStringLiteral("请确认字幕原文和零起点。"));
    if(!p.consent)return need(QStringLiteral("请确认向当前模型发送摘要、语音估计和字幕原文。"));
    p.state=State::Ready;return p;
}
inline Selection bind(const Syntax&p,const QJsonObject&doc,const QVariantList&available){
    Selection out;out.state=p.state;out.question=p.question;
    if(p.state!=State::Ready)return out;
    const auto need=[&](const QString&q){out.state=State::NeedsChoice;out.question=q;return out;};
    if(!SourceUnderstandingMultiRole::B::emptyDraft(doc))return need(QStringLiteral("请在空白草稿编排。"));
    QHash<QString,QVariantMap> rows;
    for(const auto&v:available){
        const auto r=v.toMap();const auto id=r.value("assetId").toString();
        if(id.isEmpty()||rows.contains(id)||!r.value("recognized").toBool())return need(QStringLiteral("请重新识别所选素材。"));
        rows.insert(id,r);
    }
    // Count *all* current native imported rows of matching kind. Do not
    // silently choose the sole recognized one of duplicate named imports.
    const auto resolve=[&](const QString&label,const QString&kind)->QString{
        QString match;
        for(const auto&v:doc.value("assets").toArray()){
            const auto r=v.toObject();
            if(r.value("kind")!=kind||!Edit::isImportedAsset(r))continue;
            const auto id=r.value("id").toString(),file=QFileInfo(r.value("path").toString()).fileName();
            if(label!=name(r.value("name").toString())&&label!=name(r.value("fileName").toString())&&label!=name(file))continue;
            if(id.isEmpty()||!match.isEmpty())return {};
            match=id;
        }
        return rows.contains(match)&&rows.value(match).value("kind").toString()==kind?match:QString{};
    };
    if(p.allPictures){
        // Preserve native document order only for displaying scope; model
        // may choose lawful order within the independently approved set.
        for(const auto&v:doc.value("assets").toArray()){
            const auto r=v.toObject();const auto id=r.value("id").toString();
            if(r.value("kind")=="video"&&Edit::isImportedAsset(r)&&rows.contains(id)&&rows.value(id).value("kind").toString()=="video")out.pictures.append(id);
        }
    }else{
        for(const auto&label:p.pictures){const auto id=resolve(label,"video");if(id.isEmpty()||out.pictures.contains(id))return need(QStringLiteral("请确认唯一视频名称。"));out.pictures.append(id);}
    }
    if(out.pictures.isEmpty()||out.pictures.size()>SourceUnderstandingMultiRole::P::maxSources)return need(QStringLiteral("请选择支持范围内的视频。"));
    out.audio=resolve(p.audio,"audio");if(out.audio.isEmpty())return need(QStringLiteral("请选择唯一已识别音频。"));
    out.caption=resolve(p.caption,"subtitle");if(out.caption.isEmpty()||out.caption==out.audio)return need(QStringLiteral("请选择唯一已识别字幕。"));
    out.track=p.track;out.gain=p.gain;return out;
}
}
