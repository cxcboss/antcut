#pragma once

#include "common.h"
#include "core/edits.h"
#include "core/store.h"
#include "editplan.h"
#include "scopeevidence.h"
#include "creativeauthority.h"
#include <QFileInfo>
#include <QRegularExpression>
#include <cmath>
#include <limits>

// A deliberately finite imported-background-music contract. The model
// cannot nominate authority: exact asset, interval and gain come from the
// owner's actual wording and the public project before native execution.
// Other legacy/generated/library sound requests keep their contracts.
namespace MusicPlacement {
inline bool audioAsset(const QJsonObject&a){
    return a["kind"]=="audio"&&Edit::isImportedAsset(a)&&!a["id"].toString().isEmpty();
}
inline QJsonObject asset(const QJsonObject&d,const QString&id){
    QJsonObject out;
    for(auto v:d["assets"].toArray()){const auto a=v.toObject();if(a["id"]!=id)continue;
        if(!out.isEmpty())return {};out=a;}
    return out;
}
inline bool standaloneAudio(const QJsonObject&c){
    return c["track"]=="audio"&&c["separatedFrom"].toString().isEmpty()&&
        c["audioStem"].toString().isEmpty();
}
inline bool rowMatches(const QJsonObject&c,const QJsonObject&a){
    return !c["id"].toString().isEmpty()&&c["assetId"]==a["assetId"]&&standaloneAudio(c)&&
        !c["disabled"].toBool()&&c["startMs"].isDouble()&&c["startMs"]==a["startMs"]&&
        c["inMs"].isDouble()&&c["inMs"]==a["inMs"]&&c["durationMs"]==a["durationMs"]&&
        c["volume"].isDouble()&&c["volume"].toDouble()==a["volume"].toDouble()&&
        c["speed"].toDouble(1)==1.&&c["sourceDurationMs"].toInteger(c["durationMs"].toInteger())==c["durationMs"].toInteger()&&
        c["videoLane"].toString().isEmpty()&&c["audioLane"].toString().isEmpty()&&c["text"].toString().isEmpty()&&
        c["mixDb"].toDouble(0)==0.&&c["mixEnvelope"].toArray().isEmpty()&&c["audioEffects"].toArray().isEmpty()&&
        c["audioFadeInMs"].toInteger(c["fadeInMs"].toInteger())==0&&c["audioFadeOutMs"].toInteger(c["fadeOutMs"].toInteger())==0;
}
inline bool matchesCommand(const QJsonObject&cmd,const QJsonObject&a){
    if(cmd["type"]!="addClip"||cmd["track"]!="audio"||cmd["assetId"]!=a["assetId"]||
        cmd["startMs"]!=a["startMs"]||cmd["inMs"]!=a["inMs"]||cmd["durationMs"]!=a["durationMs"]||
        !cmd["volume"].isDouble()||cmd["volume"].toDouble()!=a["volume"].toDouble())return false;
    static const QSet<QString> exact{"type","assetId","track","startMs","inMs","durationMs","volume","stepId"};
    static const QSet<QString> transportNulls{"clipIds","name","replaceVoiceClipIds","sourceVoice"};
    for(auto it=cmd.constBegin();it!=cmd.constEnd();++it)
        if(!exact.contains(it.key())&&!(it.value().isNull()&&transportNulls.contains(it.key())))return false;
    return true;
}
inline qint64 millis(const QString&number,const QString&unit){
    bool ok=false;const double v=number.toDouble(&ok),raw=v*(unit=="秒"?1000.:1.);
    if(!ok||!std::isfinite(raw)||raw<0||raw>std::numeric_limits<qint32>::max()||std::abs(raw-std::round(raw))>1.e-6)return -1;
    return qRound64(raw);
}
inline QJsonObject authority(const QString&prompt,const QJsonObject&doc){
    static const QRegularExpression split(QStringLiteral("[，,。；;！？!?\\n]+"));
    static const QRegularExpression music(QStringLiteral("背景(?:配乐|音乐)|配乐|音乐|BGM"),QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression action(QStringLiteral("用作|作为|用来|添加|加入|加上|使用|采用|选择|换成|换为|替换|更换|改用"));
    static const QRegularExpression imported(QStringLiteral("素材库|已导入|导入的|本地音频|音频素材"));
    static const QRegularExpression noAction(QStringLiteral("^(?:请问|怎么|如何|能否告诉|如果|假如|不要|不用|无需|别)"));
    const auto clauses=prompt.split(split,Qt::SkipEmptyParts);
    QJsonArray candidates;for(auto v:doc["assets"].toArray())if(audioAsset(v.toObject()))candidates.append(v);
    int owner=-1;QSet<QString> named;bool replacement=false;
    for(qsizetype i=0;i<clauses.size();++i){
        const auto c=clauses.at(i).trimmed();
        if(!music.match(c).hasMatch()||!action.match(c).hasMatch()||noAction.match(c).hasMatch())continue;
        QSet<QString> names;
        for(auto v:candidates){
            const auto a=v.toObject();const auto name=a["name"].toString(),base=QFileInfo(a["path"].toString()).fileName();
            if((name.size()>=3&&c.contains(name))||(base.size()>=3&&c.contains(base)))names.insert(a["id"].toString());
        }
        if(!imported.match(c).hasMatch()&&names.isEmpty())continue;
        if(owner>=0)return QJsonObject{{"state","invalid"},{"reason","请明确要使用哪段导入配乐。"}};
        owner=int(i);named=names;
        replacement=containsAny(c,{"替换","换成","换为","更换","改用"})||
            containsAny(prompt,{"替换原配乐","替换原来的配乐","替换原来的背景音乐","替换现有配乐","更换现有配乐"});
    }
    if(owner<0)return {};
    auto bad=[](QString reason){return QJsonObject{{"state","invalid"},{"reason",reason}};};
    if(CreativeAuthority::protection(prompt,doc)["forbidNewMusic"].toBool())return bad("请确认是否允许新增配乐。");
    if(named.size()>1||(named.isEmpty()&&candidates.size()!=1))return bad("请指定唯一导入配乐。");
    if(clauses.at(owner).contains("唯一")&&candidates.size()!=1)return bad("素材库有多段音频，请指定配乐。");
    QString target=named.isEmpty()?candidates.first().toObject()["id"].toString():*named.begin();
    const auto a=asset(doc,target);const auto ah=ScopeEvidence::referenceAssetHash(doc,QJsonObject{{"assetId",target}});
    if(!audioAsset(a)||ah.size()!=64)return bad("导入配乐素材无法核实。");
    QString spec=clauses.at(owner);
    // The next short clauses may deliberately omit the subject. Stop at
    // any unrelated track or owner prohibition; never use film duration or
    // original-source volume from another clause as music authority.
    for(qsizetype i=owner+1;i<clauses.size();++i){
        const auto c=clauses.at(i).trimmed();
        if(c.contains("原声")||c.contains("原音")||c.contains("字幕")||c.contains("旁白")||c.contains("配音")||c.contains("转场")||
           c.startsWith("不要")||c.startsWith("不加")||c.startsWith("无需")||c.startsWith("不用")||c.startsWith("别"))break;
        const bool ownMusic=music.match(c).hasMatch();
        if(!ownMusic&&containsAny(c,{"视频","镜头","画面","片段","字幕","音效","整片","成片"}))break;
        // Separate explicit old-asset replacement clause carries no new
        // timing or gain. It is verified against original rows below.
        if(!ownMusic&&(c.startsWith("替换")||c.startsWith("更换"))){replacement=true;continue;}
        if(!containsAny(c,{"秒","音量","增益","时长","持续","开始","配乐","音乐","BGM"}))break;
        spec+="，"+c;
    }
    static const QRegularExpression start(QStringLiteral("([0-9]+(?:\\.[0-9]+)?)\\s*(毫秒|秒)\\s*(?:开始|起)"));
    static const QRegularExpression range(QStringLiteral("([0-9]+(?:\\.[0-9]+)?)\\s*(毫秒|秒)\\s*(?:到|至|[-–—])\\s*([0-9]+(?:\\.[0-9]+)?)\\s*(毫秒|秒)"));
    static const QRegularExpression length(QStringLiteral("(?:持续|时长(?:为|设为)?|长度(?:为|设为)?)\\s*([0-9]+(?:\\.[0-9]+)?)\\s*(毫秒|秒)"));
    static const QRegularExpression gain(QStringLiteral("(?:音量|增益)(?:为|设为|设置为|调到|调成)?\\s*([0-9]+(?:\\.[0-9]+)?)\\s*[%％]"));
    qint64 at=-1,dur=-1;double vol=-1.;
    const auto put=[&](qint64 &value,qint64 n){if(n<0||(value>=0&&value!=n))return false;value=n;return true;};
    auto m=start.globalMatch(spec);while(m.hasNext()){const auto x=m.next();if(!put(at,millis(x.captured(1),x.captured(2))))return bad("请确认配乐开始时间。");}
    m=range.globalMatch(spec);while(m.hasNext()){const auto x=m.next();const auto begin=millis(x.captured(1),x.captured(2)),end=millis(x.captured(3),x.captured(4));
        if(!put(at,begin)||end<=begin||!put(dur,end-begin))return bad("请确认配乐区间。");}
    m=length.globalMatch(spec);while(m.hasNext()){const auto x=m.next();if(!put(dur,millis(x.captured(1),x.captured(2))))return bad("请确认配乐时长。");}
    m=gain.globalMatch(spec);while(m.hasNext()){const auto x=m.next();bool ok=false;const auto v=x.captured(1).toDouble(&ok)/100.;
        if(!ok||!std::isfinite(v)||v<=0||v>4||(vol>=0&&vol!=v))return bad("请确认配乐音量。");vol=v;}
    // This first finite contract takes the imported bed from its start.
    // Explicit nonzero source offset is unsupported, never silently mapped.
    if(containsAny(spec,{"素材入点","源片入点","源音频入点","音频素材第","原音频第"}))
        return bad("请单独确认配乐源区间。");
    if(at<0||dur<=0||vol<=0||at+dur>std::numeric_limits<qint32>::max()||dur>a["durationMs"].toInteger())
        return bad("请明确配乐开始、时长和音量。");
    if(at>0&&!containsAny(spec,{"时间线","成片第","视频第","剪后第"}))
        return bad("请明确配乐开始是成片时间还是素材时间。");
    QJsonObject prior;QStringList oldMusic,namedOld;
    static const QRegularExpression oldNameVerb(QStringLiteral("^(?:请|帮我|并|同时)?(?:替换|更换)(?:原来的?|现有的?|旧的?)?"));
    for(auto v:doc["clips"].toArray()){
        const auto c=v.toObject();if(!standaloneAudio(c))continue;
        const auto id=c["id"].toString();if(id.isEmpty()||prior.contains(id))return bad("现有音轨编号不明确。");
        prior[id]=ScopeEvidence::snapshotHash(c);
        if(!replacement&&!c["disabled"].toBool()&&c["assetId"]==target)
            return bad("配乐已在时间线，请明确调整或替换。");
        if(c["disabled"].toBool())continue;
        // Being an imported audio file is not proof that an existing
        // timeline row is music (it may be an interview or sound effect).
        if(c["libraryAudioKind"]=="music")oldMusic<<id;
        const auto oldAsset=asset(doc,c["assetId"].toString());
        const auto name=oldAsset["name"].toString(),file=QFileInfo(oldAsset["path"].toString()).fileName();
        if(c["assetId"]!=target)for(auto part:clauses){
            part=part.trimmed();if(!oldNameVerb.match(part).hasMatch())continue;
            if((name.size()>=3&&part.contains(name))||(file.size()>=3&&part.contains(file))){namedOld<<id;break;}
        }
    }
    if(!namedOld.isEmpty()&&replacement)oldMusic=namedOld;
    if(replacement&&oldMusic.size()!=1)return bad("请指定要替换的原配乐。");
    return {{"state","known"},{"version",1},{"projectId",doc["id"]},{"ownerHash",ScopeEvidence::promptHash(prompt)},
        {"assetId",target},{"assetHash",ah},{"startMs",at},{"inMs",0},{"durationMs",dur},{"volume",vol},
        {"priorAudio",prior},{"replaceId",replacement?oldMusic.first():QString()}};
}

// Commit proof comes from the real native before/after delta, not an ID
// invented by the model. Stored only for the narrow owner-bound audio add.
inline QJsonObject receipt(const QJsonObject&job,const QString&pid,const QString&round,const QString&step,
                          const QJsonObject&cmd,const QJsonObject&before,const QJsonObject&after){
    const auto a=job["importedMusicAuthority"].toObject();
    if(a["state"]!="known")return {};
    const auto plan=job["commands"].toArray();const auto index=job["index"].toInteger(-1);
    require(index>=0&&index<plan.size(),"导入配乐步骤已变化");
    const auto accepted=plan.at(index).toObject();
    require(job["id"]==round&&job["projectId"]==pid&&step==round+"/"+accepted["stepId"].toString()&&matchesCommand(accepted,a),
        "导入配乐授权已变化");
    // Runtime QJson operator[] reads can materialize unused nulls. The
    // persisted command was strictly validated before execution; compare
    // the effective write parameters here, not incidental read-created keys.
    for(auto field:{"type","assetId","track","startMs","inMs","durationMs","volume"})
        require(cmd[field]==accepted[field],"导入配乐执行参数已变化");
    QSet<QString> priorIds;
    for(auto v:before["clips"].toArray()){
        const auto id=v.toObject()["id"].toString();require(!id.isEmpty()&&!priorIds.contains(id),"原草稿编号不明确");priorIds.insert(id);
    }
    QJsonObject written;
    for(auto v:after["clips"].toArray()){
        const auto c=v.toObject();if(priorIds.contains(c["id"].toString()))continue;
        require(written.isEmpty()&&rowMatches(c,a),"实际配乐写入与原要求不一致");written=c;
    }
    const auto hash=ScopeEvidence::referenceAssetHash(after,written);
    require(!written.isEmpty()&&hash==a["assetHash"]&&audioAsset(asset(after,written["assetId"].toString())),
        "实际导入配乐无法核实");
    return {{"version",1},{"projectId",pid},{"jobId",round},{"stepId",step},{"authorityHash",ScopeEvidence::snapshotHash(a)},
        {"rowId",written["id"]},{"rowHash",ScopeEvidence::snapshotHash(written)},{"assetId",written["assetId"]},
        {"assetHash",hash},{"beforeRevision",before["revision"]},{"afterRevision",after["revision"]}};
}

inline bool actualProof(Store&db,const QJsonObject&job,const QJsonObject&a,const QJsonObject&doc){
    if(a["state"]!="known"||a["version"]!=1||a["assetHash"]!=ScopeEvidence::referenceAssetHash(doc,{{"assetId",a["assetId"]}}))return false;
    const auto pid=job["projectId"].toString(),id=job["id"].toString();
    const auto excluded=job["outcomeExcludedSteps"].toArray();
    QString added,removed;int matched=0;
    for(auto v:job["commands"].toArray()){
        const auto c=v.toObject();const auto sid=c["stepId"].toString(),s=id+"/"+sid;
        if(sid.isEmpty()||excluded.contains(sid)||!db.applied(s)||!db.applied("delta/"+pid+"/"+s))continue;
        if(matchesCommand(c,a)){
            const auto r=db.get("importedMusicReceipts",s);const auto row=ScopeEvidence::referenceRow(doc,r["rowId"].toString());
            if(r["version"]==1&&r["projectId"]==pid&&r["jobId"]==id&&r["stepId"]==s&&
                r["authorityHash"]==ScopeEvidence::snapshotHash(a)&&r["assetId"]==a["assetId"]&&r["assetHash"]==a["assetHash"]&&
                r["afterRevision"].toInteger(-1)==r["beforeRevision"].toInteger(-1)+1&&
                r["afterRevision"].toInteger(-1)<=doc["revision"].toInteger(-1)&&rowMatches(row,a)&&
                r["rowHash"]==ScopeEvidence::snapshotHash(row)){
                ++matched;added=row["id"].toString();
            }
        }
        if(c["type"]=="remove"&&c["clipId"]==a["replaceId"]&&!a["replaceId"].toString().isEmpty())removed=c["clipId"].toString();
    }
    if(matched!=1||added.isEmpty())return false;
    const auto prior=a["priorAudio"].toObject();const auto replace=a["replaceId"].toString();
    if(!replace.isEmpty()&&(removed!=replace||!ScopeEvidence::referenceRow(doc,replace).isEmpty()))return false;
    // Preserve any unrelated existing audio exactly; reject duplicates or
    // a second arbitrary music bed introduced by an unrelated command.
    QSet<QString> seen;
    for(auto v:doc["clips"].toArray()){
        const auto c=v.toObject();if(!standaloneAudio(c))continue;const auto cid=c["id"].toString();
        if(cid.isEmpty()||seen.contains(cid)||cid==replace)return false;seen.insert(cid);
        if(cid==added)continue;
        if(!prior.contains(cid)||prior[cid]!=ScopeEvidence::snapshotHash(c))return false;
    }
    for(auto it=prior.constBegin();it!=prior.constEnd();++it)if(it.key()!=replace&&!seen.contains(it.key()))return false;
    return seen.contains(added);
}
inline void validatePlan(const QJsonObject&commandsAuthority,const QJsonArray&commands,const QJsonObject&doc,bool already){
    const auto a=commandsAuthority;if(a["state"]!="known")return;
    int adds=0,replaces=0;const auto target=a["replaceId"].toString();
    const auto prior=a["priorAudio"].toObject();
    QString placed;
    if(already)for(auto v:doc["clips"].toArray()){const auto row=v.toObject();if(rowMatches(row,a)&&!prior.contains(row["id"].toString()))placed=row["id"].toString();}

    for(auto v:commands){
        const auto c=v.toObject();const auto type=c["type"].toString(),clip=c["clipId"].toString();
        if(type=="autoMixAudio")require(false,"指定配乐音量不能被自动混音改动");
        if(!placed.isEmpty()&&clip==placed&&EditPlan::timelineCommand(type))require(false,"指定配乐已保存，请保留其准确参数");
        if(type=="addClip"){
            auto aa=asset(doc,c["assetId"].toString());
            if(c["track"]=="audio"||aa["kind"]=="audio"){
                require(matchesCommand(c,a),"请使用指定的导入配乐、起点、时长与音量");++adds;
            }
        }else if(type=="addLibraryAudio"&&c["kind"]=="music"){
            require(false,"请使用已指定的导入配乐，不要另选音乐");
        }else if(type=="remove"&&prior.contains(clip)){
            require(!target.isEmpty()&&clip==target,"不能删除未指定的原音轨");++replaces;
        }else if((prior.contains(clip)&&EditPlan::timelineCommand(type))||
                 (type=="setTrackEnabled"&&c["track"]=="audio")){
            require(false,"请保留其他音轨");
        }else if(type=="removeClips"){
            for(auto x:c["clipIds"].toArray())require(!prior.contains(x.toString())&&x.toString()!=placed,"请单独替换指定原配乐");
        }
    }
    require(adds==(already?0:1),"需要一次实际指定的导入配乐写入");
    require(replaces==(!already&&!target.isEmpty()?1:0),"请仅替换指定的原配乐");
}
}
