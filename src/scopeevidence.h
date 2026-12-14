#pragma once
#include "editoutcome.h"
#include "clausecertificate.h"
#include "ownerlocator.h"
#include <QJsonObject>
#include <QJsonArray>
#include <QRegularExpression>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QFileInfo>
#include <QDateTime>
#include <algorithm>
#include <cmath>

// Existing-object scope is an authority boundary, not a natural language
// planner. A model or old helper cannot turn an unresolved replacement into
// a new clip. Atomic locators are independently resolved from the actual
// current project; unknown or mixed scopes remain explicitly unbound.
namespace ScopeEvidence {
// Scope binding works even when the optional Rust pilot is disabled. Qt's
// deterministic compact object encoding is hashed exactly, with a resource cap;
// a missing/oversized/legacy snapshot cannot authorize a write.
inline QString snapshotHash(const QJsonObject &object) {
    if(object.isEmpty())return {};
    auto stable=object;
    // Merely opening/switching a project updates this display-history
    // timestamp without a user's editing revision. It cannot revoke or
    // recreate timeline authority; all other state remains bound.
    stable.remove("openedAt");
    const auto bytes=QJsonDocument(stable).toJson(QJsonDocument::Compact);
    if(bytes.size()>32*1024*1024)return {};
    return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
}
inline QString semanticHash(QJsonObject doc) {
    doc.remove("revision");doc.remove("updatedAt");
    return snapshotHash(doc);
}
inline QJsonObject referenceRow(const QJsonObject &doc,const QString &id) {
    if(id.isEmpty())return {};
    QJsonObject result;
    for(auto v:doc["clips"].toArray()){
        const auto row=v.toObject();if(row["id"]!=id)continue;
        if(!result.isEmpty())return {};result=row;
    }
    return result;
}
inline QString referenceAssetHash(const QJsonObject &doc,const QJsonObject &row) {
    const auto aid=row["assetId"].toString();
    if(aid.isEmpty())return row["track"]=="subtitle"?QStringLiteral("text-only"):QString();
    QJsonObject asset;
    for(auto v:doc["assets"].toArray()){
        const auto a=v.toObject();if(a["id"]!=aid)continue;
        if(!asset.isEmpty())return {};asset=a;
    }
    const QFileInfo f(asset["path"].toString());
    if(asset.isEmpty()||!f.isFile())return {};
    return snapshotHash(QJsonObject{{"asset_id",aid},{"kind",asset["kind"]},{"durationMs",asset["durationMs"]},
        {"source_path",f.canonicalFilePath()},{"source_size",f.size()},
        {"source_mtime",f.lastModified().toMSecsSinceEpoch()}});
}
inline QString promptHash(const QString &text) {
    return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(),QCryptographicHash::Sha256).toHex());
}
inline QJsonObject bind(const QString &project,const QString &turn,const QString &text,const QJsonObject &doc) {
    return {{"version",1},{"projectId",project},{"messageId",turn},{"promptHash",promptHash(text)},
        {"revision",doc.value("revision")},{"snapshotHash",snapshotHash(doc)}};
}
inline bool matches(const QJsonObject &binding,const QString &project,const QString &turn,const QString &text,const QJsonObject &doc) {
    const auto reference=binding["referenceTarget"].toString();
    const auto row=referenceRow(doc,reference);
    return binding["version"]==1&&binding["projectId"]==project&&binding["messageId"]==turn&&
        binding["promptHash"]==promptHash(text)&&doc["id"]==project&&binding.value("revision").isDouble()&&
        binding["revision"]==doc["revision"]&&binding["snapshotHash"].toString().size()==64&&
        binding["snapshotHash"].toString()==snapshotHash(doc)&&
        (reference.isEmpty()||(binding["referenceRowHash"].toString().size()==64&&
            binding["referenceRowHash"]==snapshotHash(row)&&!binding["referenceAssetHash"].toString().isEmpty()&&
            binding["referenceAssetHash"]==referenceAssetHash(doc,row)));
}

