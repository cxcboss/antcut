#pragma once
#include "clausecertificate.h"
#include <QJsonObject>
#include <QJsonArray>
#include <QSet>
#include <QRegularExpression>

// Host-only owner locator syntax. A literal is never a positional number,
// a provider alias, or a substring search. Keep original UTF-16 spans and
// exact label bytes separately from the finite action grammar's normalization.
namespace OwnerLocator {
enum class Kind { ExplicitName, BareLiteral, ExplicitOrdinal, UnresolvedLiteral };
struct Literal {qsizetype begin=0,length=0;Kind kind=Kind::UnresolvedLiteral;QString label,role;bool protectedTarget=false;};
struct Positional {qsizetype begin=0,length=0;QString surface,number,role,classifier,media;bool reverse=false;};
struct Turn {QList<Literal> literals;QList<Positional> positional;bool hasLiteral=false,complete=true;};
struct Resolved {QString id,assetId,labelSource;QJsonObject row,asset;int count=0;bool valid()const{return count==1&&!id.isEmpty()&&!row.isEmpty()&&!asset.isEmpty();}};
inline const QString&rolePattern(){static const QString p=QStringLiteral("(?:视频片段|视频|镜头|画面|音频片段|音频素材|独立音轨|音频|音轨|配音片段|旁白片段|配音|旁白|原声音轨|原声轨|原音轨|背景音乐音轨|背景音乐|独立伴奏|配乐音轨|音乐轨|伴奏轨|配乐|伴奏|音乐|(?i:bgm)|效果音轨|音效轨|效果音|音效|字幕文字|现有文字|字幕|文字|片段)");return p;}
inline QString role(const QString&s){
    if(QStringList{"视频片段","视频","镜头","画面"}.contains(s))return "video";
    if(QStringList{"音频片段","音频素材","独立音轨","音频","音轨"}.contains(s))return "audio";
    if(QStringList{"配音片段","旁白片段","配音","旁白"}.contains(s))return "voice";
    if(QStringList{"原声音轨","原声轨","原音轨"}.contains(s))return "original";
    if(QStringList{"背景音乐音轨","背景音乐","独立伴奏","配乐音轨","音乐轨","伴奏轨","配乐","伴奏","音乐"}.contains(s)||s.compare("bgm",Qt::CaseInsensitive)==0)return "music";
    if(QStringList{"效果音轨","音效轨","效果音","音效"}.contains(s))return "effect";
    if(QStringList{"字幕文字","现有文字","字幕","文字"}.contains(s))return "subtitle";
    return {};
}
// A generic media role plus its reflexive qualifier denotes a role in
// the current document, never an unquoted visible label. Quoted/marked
// actual labels still use the explicit owner locator grammar.
inline const QString&reflexiveRolePattern(){static const QString p=rolePattern()+QStringLiteral("(?:本身|自身)");return p;}
inline QString reflexiveRole(const QString&s){
    static const QRegularExpression r("^("+rolePattern()+")(?:本身|自身)(?:的)?$");
    const auto m=r.match(s);return m.hasMatch()?role(m.captured(1)):QString();
}
inline bool rolesAgree(const QString&a,const QString&b){return a.isEmpty()||b.isEmpty()||a==b;}
inline int roleCertainty(const QJsonObject&row,const QString&kind){
    const auto track=row["track"].toString(),known=row["libraryAudioKind"].toString(),stem=row["audioStem"].toString();
    const bool separated=!row["separatedFrom"].toString().isEmpty();
    if(!QStringList{"video","audio","voice"}.contains(track))return 0;
    if(kind.isEmpty())return 1;
    if(kind=="music"||kind=="effect"){
        if(track!="audio")return 0;if(known==kind)return 1;
        return known.isEmpty()&&!separated&&stem.isEmpty()?-1:0;
    }
    if(kind=="original")return track=="audio"&&separated&&(stem.isEmpty()||stem=="original")?1:0;
    return track==kind?1:0;
}
inline bool roleMatches(const QJsonObject&row,const QString&kind){return roleCertainty(row,kind)==1;}
// Mirrors the actually displayed ordinary timeline label, not hidden
// row.name, source filesystem basename, or synthesized provider aliases.
// Detached/stem and generated special roles are conservative: only the
// visibly rendered exact ordinary label can be a selector in this stage.
inline QString visibleLabel(const QJsonObject&row,const QJsonObject&asset,QString*source=nullptr){
    if(!roleMatches(row,{})||asset.isEmpty())return {};
    const auto text=row["text"].toString(),name=asset["name"].toString();
    if(!row["audioStem"].toString().isEmpty()){
        if(source)*source="asset.name";return name;
    }
    auto label=text.isEmpty()?name:text;
    if(label.isEmpty())return {}; // the generic UI fallback “片段” is not a name
    if(source)*source=text.isEmpty()?QStringLiteral("asset.name"):QStringLiteral("row.text");
    if(!row["separatedFrom"].toString().isEmpty())label=QStringLiteral("原声 · ")+label;
    return label;
}
inline Resolved resolveVisible(const QJsonObject&doc,const Literal&loc){
    Resolved out;if(loc.label.isEmpty()||loc.kind==Kind::UnresolvedLiteral||doc["id"].toString().isEmpty())return out;
    QJsonObject assets;QSet<QString> ids;
    for(auto v:doc["assets"].toArray()){
        const auto a=v.toObject();const auto aid=a["id"].toString();if(aid.isEmpty()||assets.contains(aid))return {};assets[aid]=a;
    }
    for(auto v:doc["clips"].toArray()){
        const auto row=v.toObject();const auto id=row["id"].toString();if(id.isEmpty()||ids.contains(id))return {};ids.insert(id);
        const auto certainty=roleCertainty(row,loc.role);if(!certainty)continue;
        const auto aid=row["assetId"].toString();const auto asset=assets[aid].toObject();QString source;
        if(visibleLabel(row,asset,&source)!=loc.label)continue;
        ++out.count;
        // Disabled or incoherent duplicate names still make the owner
        // reference ambiguous; never hide that duplicate by picking another.
        if(out.count!=1||certainty!=1||row["disabled"].toBool()||asset.isEmpty()||aid.isEmpty()){out.id.clear();continue;}
        out.id=id;out.assetId=aid;out.row=row;out.asset=asset;out.labelSource=source;
    }
    if(out.count!=1)out.id.clear();return out;
}
inline const QString&slotPrefix(){
    // Only a target grammatical slot, not an occurrence inside arbitrary
    // prose or a replacement caption. Include existing finite verb-first
    // and local negative-protection forms; no external/project naming.
    static const QString p=QStringLiteral("(?:(?:请你|请您|帮我|替我|麻烦你|麻烦|请|直接|现在|立刻|马上|先|再|继续|仅针对|只针对|只对|仅对|只在|仅在|针对|在|于|从|只调整|仅调整|只修改|只|仅|把|将|对|给|关于|对于|静音|关闭原声|关掉原声|关闭声音|关掉声音|剪掉|裁掉|截掉|保留|分割|切开|缩短|不要动|不要改|不要修改|别动|别改|不改|保持)\\s*)*");
    return p;
}
inline const QString&nameMarker(){static const QString p=QStringLiteral("(?:名为|名称为|名称叫|名字为|名字是|名字叫|名叫|叫作|叫做|编号为|标签为|标签名为)");return p;}
inline const QString&quotedPattern(){static const QString p=QStringLiteral("(?:「[^」]*」|『[^』]*』|“[^”]*”|‘[^’]*’|\\\"[^\\\"]*\\\")");return p;}
inline QString unquote(const QString&s){return s.size()>=2?s.mid(1,s.size()-2):QString();}
inline bool safeLiteral(const QString&s){static const QRegularExpression unsafe(QStringLiteral("[\\r\\n\\x{e000}\\x{e001}]"));return !s.isEmpty()&&s.size()<=256&&!s.contains(u'\0')&&!s.contains(u'/')&&!s.contains(u'\\')&&!s.contains(unsafe);}
inline bool followingAction(const QString&s){
    const auto tail=s.trimmed();if(tail.isEmpty())return true;
    static const QRegularExpression r(QStringLiteral("^(?:(?:的)?(?:原声|原音|声音|音量|增益|时长|长度|画面|在|于|从|原素材时间|源时间|工程时间|项目时间|开头|末尾|片头|片尾|静音|关闭|关掉|无声|剪|裁|截|切|分割|保留|删除|移除|缩短|调整|调低|调高|调到|设为|设置|不要|别|不动|保持|有多|多长|多少|是什么|叫什么|在哪|是否))"));
    return r.match(tail).hasMatch();
}
inline bool directOperand(const QString&s){
    static const QRegularExpression punctuation(QStringLiteral("[\\s，,。；;！？!?：:「」『』“”‘’\\\"]"));
    if(!safeLiteral(s)||s.contains(punctuation))return false;
    // Existing positional/selection/history/whole and time/range grammar
    // owns these operands. An ordinary direct name cannot hide them.
    static const QRegularExpression reserved(QStringLiteral("^(?:第|倒数|首段|首个|最后|末段|中间|当前|现在|目前|现有|原来的|原有|已有|选中|所选|已选|已经|已|这|那|它|刚|上次|上轮|上一轮|上一回|上回|之前|此前|先前|同一|所有|全部|整个|整片|全片|原素材|原片|原视频|源素材|素材库|原始素材|导入的素材|原来的素材|原有素材|每|其他|其余|一段|一个|两段|开头|末尾|结尾|前面|后面|名为|名称为|名叫|叫作|叫做|编号为|标签为)"));
    static const QRegularExpression compound(QStringLiteral("(?:毫秒|秒|分钟|帧|百分之|%|％|和|以及|与|及|、|之间|部分)"));
    if(reserved.match(s).hasMatch()||compound.match(s).hasMatch())return false;
    // Generic role nouns retain their semantic role even if an actual
    // clip is coincidentally displayed with that string. Optional 的 is
    // grammar, not an alternative visible name. Explicit markers/quotes
    // remain available for a real literal bearing the same characters.
    static const QRegularExpression bareRole("^"+rolePattern()+"(?:的)?$");
    static const QRegularExpression generic(QStringLiteral("^(?:原声|原音|声音|音量|字幕|素材|草稿|时间线|项目|工程)(?:的)?$"));
    return !bareRole.match(s).hasMatch()&&!generic.match(s).hasMatch()&&reflexiveRole(s).isEmpty();
}
inline bool directTail(const QString&s){
    const auto tail=s.trimmed();
    static const QRegularExpression gain(QStringLiteral("^(?:的)?(?:原声音量|原音音量|声音音量|音量|增益|原声|原音|声音)(?:再)?(?:调整|调节|调低|调高|降低|提高|减少|增加|下调|上调|调到|调为|调成|设为|设置|设成|改为|改成|降到|升到|乘以|静音|关掉|关闭)"));
    static const QRegularExpression operation(QStringLiteral("^(?:的)?(?:静音|关闭原声|关掉原声|关闭声音|关掉声音|设为静音|设置为静音|剪掉|裁掉|截掉|剪短|裁短|分割|切开|删除|移除|淡入|淡出|移动|变速)"));
    static const QRegularExpression split(QStringLiteral("^(?:在|于)?(?:原素材时间|原视频时间|源时间|工程时间|项目时间|片段时间).*?(?:秒|毫秒).*?(?:分割|切开)"));
    // “剪成一部短片” describes composition, not a finite direct-name
    // operand. These geometrical verbs need a fully consumed duration
    // admission syntax; the native grammar still independently proves it.
    static const QRegularExpression geometry(QStringLiteral(R"(^(?:的)?(?:剪成|裁成|保留|缩短(?:到|为|至|成)?)(?:最后|最前|前|后|开头|末尾|片头|片尾)?(?:[0-9０-９]+(?:[.．][0-9０-９]+)?|[零〇一二两三四五六七八九十百千]+|半)(?:毫秒|秒钟|秒|分钟)(?:半)?(?:即可|就好|就行)?$)"));
    return gain.match(tail).hasMatch()||operation.match(tail).hasMatch()||split.match(tail).hasMatch()||geometry.match(tail).hasMatch();
}
inline Turn inspect(const QString&raw){
    Turn out;if(raw.isEmpty()||raw.size()>4096||raw.contains(u'\ue000')||raw.contains(u'\ue001')){out.complete=false;out.hasLiteral=raw.contains(u'\ue000')||raw.contains(u'\ue001');return out;}
    const auto speech=ClauseCertificate::classify(raw);
    static const auto prefix="^("+slotPrefix()+")";
    static const auto media="("+rolePattern()+")?";
    static const QString simple=QStringLiteral("([^\\s，,。；;！？!?：:「」『』“”‘’\\\"]{1,128}?)");
    static const QRegularExpression markedQuoted(prefix+media+"\\s*"+nameMarker()+"\\s*("+quotedPattern()+")\\s*(?:的\\s*)?"+media);
    static const QRegularExpression markedDelimited(prefix+media+"\\s*"+nameMarker()+"\\s*"+simple+"\\s*的\\s*("+rolePattern()+")");
    static const QRegularExpression markedProperty(prefix+media+"\\s*"+nameMarker()+"\\s*"+simple+"\\s*的()");
    // When a name has no grammatical delimiter, require a simple numeric
    // label token. Arbitrary unquoted strings need explicit quotes.
    static const QString numeric=QStringLiteral("(?:[A-Za-z]{0,4}[0-9０-９]+(?:号)?|[零〇一二两三四五六七八九十百千]+(?:号)?)(?:\\.[A-Za-z0-9]{1,8})?");
    static const QRegularExpression markedNumeric(prefix+media+"\\s*"+nameMarker()+"\\s*("+numeric+")()");
    static const QRegularExpression targetQuoted(prefix+media+"\\s*("+quotedPattern()+")\\s*(?:的\\s*)?"+media);
    static const QRegularExpression bare(prefix+"("+media+"\\s*("+numeric+")\\s*"+media+")");
    static const QRegularExpression markerHead(prefix+media+"\\s*"+nameMarker());
    static const QRegularExpression quoteHead(prefix+media+"\\s*[「『“‘\\\"]");
    static const QRegularExpression incompleteOrdinal(prefix+"第[0-9０-９零〇一二两三四五六七八九十百千]+(?:号)?(?:"+rolePattern()+")?");
    static const QRegularExpression directHead(QStringLiteral("^(?:(?:请你|请|帮我|替我|麻烦|直接|现在|再|继续|只|仅)\\s*)*(?:把|将|对|针对)\\s*"));
    QList<ClauseCertificate::Span> spans=speech.spans;
    if(!speech.complete){spans={{0,raw.size(),ClauseCertificate::Act::Unknown}};out.complete=false;}
    for(const auto&span:spans){
        const auto text=ClauseCertificate::text(raw,span);
        bool found=false;
        for(const auto*rule:{&markedQuoted,&markedDelimited,&markedProperty,&markedNumeric,&targetQuoted}){
            const auto m=rule->match(text);if(!m.hasMatch())continue;
            const auto left=role(m.captured(2)),right=role(m.captured(4));
            const auto label=rule==&markedQuoted||rule==&targetQuoted?unquote(m.captured(3)):m.captured(3);
            const bool directQuote=rule==&targetQuoted;
            if(directQuote&&left.isEmpty()&&right.isEmpty()&&!m.captured(1).contains("把")&&!m.captured(1).contains("将")&&
               !m.captured(1).contains("静音")&&!m.captured(1).contains("剪")&&!m.captured(1).contains("分割"))continue;
            const auto end=m.capturedEnd();
            if(!followingAction(text.mid(end)))continue;
            const auto start=m.capturedEnd(1);
            const bool valid=safeLiteral(label)&&rolesAgree(left,right);
            out.hasLiteral=true;out.complete&=valid;
            out.literals.append({span.start+start,end-start,valid?Kind::ExplicitName:Kind::UnresolvedLiteral,label,left.isEmpty()?right:left,span.act==ClauseCertificate::Act::LocalHold});
            found=true;break;
        }
        if(found)continue;
        const auto m=bare.match(text);
        if(m.hasMatch()&&followingAction(text.mid(m.capturedEnd()))){
            const auto left=role(m.captured(3)),right=role(m.captured(5));
            const auto label=m.captured(2).trimmed();const bool valid=safeLiteral(label)&&rolesAgree(left,right);
            out.hasLiteral=true;out.complete&=valid;
            out.literals.append({span.start+m.capturedStart(2),m.capturedLength(2),valid?Kind::BareLiteral:Kind::UnresolvedLiteral,label,left.isEmpty()?right:left,span.act==ClauseCertificate::Act::LocalHold});continue;
        }
        const auto incomplete=incompleteOrdinal.match(text);
        if(markerHead.match(text).hasMatch()||(quoteHead.match(text).hasMatch()&&!speech.complete)||
           (incomplete.hasMatch()&&followingAction(text.mid(incomplete.capturedEnd())))){
            out.hasLiteral=true;out.complete=false;continue;
        }
        // A bound nonnumeric direct operand can be a real visible name.
        // Enumerate syntactic boundaries, never search document substrings.
        // An ambiguous boundary is unresolved; even a unique boundary
        // must subsequently match an exact visible current label.
        const auto head=directHead.match(text);
        if(head.hasMatch()){
            const auto start=head.capturedEnd();QList<qsizetype> ends;
            for(qsizetype end=start+1;end<=qMin(text.size(),start+128);++end){
                const auto label=text.mid(start,end-start);
                if(directTail(text.mid(end))&&directOperand(label))ends.append(end);
            }
            if(!ends.isEmpty()){
                out.hasLiteral=true;out.complete&=ends.size()==1;
                if(ends.size()==1)out.literals.append({span.start+start,ends.first()-start,Kind::BareLiteral,text.mid(start,ends.first()-start),{},span.act==ClauseCertificate::Act::LocalHold});
                continue;
            }
        }
        // Unsupported discourse must not erase a clearly marked/numeric
        // literal operand in a present finite directive. This secondary
        // recognition reuses literal syntax but grants NO locator authority.
        if(span.act==ClauseCertificate::Act::EditNow){
            static const QRegularExpression cue(QStringLiteral("(?:针对|把|将|对|让)"));
            auto hits=cue.globalMatch(ClauseCertificate::masked(raw,span));
            while(hits.hasNext()){
                const auto hit=hits.next();if(hit.capturedStart()==0)continue;
                auto tail=text.mid(hit.capturedStart());if(tail.startsWith("让"))tail.remove(0,1);
                bool suspect=markerHead.match(tail).hasMatch();
                for(const auto*rule:{&markedQuoted,&markedDelimited,&markedProperty,&markedNumeric,&targetQuoted,&bare}){
                    const auto trial=rule->match(tail);
                    if(trial.hasMatch()&&directTail(tail.mid(trial.capturedEnd()))){suspect=true;break;}
                }
                if(suspect){out.hasLiteral=true;out.complete=false;break;}
            }
        }
    }
    // Explicit positional words remain distinct from bare literal labels.
    // Mask recognized names before recording positional-looking text.
    auto masked=ClauseCertificate::masked(raw,{0,raw.size()});for(const auto&l:out.literals)for(qsizetype i=l.begin;i<l.begin+l.length&&i<masked.size();++i)masked[i]=u' ';
    static const QRegularExpression ordinal("((?:倒数)?)第([0-9０-９零〇一二两三四五六七八九十百千]+)(个|段|条)(?:的)?("+rolePattern()+")?");
    auto matches=ordinal.globalMatch(masked);while(matches.hasNext()){
        const auto m=matches.next();const auto kind=role(m.captured(4));
        out.positional.append({m.capturedStart(),m.capturedLength(),raw.mid(m.capturedStart(),m.capturedLength()),m.captured(2),kind,m.captured(3),m.captured(4),!m.captured(1).isEmpty()});
    }
    static const QRegularExpression edge("(首段|首个|最后(?:一)?(?:段|个|条)|末段|中间的|中间)(?:的)?("+rolePattern()+")");
    matches=edge.globalMatch(masked);while(matches.hasNext()){
        const auto m=matches.next();const auto pos=m.captured(1);out.positional.append({m.capturedStart(),m.capturedLength(),raw.mid(m.capturedStart(),m.capturedLength()),pos.startsWith("中间")?QString():QStringLiteral("1"),role(m.captured(2)),{},m.captured(2),pos.startsWith("最后")||pos=="末段"});
    }
    return out;
}
inline QString mask(const QString&raw,const Turn&t){
    // A neutral target placeholder retains clause locality. Removing the
    // object altogether would turn “别动 <named clip>” into a global hold.
    auto out=raw;for(const auto&l:t.literals){
        const auto placeholder=QStringLiteral("指定片段").left(l.length);
        for(qsizetype i=0;i<l.length&&l.begin+i<out.size();++i)out[l.begin+i]=i<placeholder.size()?placeholder.at(i):u' ';
    }
    return out;
}
inline QString token(const Literal&l){return QString(u'\ue000')+QString::fromLatin1(l.label.toUtf8().toHex())+"_"+l.role+QString(u'\ue001');}
inline QString tokenPattern(){return QStringLiteral("\\x{e000}[0-9a-f]+_(?:video|audio|voice|music|original|effect|subtitle)?\\x{e001}");}
inline Literal decodeToken(const QString&s){
    static const QRegularExpression r(QStringLiteral("^\\x{e000}([0-9a-f]+)_(video|audio|voice|music|original|effect|subtitle)?\\x{e001}$"));
    const auto m=r.match(s);if(!m.hasMatch()||m.captured(1).size()%2)return {};
    const auto bytes=QByteArray::fromHex(m.captured(1).toLatin1());const auto label=QString::fromUtf8(bytes);
    if(!safeLiteral(label)||label.toUtf8()!=bytes)return {};
    return {0,s.size(),Kind::ExplicitName,label,m.captured(2),false};
}
inline QString rewrite(const QString&raw,const Turn&t){auto out=raw;for(qsizetype i=t.literals.size();i>0;--i){const auto&l=t.literals.at(i-1);out.replace(l.begin,l.length,token(l));}return out;}
}
