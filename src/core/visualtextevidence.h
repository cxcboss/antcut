#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QSet>
#include <QRegularExpression>
#include <cmath>

// Local, advisory OCR observations. A low-confidence string remains a
// candidate even when two independent visual observations or ASR agree.
namespace VisualTextEvidence {
inline constexpr int version=1;
inline bool current(const QJsonObject&analysis){
    return analysis["visualTextEvidenceVersion"].toInt()==version;
}
inline QJsonValue stripped(const QJsonValue&value){
    if(value.isArray()){
        QJsonArray out;for(auto entry:value.toArray())out.append(stripped(entry));return out;
    }
    if(!value.isObject())return value;
    static const QSet<QString> privateFields{"ocrCandidates","observedFrameSha256","observedFrameCoarseSha256",
        "visualTextEvidenceVersion","visualTextCandidates","visualTextStudy"};
    QJsonObject out;const auto object=value.toObject();
    for(auto it=object.constBegin();it!=object.constEnd();++it)
        if(!privateFields.contains(it.key()))out[it.key()]=stripped(it.value());
    return out;
}
inline QString normalized(QString text){
    return text.normalized(QString::NormalizationForm_C).simplified().toCaseFolded();
}
inline bool actualDigest(const QString&value){
    static const QRegularExpression hex(QStringLiteral("^[a-f0-9]{64}$"));
    return hex.match(value).hasMatch();
}
inline bool scopedSample(const QJsonObject&ref,qint64 at){
    if(at<0)return false;
    for(auto row:ref["sourceRanges"].toArray()){
        const auto range=row.toObject();
        if(at>=range["startMs"].toInteger(-1)&&at<range["endMs"].toInteger(-1))return true;
    }
    return false;
}
inline bool scopedSpeech(const QJsonObject&ref,const QJsonObject&cue){
    const auto start=cue["startMs"].toInteger(-1),end=cue["endMs"].toInteger(-1);
    if(start<0||end<=start)return false;
    for(auto row:ref["sourceRanges"].toArray()){
        const auto range=row.toObject();
        if(start>=range["startMs"].toInteger(-1)&&end<=range["endMs"].toInteger(-1))return true;
    }
    return false;
}
inline QJsonArray candidates(const QJsonArray&references){
    struct Group{
        QString label;
        QSet<QString> frames,coarse;
        QSet<qint64> times;
        QJsonArray sampleTimes;
        double min=1,max=0;
    };
    QJsonArray out;
    for(auto item:references){
        const auto ref=item.toObject(),analysis=ref["analysis"].toObject();
        if(!current(analysis)||ref["assetId"].toString().isEmpty())continue;
        QMap<QString,Group> groups;
        for(auto v:analysis["segments"].toArray()){
            const auto frame=v.toObject();
            const auto exact=frame["observedFrameSha256"].toString(),coarse=frame["observedFrameCoarseSha256"].toString();
            const auto at=frame["sampleMs"].toInteger(-1),from=frame["startMs"].toInteger(-1),to=frame["endMs"].toInteger(-1);
            if(!actualDigest(exact)||!actualDigest(coarse)||from<0||at<from||at>=to)continue;
            bool inScope=false;
            for(auto row:ref["sourceRanges"].toArray()){
                const auto range=row.toObject();
                if(at>=range["startMs"].toInteger(-1)&&at<range["endMs"].toInteger(-1)){inScope=true;break;}
            }
            if(!inScope)continue;
            for(auto raw:frame["ocrCandidates"].toArray()){
                const auto obj=raw.toObject();const auto text=obj["text"].toString().trimmed();
                const auto confidence=obj["confidence"].toDouble(-1);
                if(!obj["lowConfidence"].toBool()||text.isEmpty()||text.size()>72||!std::isfinite(confidence)||
                    confidence<.2||confidence>.55)continue;
                const auto key=normalized(text);if(key.isEmpty())continue;
                auto &g=groups[key];
                // Two timestamps, two actual pixel digests and two coarse visual
                // identities: repeated held images and tiny encoder noise don't
                // independently corroborate low-confidence text.
                if(g.frames.contains(exact)||g.coarse.contains(coarse)||g.times.contains(at)||g.times.size()>=8)continue;
                if(g.label.isEmpty())g.label=text;
                g.frames.insert(exact);g.coarse.insert(coarse);g.times.insert(at);g.sampleTimes.append(at);
                g.min=qMin(g.min,confidence);g.max=qMax(g.max,confidence);
            }
        }
        const auto spoken=analysis["audio"].toObject()["speech"].toArray();
        for(auto it=groups.constBegin();it!=groups.constEnd();++it){
            const auto &g=it.value();if(g.times.size()<2)continue;
            bool matchingSpeech=false,uncertainSpeech=false;
            if(it.key().size()>=3)for(auto row:spoken){
                const auto cue=row.toObject();
                if(scopedSpeech(ref,cue)&&normalized(cue["text"].toString()).contains(it.key())){
                    matchingSpeech=true;uncertainSpeech|=cue["uncertain"].toBool();
                }
            }
            QJsonObject candidate{{"assetId",ref["assetId"]},{"text",g.label},{"lowConfidence",true},{"verified",false},
                {"distinctFrameCount",g.times.size()},{"sampleTimesMs",g.sampleTimes},{"confidenceMin",g.min},{"confidenceMax",g.max}};
            if(matchingSpeech){candidate["asrAgreement"]="matching_local_transcript_not_visual_confirmation";candidate["asrUncertain"]=uncertainSpeech;}
            out.append(candidate);
            if(out.size()>=6)return out;
        }
    }
    return out;
}
// Keep a bounded host-owned answer, not the model's confidence assessment.
// An unambiguous high-confidence text reading is assembled from observed
// local OCR; low/missing/ambiguous readings stay uncertain.
inline QString quotedText(QString text){
    text=text.simplified().left(72);
    text.replace(QChar(0x202e),QChar(0x0020)).replace(QChar(0x202d),QChar(0x0020));
    return QStringLiteral("「")+text+QStringLiteral("」");
}
inline QJsonObject guardedAnswer(const QJsonArray&refs,const QJsonArray&assets,bool spokenRequested){
    const auto low=candidates(refs);
    QStringList highLines,lowLines,audioLines;
    QSet<QString> highSources;
    const auto label=[&](const QString&id){
        for(qsizetype i=0;i<assets.size();++i)
            if(assets.at(i).toObject()["id"]==id)return QStringLiteral("素材 A%1").arg(i+1);
        return QStringLiteral("素材");
    };
    for(auto value:refs){
        const auto ref=value.toObject(),data=ref["analysis"].toObject();
        if(!current(data))continue;
        const auto assetId=ref["assetId"].toString(),source=label(assetId);
        QSet<QString> seen;
        for(auto entry:data["segments"].toArray()){
            const auto frame=entry.toObject();
            const auto at=frame["sampleMs"].toInteger(-1);
            if(!scopedSample(ref,at)||at<frame["startMs"].toInteger(-1)||at>=frame["endMs"].toInteger(-1))continue;
            for(auto word:frame["ocr"].toArray()){
                const auto text=word.toString().trimmed();const auto key=normalized(text);
                if(text.isEmpty()||seen.contains(key))continue;
                seen.insert(key);highSources.insert(assetId);
                if(highLines.size()<4)highLines.append(source+QStringLiteral("（原片 %1 ms 抽帧）").arg(at)+quotedText(text));
            }
        }
        if(spokenRequested){
            for(auto value:data["audio"].toObject()["speech"].toArray()){
                const auto cue=value.toObject();const auto text=cue["text"].toString().trimmed();
                if(text.isEmpty()||!scopedSpeech(ref,cue))continue;
                const auto qualifier=cue["uncertain"].toBool()?QStringLiteral("（转录不确定）"):QStringLiteral("（本机转录）");
                if(audioLines.size()<3)audioLines.append(source+qualifier+quotedText(text));
            }
        }
    }
    for(auto value:low){
        const auto candidate=value.toObject();const auto source=label(candidate["assetId"].toString());
        const auto agreement=candidate.contains("asrAgreement")?QStringLiteral("；原声也有相近转录，仍未核实画面"):QString{};
        QStringList times;for(auto value:candidate["sampleTimesMs"].toArray())times.append(QString::number(value.toInteger()));
        lowLines.append(source+quotedText(candidate["text"].toString())+
            QStringLiteral("（原片 %1 ms，%2个不同画面，低置信、未核实）").arg(times.join(QStringLiteral("/"))).arg(candidate["distinctFrameCount"].toInt())+agreement);
    }
    const bool exactSingle=lowLines.isEmpty()&&refs.size()==1&&highSources.size()==1&&highLines.size()==1;
    QStringList parts;
    if(!highLines.isEmpty())parts.append(QStringLiteral("抽帧识别：")+highLines.join(QStringLiteral("；")));
    if(!lowLines.isEmpty())parts.append(QStringLiteral("低置信候选：")+lowLines.join(QStringLiteral("；")));
    if(spokenRequested&&!audioLines.isEmpty())parts.append(QStringLiteral("原声证据（不确认画面文字）：")+audioLines.join(QStringLiteral("；")));
    if(highLines.isEmpty()&&lowLines.isEmpty())parts.append(QStringLiteral("未能可靠识别画面文字。"));
    if(!exactSingle){
        if(refs.size()>1)parts.append(QStringLiteral("请确认具体素材或提供清晰截图。"));
        else parts.append(QStringLiteral("请核对清晰截图。"));
    }
    return {{"reply",parts.join(QStringLiteral("\n"))},{"needsInput",!exactSingle}};
}

}
