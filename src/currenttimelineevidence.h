#pragma once
#include "core/understandingproviderprojection.h"

// A finite local inquiry, deliberately not a model classifier. An unmatched
// sentence remains the existing product route. A matched but unbound inquiry
// must never fall back to another source or a network request.
namespace CurrentTimelineEvidence {
namespace T=TimelineUnderstandingProjection;
namespace P=UnderstandingProviderProjection;
inline bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_CURRENT_TIMELINE_EVIDENCE_ENABLE")==1;}
struct Query {
    bool matched=false, speech=false;
    T::Interval timeline;
};
inline Query parse(const QString &prompt){
    static const QRegularExpression pattern(QStringLiteral(
        R"(^选中片段在时间线\s*([0-9]+)\s*毫秒到\s*([0-9]+)\s*毫秒(?:的)?(原话是什么|画面是什么)[？?。]?$)"));
    const auto m=pattern.match(prompt.trimmed());
    if(!m.hasMatch())return {};
    bool aok=false,bok=false;
    const auto a=m.captured(1).toLongLong(&aok),b=m.captured(2).toLongLong(&bok);
    return {true,m.captured(3)=="原话是什么",aok&&bok?T::Interval{a,b}:T::Interval{}};
}
struct Bound {
    QString clip,asset;
    T::NominalMap map;
    T::Interval source;
    bool speech=false;
};
inline std::optional<Bound> bind(const QJsonObject&doc,const QStringList&selected,const Query&q){
    if(!q.matched||!T::valid(q.timeline)||selected.size()!=1)return std::nullopt;
    QHash<QString,QJsonObject> clips,assets;
    if(!T::exactRowMap(doc["clips"].toArray(),clips)||!T::exactRowMap(doc["assets"].toArray(),assets))return std::nullopt;
    const auto clip=clips.value(selected.first()),asset=assets.value(clip["assetId"].toString());
    if(clip.isEmpty()||asset.isEmpty()||clip["disabled"].toBool()||clip["track"]!="video"||asset["kind"]!="video")return std::nullopt;
    const auto m=T::nominal(clip,asset);
    if(!m||!T::contains(m->timeline,q.timeline))return std::nullopt;
    // Inward integer rounding: never authorize a source sample or cue
    // outside the requested continuous half-open timeline interval.
    const auto lo=m->source.start+T::ceilProduct(q.timeline.start-m->timeline.start,m->sourceSpan,m->timelineSpan);
    const auto hi=m->source.start+(q.timeline.end-m->timeline.start)*m->sourceSpan/m->timelineSpan;
    T::Interval range{lo,hi};
    if(!T::valid(range)||!T::contains(m->source,range))return std::nullopt;
    return Bound{selected.first(),clip["assetId"].toString(),*m,range,q.speech};
}
inline QString answer(const P::Projection&p,const Bound&b){
    const auto rows=p.payload["sources"].toArray(),clips=p.payload["clips"].toArray();
    if(!p.current||rows.size()!=1||clips.size()!=1||p.privateSourceIds.value("s0")!=b.asset||p.privateClipIds.value("c0")!=b.clip)return {};
    const auto source=rows.first().toObject(),clip=clips.first().toObject(),obs=source["observations"].toObject();
    if(source["evidenceStatus"]!="observations_only")return {};
    QStringList lines;
    const auto nominalTime=[&](qint64 source){
        const auto n=(source-b.map.source.start)*b.map.timelineSpan;
        const auto whole=b.map.timeline.start+n/b.map.sourceSpan;
        const auto rem=n%b.map.sourceSpan;
        return QString::number(whole)+(rem?QStringLiteral("+%1/%2").arg(rem).arg(b.map.sourceSpan):QString{});
    };
    for(const auto&v:obs[b.speech?"speech":"frames"].toArray()){
        const auto row=v.toObject();
        const auto content=row[b.speech?"text":"scene"].toString();
        if(content.isEmpty()||!T::safeText(content,300))continue;
        const auto at=row[b.speech?"startMs":"sampleMs"].toInteger(-1);
        const auto end=b.speech?row["endMs"].toInteger(-1):at+1;
        if(!T::contains(b.source,{at,end}))continue;
        auto label=QStringLiteral("原片 %1 毫秒：").arg(at);
        if(b.speech)label=QStringLiteral("原片 %1–%2 毫秒（名义时间线 %3–%4 毫秒；转录待核对）：").arg(at).arg(end).arg(nominalTime(at),nominalTime(end));
        else label+=QStringLiteral("名义时间线 %1 毫秒；抽帧描述待核对：").arg(nominalTime(at));
        lines.append(label+content.left(120));
        if(lines.size()==2)break;
    }
    if(lines.isEmpty())return {};
    const auto state=clip["audioRouteStatus"].toString();
    if(b.speech&&(state=="volume_zero"||state=="detached"))
        lines.prepend(QStringLiteral("当前片段静音或已分离原声；下列为原片转录。"));
    return lines.join("\n");
}
}