struct Mention {
    int ordinal=0;
    QString track;
    bool reverse=false,protectedTarget=false,musicOnly=false;
    QString audioRole; // explicit independent effect or separated original; empty=ordinary
    QString literalName,literalRole; // exact visible owner label, never ordinal/alias
};
struct Request {
    bool scoped=false,action=false,readOnly=false,requiresBound=false,explicitNew=false;
    bool existingCaption=false,shortenDirection=false,historical=false,currentObject=false;
    QList<Mention> mentions;QSet<QString> effects;
};
inline int number(QString text){
    for(auto &c:text)if(c>=QChar(0xff10)&&c<=QChar(0xff19))c=QChar(ushort(c.unicode()-0xff10+'0'));
    bool ok=false;const auto a=text.toInt(&ok);if(ok)return a>0&&a<=999?a:0;
    text.replace(u'两',u'二').replace(u'零',u'〇');
    const auto digits=QStringLiteral("〇一二三四五六七八九");
    auto d=[&](QChar c){return int(digits.indexOf(c));};
    if(text.size()==1&&d(text.at(0))>0)return d(text.at(0));
    const auto ten=text.indexOf(u'十');if(ten<0||ten>1||text.size()-ten>2)return 0;
    const int hi=ten==0?1:d(text.at(0)),lo=ten==text.size()-1?0:d(text.at(ten+1));
    return hi>0&&lo>=0?hi*10+lo:0;
}
inline Request inspect(QString prompt,bool material){
    Request r;
    if(material&&ClauseCertificate::priorDirectionalShortenSpeech(prompt)){
        r.scoped=r.action=r.requiresBound=r.shortenDirection=r.historical=true;
        r.effects.insert("trim");return r;
    }
    const auto owner=OwnerLocator::inspect(prompt);
    if(owner.hasLiteral){
        r.scoped=true;
        for(const auto&l:owner.literals){Mention m;m.literalName=l.label;m.literalRole=l.role;m.protectedTarget=l.protectedTarget;r.mentions.append(m);}
        prompt=OwnerLocator::mask(prompt,owner);
    }
    static const QRegularExpression literal(QStringLiteral(R"re(「[^」]*」|“[^”]*”|"[^"]*"|『[^』]*』)re"));
    const bool quoted=literal.match(prompt).hasMatch();
    prompt.replace(literal,QStringLiteral(" 引文 "));
    r.effects=EditOutcome::expected(prompt,material);
    r.action=!r.effects.isEmpty();
    // An explicit request to shorten the named/previous clip may intentionally
    // leave exact length and source edge to the editor. This is directional
    // authority, not permission to alter a guessed target or playback speed.
    const bool direction=EditOutcome::any(prompt,{"剪短","缩短","再短","短一点","短一些","节奏快一点","节奏快一些","更紧凑","节奏更快"});
    const bool forbidden=EditOutcome::any(prompt,{"不要剪短","不剪短","不用剪","不要缩短","别缩短","别剪","不需要剪","只给建议","只解释","告诉我怎么","先告诉","先讨论","不要执行","只咨询","不修改草稿","不动时间线","播放速度","倍速","快放","变速"});
    const bool descriptive=EditOutcome::any(prompt,{"太长","有点长","拖沓","拖得","过长","再短","继续缩短","剪短","缩短"});
    r.shortenDirection=material&&direction&&descriptive&&!forbidden&&EditRequest::classify(prompt,material)!=EditRequest::Kind::Advice;
    if(r.shortenDirection){r.action=true;r.effects.remove("timeline");r.effects.insert("trim");}
    r.historical=EditOutcome::any(prompt,{"刚才改过的那段","刚才修改的那段","刚刚改过的那段","刚才剪过的片段","刚才那段","刚才的片段","同一段","继续缩短","再短","再剪短","再缩短"});
    r.currentObject=EditOutcome::any(prompt,{"选中的视频","选中片段","所选片段","当前片段","这一段","这个片段"});
    const bool question=EditOutcome::any(prompt,{"怎么","如何","怎样","为什么","教程","步骤","办法","效果怎么样","是什么","有哪些","会不会","能否","可不可以","吗","？","?"});
    const bool askAction=EditOutcome::any(prompt,{"帮我","替我","直接执行"});
    r.readOnly=!r.action&&(question&&!askAction||EditRequest::classify(prompt,material)==EditRequest::Kind::Advice);
    static const QRegularExpression atom(QStringLiteral(R"((倒数)?第([0-9０-９零〇一二两三四五六七八九十百]+)(个|段|条|行|首)(?:的)?(视频片段|视频|镜头|字幕文字|现有文字|字幕|画面|配音片段|旁白片段|配音|旁白|音频片段|音频素材|音频|音轨|背景音乐|独立伴奏|音乐|配乐|伴奏|BGM|bgm|原声音轨|原声轨|音效轨|效果音|音效|原声|原音|声音|音量|文字|片段)?)"));
    static const QRegularExpression separators(QStringLiteral("[，,。；;！？!?\\n]+"));
    const auto clauses=prompt.split(separators,Qt::SkipEmptyParts);
    for(auto value:clauses){
        const auto clause=value.trimmed();
        if(EditOutcome::any(clause,{"项目名称","文件夹","连接配置","模型列表","账号","源文件","平台账户","第一个指令","第一条指令","第二条指令"}))continue;
        auto matches=atom.globalMatch(clause);
        while(matches.hasNext()){
            const auto m=matches.next();const auto n=number(m.captured(2));const auto classifier=m.captured(3),kind=m.captured(4);
            // Generic numbered tasks are not existing clips unless media or
            // a confident current timeline action supplies context.
            if(kind.isEmpty()&&classifier!="行"&&(!material||!r.action))continue;
            r.scoped=true;
            const auto before=clause.left(m.capturedStart()),after=clause.mid(m.capturedEnd());
            const bool music=QStringList{"音乐","背景音乐","配乐","独立伴奏","伴奏","BGM","bgm"}.contains(kind);
            const bool voice=QStringList{"配音片段","旁白片段","配音","旁白"}.contains(kind);
            const QString role=QStringList{"原声音轨","原声轨"}.contains(kind)?QStringLiteral("original"):
                QStringList{"音效轨","效果音","音效"}.contains(kind)?QStringLiteral("effect"):QString();
            const bool audio=music||!role.isEmpty()||QStringList{"音轨","音频","音频片段","音频素材"}.contains(kind);
            QString track=classifier=="行"||QStringList{"字幕","字幕文字","现有文字","文字"}.contains(kind)?"subtitle":
                voice?"voice":audio?"audio":"video";
            // Unknown role cannot disappear into a numbered video. Keep an
            // unresolved mention to block guessed target/selection fallback.
            // A bare 段/个 followed directly by a timeline operation retains
            // historical video shorthand; 条/首 without role never counts video.
            if((classifier=="首"&&!music)||(classifier=="条"&&(kind.isEmpty()||QStringList{"原声","原音","声音","音量"}.contains(kind)))||
               (kind.isEmpty()&&classifier!="行"&&!EditOutcome::starts(after,
                   {"静音","无声","裁","剪","保留","只留","删除","移除","删","淡入","淡出","音量","原声","原音","声音","前","后","开头","末尾","结尾","不动","不要动","保持","时长","长度","多长","多少","有多","不改","太长","有点长","过长","拖沓","剪短","缩短"})))
                track=QString();
            else if(kind=="片段")track="homogeneous";
            if(track=="subtitle")r.existingCaption=true;
            // A protected ordinal cannot grant mutation scope. Mixed
            // positive/negative wording in one clause stays conservative.
            const bool protect=EditOutcome::any(before,{"不要","不用","不必","不是","别","不改"})||
                EditOutcome::any(after,{"不要动","不用处理","别动","不改","保持原样","保持不变"});
            r.mentions.append({n,track,!m.captured(1).isEmpty(),protect,music,role});
        }
    }
    if(EditOutcome::any(prompt,{"现有字幕","原来的字幕","选中的字幕","当前字幕","旧字幕","这条字幕","那条字幕"})){
        r.scoped=true;r.existingCaption=true;
    }
    if(r.historical||r.currentObject||EditOutcome::any(prompt,{"刚才的","它的原声","它的声音","上一段","下一段"}))r.scoped=true;
    // Bare “名为” is common in output-file/project naming; only a real
    // timeline object can imply an unresolved named existing clip.
    static const QRegularExpression namedClip(QStringLiteral(
        R"((?:片段|镜头|视频|字幕|音轨)[^，。；\n]{0,6}(?<!文件)(?:名为|叫作|名称为)|(?<!文件)(?:名为|叫作|名称为)\s*引文\s*(?:的)?(?:片段|镜头|视频|字幕|音轨))"));
    if(namedClip.match(prompt).hasMatch())r.scoped=true;
    // A literal replacement on an existing caption is not an invitation to
    // add a new subtitle, even if an older parser missed the verb.
    if(r.existingCaption&&quoted&&!r.readOnly){r.action=true;r.effects.insert("caption");}
    r.explicitNew=!r.existingCaption&&EditOutcome::any(prompt,{"添加","新增","加一条","加一张","加个","生成字幕","插入"})&&
        !EditOutcome::any(prompt,{"替换","修改现有","改成","换成","原来的","只改"});
    const bool timing=EditOutcome::any(prompt,{"毫秒","秒","帧","入点","出点","开头","末尾","结尾","半段","百分","%","％","一半"});
    const bool constraints=EditOutcome::any(prompt,{"其他","其余","保留","保持","不动","不变","不要","别碰","别改","不重排","空位","原位置","原样"});
    // A scoped edit with any explicit precision/protection or replacement
    // requires an independently bound plan; broad creative operations and
    // unambiguous standalone legacy operations retain their existing flow.
    const bool unresolvedEffect=r.effects.contains("trim")||r.effects.contains("fade")||r.effects.contains("caption")||
        (r.effects.contains("sound")&&!EditOutcome::any(prompt,{"静音","无声","关掉原声","关掉声音"}));
    r.requiresBound=r.scoped&&(owner.hasLiteral||r.existingCaption||timing||constraints||r.mentions.size()>1||clauses.size()>1||unresolvedEffect)&&!r.explicitNew;
    return r;
}
// 1=proven music, 0=known other, -1=unknown role. Even a sole
// independent imported recording may be an interview or an effect.
// Its unique identity supports an explicit audio ordinal or selection,
// never a guessed soundtrack role.
inline int musicRole(const QJsonObject&,const QJsonObject&row){
    if(row["track"]!="audio")return 0;
    const auto kind=row["libraryAudioKind"].toString();
    if(kind=="music")return 1;
    if(!kind.isEmpty()||!row["separatedFrom"].toString().isEmpty()||!row["audioStem"].toString().isEmpty())return 0;
    return -1;
}
inline int independentAudioRole(const QJsonObject&row,const QString&role){
    if(row["track"]!="audio")return 0;
    const auto kind=row["libraryAudioKind"].toString(),stem=row["audioStem"].toString();
    const bool separated=!row["separatedFrom"].toString().isEmpty();
    if(role=="original")return separated&&(stem.isEmpty()||stem=="original")?1:0;
    if(role=="effect"){
        if(kind=="effect")return 1;
        return kind.isEmpty()&&!separated&&stem.isEmpty()?-1:0;
    }
    return 1;
}
inline QString resolve(const QJsonObject&doc,const Mention&m){
    if(!m.literalName.isEmpty())return OwnerLocator::resolveVisible(doc,{0,0,OwnerLocator::Kind::ExplicitName,m.literalName,m.literalRole,false}).id;
    if(m.ordinal<1||m.track.isEmpty())return {};
    auto track=m.track;
    if(track=="homogeneous"){
        QSet<QString> tracks;
        for(auto v:doc["clips"].toArray())tracks.insert(v.toObject()["track"].toString());
        if(tracks.size()!=1)return {};
        track=*tracks.begin();
        if(!QStringList{"video","audio","voice","subtitle"}.contains(track))return {};
    }
    QList<QJsonObject> rows;QSet<QString> lanes,ids;
    for(auto v:doc["clips"].toArray()){
        const auto c=v.toObject();if(c["track"]!=track)continue;
        if(m.musicOnly){const auto role=musicRole(doc,c);if(role<0)return {};if(!role)continue;}
        if(!m.audioRole.isEmpty()){const auto role=independentAudioRole(c,m.audioRole);if(role<0)return {};if(!role)continue;}
        const auto id=c["id"].toString();if(id.isEmpty()||ids.contains(id)||c["disabled"].toBool())return {};
        if(track=="video"){
            const auto assetId=c["assetId"].toString();bool found=false;
            for(auto av:doc["assets"].toArray()){
                const auto asset=av.toObject();
                if(asset["id"]==assetId){if(asset["kind"]!="video")return {};found=true;break;}
            }
            if(!found)return {};
        }
        ids.insert(id);lanes.insert(c["videoLane"].toString());rows.append(c);
    }
    if(lanes.size()>1||m.ordinal>rows.size())return {};
    std::stable_sort(rows.begin(),rows.end(),[](const auto&a,const auto&b){return a["startMs"].toInteger()<b["startMs"].toInteger();});
    for(qsizetype i=1;i<rows.size();++i)if(rows[i]["startMs"]==rows[i-1]["startMs"])return {};
    const auto row=rows.at(m.reverse?rows.size()-m.ordinal:m.ordinal-1);
    return row["id"].toString();
}
inline QSet<QString> targets(const QJsonObject&doc,const Request&r,bool protect){
    QSet<QString> result;
    for(const auto&m:r.mentions)if(m.protectedTarget==protect){const auto id=resolve(doc,m);if(!id.isEmpty())result.insert(id);}
    return result;
}
// A narrowly bounded older operation may accept a provider's candidate
// subrange only when the user explicitly fixes its duration but does not
// specify an edge. Multiple clauses must bind separate unique existing IDs.
struct LegacyAllowance {QString clipId,type;qint64 duration=0;};
inline QList<LegacyAllowance> legacyAllowances(const QJsonObject &doc,QString prompt,const QString &referenceTarget={}){
    const auto whole=inspect(prompt,true);
    if(ClauseCertificate::priorDirectionalShortenSpeech(prompt)){
        const auto row=referenceRow(doc,referenceTarget);
        if(referenceTarget.isEmpty()||row.value("track")!="video"||row.value("disabled").toBool())return {};
        return {{referenceTarget,"trim",0}};
    }
    // The model may choose a sensible shorter source subrange when the
    // user expresses only a shortening direction for one proven object.
    // Exact edge/time/percentage/source-audio length constraints are not
    // silently converted into a discretionary trim.
    const bool precise=EditOutcome::any(prompt,{"秒","帧","开头","起头","尾部","末尾","结尾","前半","后半","入点","出点","%","％","百分","一半","音量","原声","原音","声音","速度","倍速"});
    auto wholeIds=targets(doc,whole,false);const auto wholeProtected=targets(doc,whole,true);
    if(wholeIds.isEmpty()&&!referenceTarget.isEmpty()&&(whole.historical||whole.currentObject))wholeIds.insert(referenceTarget);
    bool onlyDirection=true;
    const bool completeDirection=ClauseCertificate::ownerArbitrationEnabled()&&ClauseCertificate::directionalShortenSpeech(prompt);
    static const QRegularExpression directionClauses(QStringLiteral("[，,。；;！？!?\n]+"));
    for(const auto &clause:prompt.split(directionClauses,Qt::SkipEmptyParts)){
        const bool shortenClause=EditOutcome::any(clause,{"太长","有点长","拖沓","拖得","过长","再短","剪短","缩短","短一点","短一些","节奏快","更紧凑","节奏更快"});
        const bool protective=EditOutcome::any(clause,{"保留","保持","不动","不改","原样","别动","不变"});
        const bool otherAction=EditOutcome::any(clause,{"添加","新增","生成","删除","移除","替换","加上","配乐","转场","导出","改成","写成","换成"});
        // A pure locator is allowed only when the complete directional
        // grammar independently consumes it and the active trim clause.
        const bool locatorTopic=completeDirection&&ClauseCertificate::classifySpan(clause,false)==ClauseCertificate::Act::Topic;
        if((!shortenClause&&!protective&&!locatorTopic)||otherAction){onlyDirection=false;break;}
    }
    if(whole.shortenDirection&&onlyDirection&&!precise&&whole.effects==QSet<QString>{"trim"}&&wholeIds.size()==1&&!wholeProtected.contains(*wholeIds.begin())){
        const auto id=*wholeIds.begin();bool video=false;
        for(auto v:doc["clips"].toArray())if(v.toObject()["id"]==id&&v.toObject()["track"]=="video")video=true;
        if(video)return {{id,"trim",0}};
    }
    static const QRegularExpression literal(QStringLiteral(R"re(「[^」]*」|“[^”]*”|"[^"]*"|『[^』]*』)re"));
    static const QRegularExpression separators(QStringLiteral("[，,。；;！？!?\n]+"));
    static const QRegularExpression length(QStringLiteral(
        R"((?:缩短(?:到|为|成)|缩至|剪成|裁成|裁短到)\s*([0-9０-９]+(?:\.[0-9０-９]+)?|[一二两三四五六七八九十]+|半)\s*(毫秒|秒))"));
    prompt.replace(literal,QStringLiteral(" 引文 "));
    QList<LegacyAllowance> result;QSet<QString> seen;
    for(const auto &c:prompt.split(separators,Qt::SkipEmptyParts)){
        const auto req=inspect(c,true);
        if(!req.action){
            const bool protective=EditOutcome::any(c,{"不要动","别动","保持","保留","不变","原样","不导出","不要导出","不要修改"})||
                (!req.mentions.isEmpty()&&std::all_of(req.mentions.begin(),req.mentions.end(),[](const auto&m){return m.protectedTarget;}));
            if(protective||req.readOnly)continue;
            // Unknown additional sentences cannot be silently dropped from
            // a scoped edit; wait for a better independently grounded plan.
            return {};
        }
        if(!req.scoped||req.explicitNew||req.effects.size()!=1)return {};
        auto ids=targets(doc,req,false);const auto protectedIds=targets(doc,req,true);
        if(ids.isEmpty()&&!referenceTarget.isEmpty()&&(req.historical||req.currentObject))ids.insert(referenceTarget);
        if(ids.size()!=1||protectedIds.contains(*ids.begin())||seen.contains(*ids.begin()))return {};
        const auto id=*ids.begin(),family=*req.effects.begin();
        LegacyAllowance a{id,{},0};
        if(family=="remove"&&!EditOutcome::any(c,{"秒","帧","开头","结尾","原声","原音","声音","部分","收拢","向前移","自动填充"}))
            a.type="remove";
        else if(family=="sound"&&EditOutcome::any(c,{"静音","无声","关掉原声","关掉声音"})&&
            !EditOutcome::any(c,{"秒","帧","半","%","％","部分","字幕","分离"}))a.type="volume";
        else if(family=="trim"&&!EditOutcome::any(c,{"开头","起头","末尾","结尾","前半","后半","头上","尾部","入点","出点","从头","从尾"})){
            auto match=length.match(c);if(!match.hasMatch())return {};
            auto raw=match.captured(1);
            for(auto &ch:raw)if(ch>=QChar(0xff10)&&ch<=QChar(0xff19))ch=QChar(ushort(ch.unicode()-0xff10+'0'));
            bool ok=false;double value=raw.toDouble(&ok);
            if(!ok){const auto n=number(raw);value=raw=="半"?.5:n;}
            const auto multiplier=match.captured(2)=="秒"?1000.:1.;
            const double ms=value*multiplier;if(!std::isfinite(ms)||ms<1||ms>2147483647||std::floor(ms)!=ms)return {};
            a.type="trim";a.duration=qint64(ms);
        }else return {};
        if(a.type.isEmpty()||result.size()>=4)return {};
        seen.insert(id);result.append(a);
    }
    return result;
}
inline bool planBeforeMatches(const QJsonObject &job,const QJsonObject &entry,int index,const QJsonObject &doc,const QJsonObject &prior) {
    if(entry["beforeSemanticHash"].toString().size()!=64||entry["beforeSemanticHash"]!=semanticHash(doc))return false;
    const auto binding=job["scopeAtSend"].toObject();
    if(index==0)return matches(binding,job["projectId"].toString(),job["messageId"].toString(),job["prompt"].toString(),doc);
    const auto plan=job["scopeBoundSteps"].toArray();
    return index>0&&index<plan.size()&&prior["stepId"]==plan.at(index-1).toObject()["stepId"]&&
        prior["projectId"]==job["projectId"]&&prior["afterRevision"]==doc["revision"]&&
        doc["revision"].toInteger(-1)==binding["revision"].toInteger(-2)+index&&
        prior["afterHash"].toString().size()==64&&prior["afterHash"]==snapshotHash(doc);
}
}