// Certificates are private host state, never planner input.
namespace CurrentTimelineEvidence {
inline QJsonObject certificate(const QJsonObject&doc,const QString&owner,const QString&prompt,const QStringList&selected){
    const auto b=bind(doc,selected,parse(prompt));
    if(!b)return {};
    return {{"version",1},{"project",doc["id"]},{"owner",owner},{"documentHash",ScopeEvidence::snapshotHash(doc)},
            {"revision",doc["revision"]},{"clip",b->clip},{"sourceRange",T::json(b->source)}};
}
}

// Independent exact native scope, opt-in only. Existing finite grammar and
// behavior remain available unchanged when this flag is off.
#include "recognizedmaterialread.h"
namespace RecognizedMaterialReadHost {
namespace R=RecognizedMaterialRead;
namespace T=TimelineUnderstandingProjection;
inline bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_RECOGNIZED_MATERIAL_READ_ENABLE")==1;}
struct Request {
    bool matched=false,bin=false;
    QString label;
    T::Interval range;
    R::Modality modality=R::Modality::Scene;
};
inline Request parse(const QString&prompt){
    static const QRegularExpression grammar(QStringLiteral(
        R"(^((?:选中片段在时间线)|(?:素材“([^”]+)”在原片))\s*([0-9]+)\s*毫秒到\s*([0-9]+)\s*毫秒(?:的)?(画面是什么|画面文字是什么|原话是什么|画面文字和原话是否一致)[？?。]?$)"));
    const auto m=grammar.match(prompt.trimmed());if(!m.hasMatch())return {};
    const auto label=m.captured(2),mode=m.captured(5);
    bool aok=false,bok=false;const auto a=m.captured(3).toLongLong(&aok),b=m.captured(4).toLongLong(&bok);
    return {true,!label.isEmpty(),label,aok&&bok?T::Interval{a,b}:T::Interval{},
        mode=="画面文字是什么"?R::Modality::VisibleText:mode=="原话是什么"?R::Modality::Speech:
        mode=="画面文字和原话是否一致"?R::Modality::Compare:R::Modality::Scene};
}
inline QJsonObject certificate(const QJsonObject&doc,const QString&owner,const QString&prompt,const QStringList&selected){
    const auto req=parse(prompt);
    if(!req.matched||!T::valid(req.range))return {};
    if(req.bin){
        if(!OwnerLocator::safeLiteral(req.label))return {};
        QString asset;int count=0;
        for(auto v:doc["assets"].toArray()){
            const auto a=v.toObject();if(a["name"]!=req.label)continue;
            ++count;if(Edit::isImportedAsset(a)&&a["kind"]=="video")asset=a["id"].toString();
        }
        return count==1&&!asset.isEmpty()?R::certificate(doc,owner,asset,{T::json(req.range)},req.modality):QJsonObject{};
    }
    if(selected.size()!=1)return {};
    const auto b=CurrentTimelineEvidence::bind(doc,selected,{true,req.modality==R::Modality::Speech,req.range});
    if(!b)return {};
    return R::certificate(doc,owner,b->asset,{T::json(b->source)},req.modality,b->clip,req.range);
}
// These strings are deny/route markers, not persistent read authority.
inline bool ordinaryShapeReserved(Store&db,const QString&project,const QString&prompt){
    if(!parse(prompt).matched)return false;
    if(project=="home")return true;
    const auto queue=db.get("sourceRecognitionManager/v1/project",project)["queue"].toString();
    return R::ordinaryOriginMarked(db,project,queue)||
        (!enabled()&&!(CurrentTimelineEvidence::enabled()&&CurrentTimelineEvidence::parse(prompt).matched));
}
inline const QString ordinaryKey="ordinaryEntryReadAtSend";
inline const QString ordinarySpace="sourceRecognitionManager/v1/ordinaryLocalRead";
inline bool ordinaryMarked(const Store&db,const QJsonObject&job,const QJsonObject&owner={}){
    const auto id=job["id"].toString(),mid=job["messageId"].toString();
    return job.contains(ordinaryKey)||owner.contains(ordinaryKey)||
        (!id.isEmpty()&&!db.get(ordinarySpace,"job/"+id).isEmpty())||
        (!mid.isEmpty()&&!db.get(ordinarySpace,"owner/"+mid).isEmpty());
}
inline QJsonObject ordinarySeal(const QJsonObject&job,const QJsonObject&owner){
    const auto id=job["id"].toString(),pid=job["projectId"].toString(),mid=job["messageId"].toString();
    const auto batch=job[ordinaryKey].toString(),prompt=job["prompt"].toString();
    const auto req=parse(prompt);
    const auto local=job["recognizedMaterialReadAtSend"].toObject();
    if(!R::C::id(id)||!R::C::id(pid)||!R::C::id(mid)||job["scope"]!=pid||
       !R::C::fingerprint(batch)||owner[ordinaryKey]!=batch||owner["id"]!=mid||
       owner["role"]!="user"||owner["text"]!=prompt||owner["localEvidenceOnly"]!=true||
       job["localEvidenceOnly"]!=true||!req.matched||req.modality==R::Modality::Compare||
       job["stage"]!="current_timeline_evidence"||job["requiresTimelineEdit"]!=false||
       job["wantsExport"]!=false||job["sourceStudy"]!=false||job["manager"].toBool()||
       !job["commands"].isArray()||!job["commands"].toArray().isEmpty()||
       job["connectionId"]!="local"||job["requestedModel"]!=""||
       job.contains("typedIntentKey")||job.contains("creativeIntentKey")||job.contains("sourceUnderstandingQueue")||
       !job["guides"].toArray().isEmpty()||!job["handling"].toArray().isEmpty()||!job["acceptedGuides"].toArray().isEmpty()||
       !owner["attachments"].toArray().isEmpty()||!owner["retryBinding"].isUndefined()||
       local.isEmpty()||job["currentTimelineEvidenceAtSend"]!=local||
       owner["recognizedMaterialReadAtSend"]!=local||owner["currentTimelineEvidenceAtSend"]!=local)return {};
    return {{"job",id},{"owner",mid},{"project",pid},{"batch",batch},{"certificate",R::C::hash(local)},
        {"prompt",ScopeEvidence::promptHash(prompt)},{"selection",owner["selectedClipIds"]},
        {"primary",owner["selectedClipId"]},{"route",job["ownerProjectRoute"]},{"turn",job["turnExecutionContract"]}};
}
inline bool ordinaryBound(const Store&db,const QJsonObject&job,const QJsonObject&owner,const QString&ramHash){
    const auto seal=ordinarySeal(job,owner);
    return !seal.isEmpty()&&R::C::hash(seal)==ramHash&&
        db.get(ordinarySpace,"job/"+job["id"].toString())==seal&&
        db.get(ordinarySpace,"owner/"+job["messageId"].toString())==seal;
}
inline QString answer(const QJsonObject&projection){
    if(projection["status"]!="observations_only")return {};
    const auto mode=projection["modality"].toString();
    const bool scene=mode=="scene",text=mode=="visible_text"||mode=="compare",
        speech=mode=="speech"||mode=="compare",compare=mode=="compare";
    if(!scene&&!text&&!speech)return {};
    QStringList lines;bool hasVisual=false,hasSpeech=false;
    const auto timestamp=[](const QJsonObject&q){
        auto ms=QString::number(q["wholeMs"].toInteger());
        if(q["remainder"].toInteger())ms+=QStringLiteral("+%1/%2").arg(q["remainder"].toInteger()).arg(q["denominator"].toInteger());
        return ms;
    };
    const auto roleLabel=[](const QString&role){
        if(role=="caption")return QStringLiteral("字幕");
        if(role=="title")return QStringLiteral("标题");
        if(role=="sign")return QStringLiteral("标牌");
        if(role=="other")return QStringLiteral("其他文字");
        return QStringLiteral("类型待核对");
    };
    const auto add=[&](QString line){
        if(lines.size()>=4||line.isEmpty())return false;
        lines.append(line.size()>112?line.left(111)+QStringLiteral("…"):line);return true;
    };
    if(scene||text)for(auto v:projection["frames"].toArray()){
        const auto f=v.toObject();
        QString head=QStringLiteral("原片 %1ms").arg(f["sampleMs"].toInteger());
        if(f.contains("nominalTimelineSample"))head+=QStringLiteral("（名义时间线 %1ms）").arg(timestamp(f["nominalTimelineSample"].toObject()));
        if(f["timestamp"].toObject()["status"]!="exact")head+=QStringLiteral("，PTS待核对");
        // Scene and visible-text are different requested modalities. A
        // compare question asks for text and speech, not scene/event
        // descriptions. Never render unrequested material from a wider
        // private projection.
        QStringList observations;
        if(scene){
            if(!f["scene"].toString().trimmed().isEmpty())observations.append(f["scene"].toString());
            for(auto e:f["events"].toArray())if(!e.toString().trimmed().isEmpty())observations.append(e.toString());
            if(!observations.isEmpty())hasVisual|=add(head+QStringLiteral(" 抽帧观察待核对：")+observations.join("；"));
        }else if(text){
            for(auto t:f["visibleText"].toArray()){
                const auto row=t.toObject();const auto literal=row["text"].toString();
                if(literal.trimmed().isEmpty())continue;
                const auto role=roleLabel(row["role"].toString());
                observations.append(QStringLiteral("画面文字候选（%1%2）：%3").arg(role,
                    row["uncertain"].toBool()?QStringLiteral("，识别不确定"):QString{},literal));
            }
            if(!observations.isEmpty()&&(!compare||lines.size()<2))
                hasVisual|=add(head+QStringLiteral(" 抽帧观察待核对：")+observations.join("；"));
        }
    }
    if(speech)for(auto v:projection["speech"].toArray()){
        const auto s=v.toObject();const auto literal=s["text"].toString();
        if(literal.trimmed().isEmpty())continue;
        QString head=QStringLiteral("原片 %1–%2ms").arg(s["startMs"].toInteger()).arg(s["endMs"].toInteger());
        if(s.contains("nominalTimelineStart"))head+=QStringLiteral("（名义时间线 %1–%2ms）").arg(timestamp(s["nominalTimelineStart"].toObject()),timestamp(s["nominalTimelineEnd"].toObject()));
        hasSpeech|=add(head+(s["uncertain"].toBool()?QStringLiteral(" 原声转录待核对（候选，不确定）："):
            QStringLiteral(" 原声转录待核对（候选）："))+literal);
    }
    if(lines.isEmpty())return {};
    // A bounded reply is explicitly incomplete and never becomes a factual
    // equivalence verdict even when a duplicate candidate exists.
    QString head=scene||mode=="visible_text"?QStringLiteral("仅原片抽帧观察，未覆盖时刻未知。"):
        mode=="speech"?QStringLiteral("仅原片转录，未覆盖时刻未知。"):QStringLiteral("仅原片采样与转录，未覆盖时刻未知。");
    if(projection.contains("timelineInterpretation"))head+=QStringLiteral("时间线为名义映射（非混合成片）。");
    if(compare){
        bool conflict=false;
        for(auto v:projection["links"].toArray())for(auto ref:v.toObject()["reviewSamples"].toArray())
            conflict|=ref.toObject()["relation"]=="caption_text_differs";
        if(!hasVisual)head+=QStringLiteral("画面文字候选不足。");
        if(!hasSpeech)head+=QStringLiteral("原声转录候选不足。");
        head+=conflict&&hasVisual&&hasSpeech?QStringLiteral("存在画面字幕与原声不同的候选，仍待核对。"):
            QStringLiteral("画面文字与原声分别核对，不能确认一致。");
    }
    return (head+"\n"+lines.join("\n")+QStringLiteral("\n仅列有限观察。")).left(590);
}
}
