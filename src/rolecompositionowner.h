#pragma once
#include "rolecompositionplan.h"
#include "clausecertificate.h"
#include "legacygrammar.h"
#include "ownerlocator.h"
#include <QRegularExpression>
#include <QStringView>
#include <cmath>

// Host-only, additive deterministic owner schedule. Never send this object
// to a provider. No source inspection, grant construction, writes, receipts,
// or cue discovery take place here. A Ready schedule still needs independent
// owner/lease/document bindings and actual held-source qualification.
namespace RoleCompositionOwner {
namespace P=RoleCompositionPlan;
enum class State { Other, NeedsChoice, Ready };
struct Result { State state=State::Other; QJsonObject schedule; QString question; };
namespace Detail {
inline QRegularExpression rx(const QString&s){return QRegularExpression(s,QRegularExpression::CaseInsensitiveOption);}
inline bool exact(const QString&s,const QString&r){return rx("^(?:"+r+")$").match(s).hasMatch();}
inline QString numeric(QString s){for(auto &c:s){if(c>=u'０'&&c<=u'９')c=QChar(ushort(c.unicode()-u'０'+'0'));else if(c==u'．')c=u'.';}return s;}
inline QString numPat(){return QStringLiteral(R"((?:[0-9０-９]{1,6}(?:[.．][0-9０-９]{1,3})?|[零〇一二两三四五六七八九十百千]+(?:点[零〇一二三四五六七八九]{1,3})?|半))");}
inline QString unitPat(){return QStringLiteral("(?:毫秒|秒钟|秒|分钟|分)");}
inline QString clockPat(){return QStringLiteral(R"((?:[0-9０-９]{1,2}[:：])?[0-9０-９]{1,2}[:：][0-9０-９]{2}(?:[.．][0-9０-９]{1,3})?)");}
inline QString timePat(){const auto n=numPat();return "(?:"+n+"\\s*(?:分钟|分)\\s*"+n+"\\s*(?:秒钟|秒)|"+n+"\\s*(?:分钟|分|秒钟|秒)半|"+n+"\\s*"+unitPat()+"|"+clockPat()+")";}
// Decimal milliseconds are exact, never rounded fractional edits. Reuse the
// finite owner's exact Chinese positional integer parser (no colloquial guesses).
inline qint64 scaled(QString token,qint64 scale){
    token=numeric(token.trimmed());if(token=="半")return scale%2? -1:scale/2;
    token.replace(u'点',u'.');const auto parts=token.split(u'.');if(parts.size()>2||parts.first().isEmpty())return -1;
    bool ok=false;auto whole=parts.first().toLongLong(&ok);if(!ok)whole=LegacyGrammar::chineseInteger(parts.first());
    if(whole<0||whole>1000000)return -1;
    qint64 fraction=0,denominator=1;
    if(parts.size()==2){const auto p=parts[1];if(p.isEmpty()||p.size()>3)return -1;
        for(const auto c:p){int d=c.isDigit()?c.digitValue():LegacyGrammar::chineseInteger(QString(c));if(d<0||d>9)return -1;
            fraction=fraction*10+d;denominator*=10;}}
    if((fraction*scale)%denominator)return -1;
    return whole*scale+fraction*scale/denominator;
}
inline qint64 time(QString token){
    token=numeric(token.trimmed());token.replace(u'：',u':');
    if(token.contains(u':')){
        const auto fields=token.split(u':');if(fields.size()<2||fields.size()>3)return -1;
        bool ok=false;const auto min=fields.at(fields.size()-2).toInt(&ok);if(!ok||min<0||(fields.size()==3&&min>59))return -1;
        const auto sec=scaled(fields.last(),1000);if(sec<0||sec>=60000)return -1;
        int h=0;if(fields.size()==3){h=fields.first().toInt(&ok);if(!ok||h<0)return -1;}
        return qint64(h)*3600000+qint64(min)*60000+sec;
    }
    auto compound=rx("^("+numPat()+")\\s*(?:分钟|分)\\s*("+numPat()+")\\s*(?:秒钟|秒)$").match(token);
    if(compound.hasMatch()){const auto minutes=scaled(compound.captured(1),60000),seconds=scaled(compound.captured(2),1000);return minutes<0||seconds<0||seconds>=60000?-1:minutes+seconds;}
    compound=rx("^("+numPat()+")\\s*(分钟|分|秒钟|秒)半$").match(token);
    if(compound.hasMatch()){const auto unit=compound.captured(2);const auto scale=unit=="分钟"||unit=="分"?60000:1000;const auto a=scaled(compound.captured(1),scale);return a<0?-1:a+scale/2;}
    const auto m=rx("^((?:"+numPat()+"))\\s*("+unitPat()+")$").match(token);
    if(!m.hasMatch())return -1;const auto u=m.captured(2);
    return scaled(m.captured(1),u=="毫秒"?1:u=="分钟"||u=="分"?60000:1000);
}
inline bool once(qint64&slot,qint64 n){if(n<0||slot>=0)return false;slot=n;return true;}
inline bool once(bool&slot){if(slot)return false;slot=true;return true;}
struct Clauses {QStringList rows;QString masked;bool complete=false,question=false;};
inline QChar endQuote(QChar c){return c==u'《'?u'》':ClauseCertificate::quoteEnd(c);}
inline Clauses clauses(const QString&prompt){
    Clauses out;if(prompt.isEmpty()||prompt.size()>4096||prompt.contains(u'\0')||prompt.contains(u'\ue000')||prompt.contains(u'\ue001'))return out;
    out.masked=prompt;QChar quote;
    for(qsizetype i=0;i<prompt.size();++i){const auto c=prompt.at(i);if(!quote.isNull()){out.masked[i]=u' ';if(c==quote)quote=QChar();continue;}
        if(!(quote=endQuote(c)).isNull())out.masked[i]=u' ';}
    if(!quote.isNull())return out;
    // Preserve order-connectors as the next clause's first token. Delimit
    // literal text only outside quotes; the finite atom parser consumes the
    // entire remainder. This scanner confers no operation/role authority.
    static const auto connector=rx(R"(^(?:随后|接着|然后|再|最后|同时|并且|并(?=把|将|保留|保持|设置|使用|用|放|加|不|从|给|制作))(?=\s*(?:把|将|用|使用|选用|取|截取|剪取|裁取|放|加入|添加|(?:第[0-9０-９零〇一二两三四五六七八九十百]+段)|视频|画面|镜头|旁白|配音|音频|原音频|原声|字幕|SRT|配乐|音乐|音效|保留|保持|不|设置|画布|总时长|帧率|[「『“‘"《])))");
    qsizetype start=0;
    auto append=[&](qsizetype i){const auto t=prompt.mid(start,i-start).trimmed();if(!t.isEmpty())out.rows.append(t);};
    for(qsizetype i=0;i<prompt.size();++i){const auto c=out.masked.at(i);
        if(c==u'?'||c==u'？')out.question=true;
        if(QStringLiteral("，,；;。！!？?\n").contains(c)){append(i);start=i+1;}
        else if(i>start&&c==prompt.at(i)&&!c.isSpace()&&!out.masked.mid(start,i-start).trimmed().isEmpty()&&connector.matchView(QStringView(prompt).mid(i)).hasMatch()){
            append(i);start=i;
        }
        if(out.rows.size()>16)return out;
    }
    append(prompt.size());out.complete=!out.rows.isEmpty()&&out.rows.size()<=16;return out;
}
inline QString lead(QString s){static const auto p=rx(R"(^(?:(?:请你|请您|请|帮我|替我|麻烦你|麻烦您|麻烦|现在|立即|立刻|本次|这次|直接)\s*)+)");s=s.trimmed();s.remove(p);return s.trimmed();}
inline QString rolePat(){return QStringLiteral(R"((?:当前选中(?:的)?|目前选中(?:的)?|所选(?:的)?|选中(?:的)?|唯一(?:的)?|仅有(?:的)?|当前(?:项目|工程)?(?:中|里)?(?:的)?|本(?:项目|工程)(?:中|里)?(?:的)?|已导入(?:的)?|现有(?:的)?)*(?:视频素材|视频|画面|镜头|SRT字幕文件|SRT字幕素材|SRT字幕|字幕文件|字幕素材|字幕|SRT|外部音频素材|独立音频素材|原始音频素材|原声音频|原始音频|原音频|原声素材|原声轨|原声|旁白素材|旁白音轨|旁白轨|旁白|配音素材|配音|背景音乐|配乐素材|配乐轨|配乐|音乐素材|音乐|BGM|效果音轨|音效素材|音效轨|音效|效果音|外部音频|独立音轨|独立音频|音频素材|音频轨|音频|音轨))");}
inline QString kindRole(QString name){
    name.remove(rx(R"(^(?:(?:当前选中|目前选中|所选|选中|唯一|仅有|当前(?:项目|工程)?(?:中|里)?|本(?:项目|工程)(?:中|里)?|已导入|现有)(?:的)?)+)"));
    if(exact(name,"视频素材|视频|画面|镜头"))return "video";
    if(exact(name,"SRT字幕文件|SRT字幕素材|SRT字幕|字幕文件|字幕素材|字幕|SRT"))return "subtitle";
    if(exact(name,"旁白素材|旁白音轨|旁白轨|旁白|配音素材|配音"))return "voice";
    if(exact(name,"背景音乐|配乐素材|配乐轨|配乐|音乐素材|音乐|BGM"))return "music";
    if(exact(name,"效果音轨|音效素材|音效轨|音效|效果音"))return "effect";
    if(exact(name,"外部音频素材|独立音频素材|原始音频素材|原声音频|原始音频|原音频|原声素材|原声轨|原声|外部音频|独立音轨|独立音频|音频素材|音频轨|音频|音轨"))return "source_audio";
    return {};
}
inline QString nativeKind(const QString&role){return role=="subtitle"||role=="video"?role:QStringLiteral("audio");}
inline bool originalAudio(const QString&surface){return surface.contains("原始音频")||surface.contains("原音频")||surface.contains("原声音频")||surface.contains("原声素材")||surface.contains("原声轨")||surface.endsWith("原声");}
struct Selector {QString label,role;bool selected=false,unique=false,original=false;};
struct Part {
    Selector selector;int ordinal=0;bool after=false,first=false,ordered=false,last=false;
    qint64 in=-1,end=-1,duration=-1,at=-1,timelineEnd=-1,tail=-1;bool full=false;
    bool txt=false,cues=false; qint64 offset=-1,gain=-1;
    // Source/destination time axes remain distinct. Gain uses exact basis
    // points (100% = 10000); only a declared original source may omit it.
};
// Parse exact role-neutral time atoms. These do not inspect selected rows.
inline bool atoms(QString t,Part &part,bool selectedUse=false){
    t=t.trimmed();const bool possessive=t.startsWith(u'的');if(possessive)t=t.mid(1).trimmed();
    const auto role=[&](){return part.selector.role;};
    // A possessive object of an affirmative use verb may name the two
    // authored components directly. It is not a free-standing property
    // mention or an implicit request to add/edit captions.
    if(possessive&&selectedUse&&role()=="subtitle"){
        static const auto keepBoth=rx(R"(^(?:原文|原文字|原有文字)(?:和|与|及|、)(?:原始时码|原时码|原始时间码|原时间码|原始时间轴|原时间轴|原时间戳)(?!保持|保留|不变|原样))");
        const auto m=keepBoth.match(t);
        if(m.hasMatch()){
            if(!once(part.txt)||!once(part.cues))return false;
            t=t.mid(m.capturedEnd()).trimmed();
        }
    }

    const auto allowAv=[&](){return role()!="subtitle";};
    const auto prefix=[](QStringView s,const QString&p){return rx("^(?:"+p+")").matchView(s);};
    const QString source=QStringLiteral("(?:原(?:素材|视频|片|音频|始视频|始音频)(?:时间|时码|时钟)?|源(?:素材|视频|片|音频)(?:时间|时码|时钟)?|源(?:时间|时码|时钟)|素材(?:内|时间|时码)|音频源时间|视频源时间)");
    const QString timeline=QStringLiteral("(?:草稿时间线|项目时间线|工程时间线|时间线|时间轴|草稿时间|成片时间|主轨)");
    const QString rangeSep=QStringLiteral("(?:到|至|[-–—~～])");
    const auto timeUnit=timePat(),n=numPat(),unit=unitPat();
    while(!t.isEmpty()){
        const auto before=t;
        const auto skip=prefix(t,R"((?:\s+|、|:\s*|：\s*|(?:(?:并且|以及|并|且|和)\s*)|(?:的(?=原文|原时码|音量|时长))))");
        if(skip.hasMatch()){t=t.mid(skip.capturedEnd());if(t.trimmed().isEmpty())return false;continue;}
        auto apply=[&](const QString&r,auto func){const auto m=prefix(t,r);if(!m.hasMatch())return false;const auto previous=part;if(!func(m)){part=previous;return false;}t=t.mid(m.capturedEnd()).trimmed();return true;};
        const auto setRange=[&](const QRegularExpressionMatch&m,bool dst,bool shared){
            if(!allowAv())return false;
            const auto a=shared?time(m.captured(1)+m.captured(3)):time(m.captured(1));
            const auto b=shared?time(m.captured(2)+m.captured(3)):time(m.captured(2));
            return a>=0&&b>a&&once(dst?part.at:part.in,a)&&once(dst?part.timelineEnd:part.end,b);
        };
        // Explicit source and placement domains precede generic source
        // ranges. A bare range after a video selector is the named source's
        // own range; a bare audio range is ambiguous and not executable.
        const auto range=[&](const QString&domain,bool dst,bool bare){
            if(bare&&role()!="video"&&!role().isEmpty()&&!(role()!="subtitle"&&(possessive||prefix(t,"取|截取|裁取|剪取").hasMatch())))return false;
            const QString head=domain.isEmpty()?QStringLiteral("(?:(?:取|截取|裁取|剪取|使用|保留)\\s*)?(?:第|从|自)?\\s*"):
                "(?:(?:取|截取|裁取|剪取|使用|放到|放在|放入|置于|摆在|位于|置于|铺在|安排在|从|自|在|用|保留)\\s*)?"+domain+"\\s*(?:的|里|内)?\\s*(?:第|从|自)?\\s*";
            const QString tail=QStringLiteral("(?:之间|这一段|这段|区间|部分)?");
            if(apply(head+"("+timeUnit+")\\s*"+rangeSep+"\\s*(?:第)?("+timeUnit+")"+tail,[&](const auto&m){return setRange(m,dst,false);}))return true;
            return apply(head+"("+n+")\\s*"+rangeSep+"\\s*(?:第)?("+n+")\\s*("+unit+")"+tail,[&](const auto&m){return setRange(m,dst,true);});
        };
        if(range(source,false,false)||range(timeline,true,false)||range({},false,true))continue;
        // Bind the source start and the following exact length together.
        // Otherwise a greedy start atom consumes 起取 and leaves a bare
        // unexplained duration. Never use a destination clock for this pair.
        const auto startLength=[&](const QRegularExpressionMatch&m){
            const auto in=time(m.captured(1)),length=time(m.captured(2));
            return allowAv()&&length>0&&once(part.in,in)&&once(part.duration,length);
        };
        const QString takeLength="\\s*(?:起|开始)\\s*(?:截取|剪取|裁取|取)\\s*("+timeUnit+")";
        if(apply("(?:(?:从|自|取自|截取自|在)\\s*)?"+source+"(?:的|第|从|自)?\\s*("+timeUnit+")"+takeLength,startLength))continue;
        if(role()=="video"&&apply("(?:从|自|取自|截取自)\\s*(?:第)?("+timeUnit+")"+takeLength,startLength))continue;

        if(apply("(?:(?:从|自|取自|截取自|在)\\s*)?"+source+"(?:的|第|从|自)?\\s*(?:起点(?:为|是)?|入点(?:为|是)?)?\\s*("+timeUnit+")(?:开始|起播|起取|起|处)?",[&](const auto&m){return allowAv()&&once(part.in,time(m.captured(1)));}))continue;
        if(role()=="video"&&apply("(?:从|自|取自|截取自)\\s*(?:第)?("+timeUnit+")(?:开始|起取|起)",[&](const auto&m){return once(part.in,time(m.captured(1)));}))continue;
        if(apply("(?:源入点|源起点|素材入点|素材起点|原素材入点)(?:设置为|设为|为|是|在)?\\s*("+timeUnit+")",[&](const auto&m){return allowAv()&&once(part.in,time(m.captured(1)));}))continue;
        if(apply("(?:源出点|源终点|素材出点|素材终点)(?:设置为|设为|为|是|在)?\\s*("+timeUnit+")",[&](const auto&m){return allowAv()&&once(part.end,time(m.captured(1)));}))continue;
        // A source-taking verb attached to the destination clock is
        // ambiguous, even if an independent source start preceded it.
        if(prefix(t,"(?:(?:放到|放在|放入|置于|摆在|位于|插到|安排到|安排在|铺在|从|自|在)\\s*)?"+timeline+
            "(?:的|上|从|自|第)?\\s*("+timeUnit+")"+takeLength).hasMatch())return false;
        if(apply("(?:(?:放到|放在|放入|置于|摆在|位于|插到|安排到|安排在|铺在|从|自|在)\\s*)?"+timeline+"(?:的|上|从|自|第)?\\s*(?:起点(?:为|是)?|入点(?:为|是)?)?\\s*("+timeUnit+")(?:开始|起播|起|处)?",[&](const auto&m){return allowAv()&&once(part.at,time(m.captured(1)));}))continue;
        if(apply("(?:时间线起点|时间轴起点|放置位置|放置起点|放置时间|时间线入点|成片起点)(?:设置为|设为|为|是|在)?\\s*("+timeUnit+")",[&](const auto&m){return allowAv()&&once(part.at,time(m.captured(1)));}))continue;
        if(apply("(?:放置在|放在|放到|放入|安排到|安排在|置于|摆在)\\s*(?:第)?("+timeUnit+")(?:处|位置|开始|起播|起)?",[&](const auto&m){return allowAv()&&once(part.at,time(m.captured(1)));}))continue;
        if(apply("(?:放置在|放在|放到|置于|摆在|从)\\s*(?:开头|最前面|最开始)(?:开始)?",[&](const auto&){return allowAv()&&once(part.at,0);}))continue;
        if(apply("(?:紧接(?:着)?|接在|接到)(?:上(?:一)?段(?:视频|画面)?|前(?:一)?段(?:视频|画面)?|前一个(?:镜头)?)(?:的)?(?:后面|之后|后)?",[&](const auto&){return role()=="video"&&once(part.after);}))continue;
        if(apply("(?:取|截取|裁取|剪取|使用|保留|只用|只取)?(?:原素材|原片|源素材|原视频|原音频|源音频)?(?:的)?(?:最前|前|开头)("+timeUnit+")",[&](const auto&m){return allowAv()&&once(part.in,0)&&once(part.duration,time(m.captured(1)));}))continue;
        if(apply("(?:取|截取|裁取|剪取|使用|保留|只用|只取)?(?:原素材|原片|源素材|原视频|原音频|源音频)?(?:的)?(?:最后|末尾|尾部|后)("+timeUnit+")",[&](const auto&m){return allowAv()&&once(part.tail,time(m.captured(1)));}))continue;
        if(apply(R"((?:使用|保留|取|播放|用)?(?:原始)?(?:全长|整段|完整时长|完整素材|完整音频|全部时长)(?:不裁剪)?)",[&](const auto&){return allowAv()&&once(part.full);}))continue;
        if(apply("(?:时长|持续播放|持续|长度|截取|剪取|取|播放|用)(?:为|是|共|设置为|设为)?\\s*("+timeUnit+")",[&](const auto&m){return allowAv()&&once(part.duration,time(m.captured(1)));}))continue;
        if(apply("(?:放入|放到|作为|用作|安排到|用为)(?:一条)?(?:独立)?("+rolePat()+")",[&](const auto&m){const auto r=kindRole(m.captured(1));
            if(r=="video"||r=="subtitle"||role()=="video"||role()=="subtitle"||r.isEmpty())return false;
            if(!role().isEmpty()&&role()!="source_audio"&&r!=role())return false;
            part.selector.role=r;part.selector.original|=originalAudio(m.captured(1));return true;}))continue;
        if(apply("(?:音量|增益)(?:设置为|设为|设成|调到|调为|调成|保持|为|是)?\\s*(?:百分之\\s*("+n+")|("+n+")\\s*[%％])",[&](const auto&m){const auto raw=m.captured(1).isEmpty()?m.captured(2):m.captured(1);const auto value=scaled(raw,100);return role()!="video"&&role()!="subtitle"&&value<=20000&&once(part.gain,value);}))continue;
        if(apply("(?:音量|增益)(?:设置为|设为|设成|调到|调为|调成|保持|为|是)?\\s*("+n+")\\s*倍",[&](const auto&m){const auto value=scaled(m.captured(1),10000);return role()!="video"&&role()!="subtitle"&&value<=20000&&once(part.gain,value);}))continue;
        if(apply(R"((?:(?:保持|保留|使用|按原来)(?:其)?原(?:始)?音量|原(?:始)?音量(?:保持原样|不变|原样)|音量不变|不调整(?:其)?音量))",[&](const auto&){return role()!="video"&&role()!="subtitle"&&once(part.gain,10000);}))continue;
        if(apply("(?:按|使用|保留|保持|沿用)(?:完整|全部|所有)?(?:原始)?(?:原文|原有文字|原文字)(?:和|与|及|、)?(?:原始时码|原时码|原始时间码|原时间码|原始时间轴|原时间轴|原时间戳)(?:不变|原样)?|(?:原文|原文字)(?:和|与|及|、)?(?:原始时码|原时码|原始时间码|原时间码|原始时间轴|原时间轴|原时间戳)(?:保持原样|保持不变|保留|不变|原样)",[&](const auto&){return role()=="subtitle"&&once(part.txt)&&once(part.cues);}))continue;
        if(apply(R"((?:(?:按|保留|保持|使用|沿用)(?:字幕)?(?:原文|原文字|原始文字|原始文本)|(?:原文|原文字|原始文字)(?:保持不变|保持原样|不变|原样)|不(?:改写|修改|重写)(?:字幕)?(?:原文|文字|文本)))",[&](const auto&){return role()=="subtitle"&&once(part.txt);}))continue;
        if(apply(R"((?:(?:按|保留|保持|使用|沿用)(?:字幕)?原(?:始)?(?:时码|时间码|时间轴|时间戳)|原(?:始)?(?:时码|时间码|时间轴|时间戳)(?:保持不变|保持原样|不变|原样)))",[&](const auto&){return role()=="subtitle"&&once(part.cues);}))continue;
        if(apply("(?:时码|原时码|时间码|原时间码|字幕时码|字幕)??(?:整体)?(?:向后)?(?:偏移|平移|延后|后移)(?:量)?(?:为|是|设置为|设为)?\\s*("+timeUnit+")",[&](const auto&m){return role()=="subtitle"&&once(part.offset,time(m.captured(1)));}))continue;
        if(apply("(?:时码|原时码|时间码|原时间码|字幕时码|字幕)?整体向后\\s*("+timeUnit+")",[&](const auto&m){const auto ms=time(m.captured(1));return role()=="subtitle"&&ms>0&&once(part.offset,ms);}))continue;
        if(apply("(?:以|按照)"+timeline+"\\s*("+timeUnit+")(?:作为|为)(?:时码)?基准",[&](const auto&m){return role()=="subtitle"&&once(part.offset,time(m.captured(1)));}))continue;
        if(apply(R"((?:(?:原(?:始)?(?:时码|时间码|时间轴|时间戳)|字幕)(?:不偏移|不平移)|(?:零|0)偏移))",[&](const auto&){return role()=="subtitle"&&once(part.offset,0);}))continue;
        if(t==before)return false;
    }
    return true;
}
inline bool safeLabel(const QString&s){
    return s.size()<=128&&OwnerLocator::safeLiteral(s)&&s==s.trimmed()&&s!="."&&s!="..";
}
inline bool bareLabel(const QString&s){
    // Bare identifiers occupy one bounded grammar slot, never a substring
    // lookup against the asset list. Ambiguous prose, spaces, paths and
    // reserved position/time/role operands require explicit quotes.
    return safeLabel(s)&&OwnerLocator::directOperand(s)&&!rx(R"([;；，,。!?！？：:《》])").match(s).hasMatch();
}
inline bool parsePart(const QString&raw,Part&out){
    QString s=lead(raw);Part base;
    static const auto order=rx(R"(^(?<ord>第([0-9０-９零〇一二两三四五六七八九十百]+)(?:段|个镜头|个画面)|第一|首先|先|开头|然后|随后|接着|其次|最后|再|紧接着|接下来))");
    auto m=order.match(s);if(m.hasMatch()){
        const auto word=m.captured("ord");base.ordered=true;
        if(word=="第一"||word=="首先"||word=="先"||word=="开头"){base.first=true;}
        else if(word.startsWith(u'第')){const auto ordinal=scaled(m.captured(2),1);if(ordinal<=0||ordinal>P::maxPictures)return false;base.ordinal=int(ordinal);}
        else {base.after=true;base.last=word=="最后";}
        s=s.mid(m.capturedEnd()).trimmed();if(s.startsWith(u'：')||s.startsWith(u':'))s=s.mid(1).trimmed();
    }else {
        static const auto conjunction=rx(R"(^(?:并且|同时|并|以及)\s*)");s.remove(conjunction);
    }
    static const auto action=rx(R"(^(?:(?:把|将)\s*)?(?:(?:选用|使用|采用|选取|截取|剪取|裁取|加入|添加|导入已存在的|取|用|放)\s*)?)");
    m=action.match(s);const bool verb=m.capturedLength()>0;s=s.mid(m.capturedEnd()).trimmed();
    // Import is not an allowed operation, so do not silently consume it.
    if(m.captured().contains("导入"))return false;
    const bool selectedUse=exact(m.captured().trimmed(),R"((?:(?:把|将)\s*)?(?:选用|使用|采用|选取|加入|添加|用|放))");

    static const auto role=rx("^("+rolePat()+")");m=role.match(s);
    QString surface;
    if(m.hasMatch()){
        surface=m.captured(1);base.selector.role=kindRole(surface);
        if(base.selector.role.isEmpty())return false;
        base.selector.original=originalAudio(surface);
        base.selector.selected=surface.contains("选中")||surface.startsWith("所选");
        base.selector.unique=surface.contains("唯一")||surface.contains("仅有");
        s=s.mid(m.capturedEnd()).trimmed();
    }
    static const auto marker=rx("^"+OwnerLocator::nameMarker()+"\\s*");m=marker.match(s);
    const bool named=m.hasMatch();if(named)s=s.mid(m.capturedEnd()).trimmed();
    if(s.isEmpty()){
        if(base.selector.role.isEmpty()||named)return false;
        // A bare declared role may bind only a unique authoritative native
        // role; no role recognition by filename or model is admitted.
        base.selector.unique=!base.selector.selected;out=base;return true;
    }
    const auto close=endQuote(s.front());
    if(!close.isNull()){
        const auto end=s.indexOf(close,1);if(end<0)return false;
        const auto label=s.mid(1,end-1);if(!safeLabel(label)||base.selector.selected||base.selector.unique)return false;
        auto p=base;p.selector.label=label;
        // The order operator independently specifies picture structure;
        // an accompanying explicitly declared non-picture role is separate.
        if(p.selector.role.isEmpty()&&base.ordered)p.selector.role="video";
        QString rest=s.mid(end+1).trimmed();
        if(p.selector.role.isEmpty()){
            const auto r=role.match(rest);if(r.hasMatch()){
                p.selector.role=kindRole(r.captured(1));p.selector.original=originalAudio(r.captured(1));rest=rest.mid(r.capturedEnd()).trimmed();
            }
        }
        if(!atoms(rest,p,selectedUse)||p.selector.role.isEmpty())return false;out=p;return true;
    }
    // A naked selector is admitted only when an explicit role had been
    // parsed. No fallback searches matching names or extensions. First
    // test a unique-role expression without any label, then independently
    // enumerate syntactic label boundaries. Never choose by existing rows.
    if(!named&&!base.selector.role.isEmpty()){
        auto p=base;
        if(atoms(s,p,selectedUse&&(base.selector.selected||base.selector.unique))){p.selector.unique=!p.selector.selected;out=p;return true;}
    }
    if(base.selector.selected||base.selector.unique)return false;
    if(base.selector.role.isEmpty()&&!base.ordered&&!verb&&!named)return false;
    QList<Part> candidates;
    // The first complete atom boundary is lexical and independent of the
    // project; if several parses survive, no name gets inferred. A trailing
    // grammatical 的 is treated as an atom delimiter, not part of the name.
    for(qsizetype i=1;i<=qMin<qsizetype>(s.size(),128);++i){
        auto label=s.left(i).trimmed(),rest=s.mid(i).trimmed();
        if(label.endsWith(u'的')&&!rest.isEmpty())continue;
        if(!bareLabel(label))continue;
        if(!rest.isEmpty()&&!base.selector.role.isEmpty()&&!rx(R"(^(?:的|从|自|取|截取|裁取|剪取|使用|保留|保持|只用|只取|源|原|素材|视频源|音频源|放|置|摆|插|铺|安排|位于|在|时间线|时间轴|项目时间线|工程时间线|草稿时间|成片|主轨|紧接|接|前|后|最前|最后|开头|末尾|尾部|全长|整段|完整|全部|时长|持续|长度|播放|用|作为|音量|增益|按|沿用|不|字幕|时码|整体|向后|偏移|平移|延后|后移|以|零|第|半|[0-9０-９〇一二两三四五六七八九十百千]))").match(rest).hasMatch())continue;
        auto p=base;p.selector.label=label;
        if(p.selector.role.isEmpty()&&base.ordered)p.selector.role="video";
        if(p.selector.role.isEmpty()){
            const auto r=role.match(rest);if(r.hasMatch()){
                p.selector.role=kindRole(r.captured(1));p.selector.original=originalAudio(r.captured(1));rest=rest.mid(r.capturedEnd()).trimmed();
            }
        }
        if(p.selector.role.isEmpty()||!atoms(rest,p,selectedUse))continue;
        // Whole-clause name-only allowed for marked/typed literals, not to
        // disguise a failed tail with arbitrary operation-like words.
        if(rest.isEmpty()&&!named&&(p.selector.role.isEmpty()||rx(R"(从|取|时长|持续|放到|放在|源时间|时间线|音量|字幕|原文|时码|设置|不|保持|保留)").match(label).hasMatch()))continue;
        bool same=false;for(const auto&candidate:candidates)if(candidate.selector.label==p.selector.label)same=true;
        if(!same)candidates.append(p);
    }
    if(candidates.size()!=1)return false;out=candidates.first();return true;
}
inline bool extendPart(QString s,Part&part){
    s=lead(s);
    if(part.selector.role=="video"&&rx(R"(^(?:先|首先|接着|然后|随后|再|最后|其次|紧接着|接下来)\s*(?:把|将|用|使用|选择|取)?(?:视频|画面|镜头|第|[「『“‘"《]))").match(s).hasMatch())return false;s.remove(rx(R"(^(?:同时|并且|然后|随后|并|且|也)\s*)"));
    const auto old=part;auto p=part;
    static const auto referring=rx("^(?:该|这条|此|这个|上述|所选)?("+rolePat()+")\\s*(?:的)?");
    const auto m=referring.match(s);
    if(m.hasMatch()){
        const auto r=kindRole(m.captured(1));if(r!=p.selector.role&&!(r=="source_audio"&&nativeKind(p.selector.role)=="audio"))return false;
        // Explicit per-role continuation identifies only the most recent
        // role of that type; the caller checks ambiguity before selecting.
        s=s.mid(m.capturedEnd()).trimmed();
    }
    if(s.isEmpty()||!atoms(s,p))return false;
    // An unconsumed duplicate connector cannot count as a useful atom.
    if(p.in==old.in&&p.end==old.end&&p.duration==old.duration&&p.at==old.at&&p.timelineEnd==old.timelineEnd&&
       p.tail==old.tail&&p.full==old.full&&p.after==old.after&&p.txt==old.txt&&p.cues==old.cues&&p.offset==old.offset&&
       p.gain==old.gain&&p.selector.role==old.selector.role&&p.selector.original==old.selector.original)return false;
    part=p;return true;
}
inline QString referenceRole(QString s){
    s=lead(s);s.remove(rx(R"(^(?:同时|并且|然后|随后|并|且|也)\s*)"));
    const auto m=rx("^(?:该|这条|此|这个|上述|所选)?("+rolePat()+")").match(s);return m.hasMatch()?kindRole(m.captured(1)):QString{};
}
struct Request {
    bool action=false,ordered=false,noMusic=false,extraMusic=false,sourceProtection=false;
    bool noGenerated=false,noExport=false,holdDimensions=false,holdFPS=false;
    qint64 total=-1,w=-1,h=-1,fps=-1,ratioW=-1,ratioH=-1;
    QList<Part> parts;
};
inline bool root(const QString&s,Request&r){
    const QString scope=QStringLiteral(R"((?:(?:把|将|用|使用|基于|根据|在)?(?:当前|本|这个)(?:项目|工程)(?:中|内|里)?(?:的)?(?:已导入|现有)?(?:的)?(?:素材|资源)?\s*)?)");
    const QString ordering=QStringLiteral("(?<order>(?:按(?:照)?(?:下面|以下|下述|指定|所列)(?:的)?(?:顺序|安排|时间表)|依次|按顺序))?");
    const QString verb=QStringLiteral("(?:制作|生成|创建|建立|做|编排|剪辑|剪|组合)(?:成|出|为)?");
    const QString noun="(?:一份|一个|一条|一部|一版|个|条|份)?(?:总长|总时长)?\\s*(?<duration>"+timePat()+")?(?:长|的)?(?:完整(?:的)?)?(?:可编辑(?:的)?)?(?:视频|剪辑|时间线)?草稿";
    const auto m=rx("^"+scope+ordering+"\\s*"+verb+"\\s*"+noun+"(?:[:：])?$").match(s);
    if(!m.hasMatch()||r.action)return false;
    const auto d=m.captured("duration");if(!d.isEmpty()&&!once(r.total,time(d)))return false;
    r.action=true;r.ordered|=!m.captured("order").isEmpty();return true;
}
inline bool setting(QString s,Request&r){
    s=lead(s);s.remove(rx(R"(^(?:同时|并且|并|然后|随后)\s*)"));
    const auto t=rx("^(?:总时长|总长|草稿(?:总)?时长|视频(?:总)?时长|成片(?:总)?时长|整条(?:视频|草稿)?(?:总)?时长|全片(?:时长)?)(?:控制在|设置为|设为|做成|为|是|共|保持)?\\s*("+timePat()+")$").match(s);
    if(t.hasMatch())return once(r.total,time(t.captured(1)));
    auto m=rx(R"(^(?:(?:设置|指定)\s*)?(?:(?:画布|画面|草稿|视频|成片|输出)?(?:尺寸|分辨率)|画布)(?:设置为|设为|改为|为|是|使用|用)?\s*([0-9０-９]{1,5})\s*[×xX*]\s*([0-9０-９]{1,5})(?:\s*(?:px|像素))?$)").match(s);
    if(m.hasMatch())return once(r.w,scaled(m.captured(1),1))&&once(r.h,scaled(m.captured(2),1));
    m=rx(R"(^(?:(?:设置|指定)\s*)?(?:(?:画布|画面|视频|草稿)?(?:画幅|宽高比|比例))?(?:设为|设置为|改为|为|是|使用|用)?\s*(?:竖屏|横屏)?\s*([0-9０-９]{1,4})\s*[:：比]\s*([0-9０-９]{1,4})(?:\s*(?:竖屏|横屏))?$)").match(s);
    if(m.hasMatch()){
        // Direction adjectives are constraints, not decoration.
        const auto a=scaled(m.captured(1),1),b=scaled(m.captured(2),1);
        if(a<=0||b<=0||(s.contains("竖屏")&&a>=b)||(s.contains("横屏")&&a<=b))return false;
        return once(r.ratioW,a)&&once(r.ratioH,b);
    }
    m=rx("^(?:(?:设置|指定)\\s*)?(?:(?:输出|视频|画布|草稿)?帧率|FPS)(?:设置为|设为|改为|为|是|固定为|固定在|保持)?\\s*("+numPat()+")(?:\\s*(?:fps|帧每秒|帧/秒|帧))?$").match(s);
    if(!m.hasMatch())m=rx("^("+numPat()+")\\s*(?:fps|帧每秒|帧/秒)$").match(s);
    if(m.hasMatch())return once(r.fps,scaled(m.captured(1),1));
    if(exact(s,R"(按(?:照)?(?:下面|以下|下述|指定|所列)(?:的)?(?:顺序|安排|时间表)(?:编排|剪辑|拼接|排列|组合)?[:：]?|(?:视频|画面|镜头)(?:按顺序|依次)(?:拼接|排列|编排)[:：]?)"))return once(r.ordered);
    // Same native policy is the default even if the owner doesn't mention
    // canvas/FPS. This consumes an explicit hold without forcing a change.
    if(exact(s,R"((?:保持|保留|沿用)(?:当前|现有|原有)(?:的)?(?:画布|画面)(?:尺寸|分辨率|比例)(?:不变)?)"))return r.w<0&&r.h<0&&r.ratioW<0&&once(r.holdDimensions);
    if(exact(s,R"((?:帧率|FPS)(?:保持|维持)(?:当前|原样|不变)|保持(?:当前|原有|现有)(?:的)?帧率(?:不变)?)"))return r.fps<0&&once(r.holdFPS);
    return false;
}
inline bool protection(QString s,Request&r){
    s=lead(s);s.remove(rx(R"(^(?:同时|并且|并|然后|随后)\s*)"));
    if(exact(s,R"((?:(?:保留|保持)(?:所有|全部|每个|每段)?(?:视频|画面|镜头)?(?:的)?原声(?:不变|原样)?|(?:所有|全部|每个|每段)?(?:视频|画面|镜头)(?:的)?原声(?:全部)?(?:保留|保持不变|不动|不变|原样)|不(?:要)?(?:静音|删除|替换|修改)(?:视频|画面|镜头)(?:的)?原声))"))return once(r.sourceProtection);
    // Equivalent original-sound terms require an explicit visual owner;
    // a bare "原音频" can instead denote an independent audio asset.
    const QString visual="(?:所有|全部|每个|每段)?(?:视频|画面|镜头)(?:素材)?(?:本身|自身)?(?:的)?";
    const QString original="(?:原始音频|原音频|原始声音|原有声音|原声)";
    // Both [video]'s original sound and original [video]'s sound
    // explicitly refer to the embedded picture audio, never a separate
    // imported audio track. Bare "original audio" remains ambiguous.
    const QString originalVisual="(?:所有|全部|每个|每段)?原(?:始|有)?(?:视频|画面|镜头)(?:素材)?(?:本身|自身)?(?:的)?(?:声音|音频|原声)";
    const QString embeddedAudio="(?:"+visual+original+"|"+originalVisual+")";
    if(exact(s,"(?:(?:保留|保持)"+embeddedAudio+"(?:不变|原样)?|"+embeddedAudio+
        "(?:全部)?(?:保留|保持不变|不动|不变|原样)|不(?:要)?(?:静音|删除|替换|修改)"+embeddedAudio+")"))return once(r.sourceProtection);

    if(exact(s,R"((?:不要|不用|无需|不必|禁止|别|不)(?:再|额外)?(?:添加|新增|增加|加上|加|生成|配上|配|使用)?(?:背景音乐|配乐|音乐|BGM)(?:即可|就行)?)")){
        if(s.contains("额外"))return once(r.extraMusic);return once(r.noMusic);
    }
    if(exact(s,R"((?:不要|不用|无需|不必|禁止|别|不)(?:自动|额外|再|重新)?(?:生成|合成|制作)(?:任何|新的|新)?(?:内容|媒体|素材|字幕和旁白|旁白和字幕|字幕|旁白|配音|音频|画面|视频|音效)(?:和(?:字幕|旁白|配音|音效))?)")){
        // A second specific no-resynthesis hold is redundant but compatible.
        r.noGenerated=true;return true;
    }
    if(exact(s,R"((?:不要|不用|无需|不必|禁止|别|不)(?:自动|立即|直接)?(?:导出|渲染|发布)(?:成片|视频|文件)?|仅(?:保留|保存)(?:可编辑(?:的)?)?(?:视频)?草稿)"))return once(r.noExport);
    return false;
}
inline QString normalizedLabel(QString label){return label.normalized(QString::NormalizationForm_C);}
inline QJsonObject resolve(const Selector&s,const QJsonObject&doc,const QStringList&selected){
    const auto kind=nativeKind(s.role);QJsonObject match;int count=0;bool uncertain=false;QSet<QString> ids;
    for(const auto&v:doc.value("assets").toArray()){
        const auto row=v.toObject();const auto id=row.value("id").toString();if(id.isEmpty()||ids.contains(id))return {};ids.insert(id);
        if(row.value("kind")!=kind)continue;
        if(s.selected){if(!selected.contains(id))continue;}
        else if(!s.label.isEmpty()){
            // Actual bin delegate displays asset.name. The physical basename,
            // contentId and extension are not visible identity aliases.
            if(normalizedLabel(row.value("name").toString())!=normalizedLabel(s.label))continue;
        }else if(!s.unique)continue;
        const auto marked=row.value("libraryAudioKind").toString();
        if(kind=="audio"&&s.label.isEmpty()&&!s.selected&&s.role!="source_audio"){
            if(marked.isEmpty()){uncertain=true;continue;}
            if(marked!=s.role)continue;
        }
        ++count;
        if(count==1&&Edit::isImportedAsset(row)&&!row.value("generated").toBool()&&!row.contains("generatedSound")&&
           !row.contains("stemModel")&&(!QStringList{"voice","effect","music"}.contains(marked)||marked==s.role))match=row;
        else match={};
    }
    if(s.selected){QSet<QString> seen;for(const auto&id:selected){if(id.isEmpty()||seen.contains(id)||!ids.contains(id))return {};seen.insert(id);}}
    return count==1&&!uncertain?match:QJsonObject{};
}
inline bool timing(Part p,const QJsonObject&row,qint64 defaultAt,qint64&in,qint64&n,qint64&at){
    const auto media=P::integer(row.value("durationMs"),1,P::maxMediaMs);if(media<0)return false;
    if(p.full){if(p.in>=0||p.end>=0||p.duration>=0||p.tail>=0)return false;p.in=0;p.duration=media;}
    if(p.tail>=0){if(p.in>=0||p.end>=0||p.duration>=0||p.tail<=0||p.tail>media)return false;p.in=media-p.tail;p.duration=p.tail;}
    if(p.in<0)return false;
    if(p.end>=0){if(p.end<=p.in)return false;const auto d=p.end-p.in;if(p.duration>=0&&p.duration!=d)return false;p.duration=d;}
    // A timeline interval can explicitly authorize length, but not infer
    // a source start from its placement time.
    if(p.timelineEnd>=0){if(p.at<0||p.timelineEnd<=p.at)return false;const auto d=p.timelineEnd-p.at;if(p.duration>=0&&d!=p.duration)return false;p.duration=d;}
    if(!P::interval(p.in,p.duration,media))return false;
    if(p.at<0)p.at=defaultAt;if(p.at<0)return false;
    in=p.in;n=p.duration;at=p.at;return true;
}
} // Detail

inline Result authorize(const QString&ownerText,const QJsonObject&doc,const QStringList&currentSelectedAssets={}){
    using namespace Detail;
    const auto need=[](const QString&q)->Result{return {State::NeedsChoice,{},q};};
    const auto split=clauses(ownerText);const auto masked=split.masked;
    // Preserve the established v1 all-pictures/full-zero/pair/consent route
    // and ordinary creative/read/edit routes. This v2 parser requires a
    // separate exact scheduling discriminator and a current draft action.
    const bool draftSignal=rx(R"((?:制作|生成|创建|建立|做|编排|剪|组合)(?:成|出|为)?[^，。；！？!?\n]{0,48}草稿)").match(masked).hasMatch();
    const bool roleSignal=rx(R"(旁白|配音|(?:外部|独立|原始|原声|原)?音频|音轨|字幕(?:素材|文件)?|SRT|配乐|背景音乐|音乐|BGM|音效|效果音)").match(masked).hasMatch();
    const auto time=Detail::timePat();
    const bool exactSchedule=rx("总时长|总长|草稿时长|成片时长|源(?:素材|视频|片|音频|时间|时码|入点|出点)|原(?:素材|视频|音频|片)(?:时间|时码|入点|出点)|(?:时间线|时间轴|时码)(?:的|上|从|起点|入点|偏移|平移)?\\s*(?:第)?"+time+
        "|(?:偏移|平移|后移|延后|整体向后)\\s*(?:为|是)?\\s*"+time+"|"+numPat()+"\\s*(?:"+unitPat()+")?\\s*(?:到|至|[-–—~～])\\s*"+time+
        "|"+time+"\\s*(?:到|至|[-–—~～])\\s*"+time).match(masked).hasMatch();
    if(!draftSignal||!roleSignal||!exactSchedule)return {};
    // ClauseCertificate supplies speech polarity / conditional scope. The
    // independently consumed atom grammar below still decides all operands.
    // Map book-title quotes only to equivalent quote delimiters for this
    // certificate; original labels remain unchanged in the lexical parser.
    QString speech=ownerText;speech.replace(u'《',u'「').replace(u'》',u'」');
    const auto certified=ClauseCertificate::classify(speech);
    bool positiveRoot=false;
    for(const auto&raw:split.rows){Request probe;if(root(lead(raw),probe))positiveRoot=true;}
    bool deferred=false,query=false,global=false;
    for(const auto&span:certified.spans){
        deferred|=span.act==ClauseCertificate::Act::Deferred;
        query|=span.act==ClauseCertificate::Act::QueryNow;
        global|=span.act==ClauseCertificate::Act::GlobalHold;
    }
    // A pure question/hold/deferred/discussion belongs to the observation
    // or existing conversational route. Mixed contradictory acts cannot be
    // promoted to write authority, regardless of a preceding imperative.
    if(!positiveRoot&&(query||deferred||global||split.question||(!certified.spans.isEmpty()&&certified.spans.first().act==ClauseCertificate::Act::LocalHold)))return {};
    if(query||deferred||global||split.question)return need(QStringLiteral("请明确是否现在编排草稿。"));
    if(!split.complete||!certified.complete)return need(QStringLiteral("请分段明确编排要求。"));
    if(!positiveRoot)return need(QStringLiteral("请明确是否制作当前草稿。"));
    Request r;qsizetype last=-1;
    for(const auto&raw:split.rows){
        const auto s=lead(raw);Request trial=r;
        if(root(s,trial)||setting(s,trial)||protection(s,trial)){r=trial;last=-1;continue;}
        // Try a complete, independently scoped continuation. Role names
        // alone cannot refer to one of several prior role declarations.
        const auto ref=referenceRole(s);
        QList<qsizetype> continuations;
        for(qsizetype i=0;i<r.parts.size();++i){
            const auto&old=r.parts.at(i);
            if(ref.isEmpty()&&i!=last)continue;
            if(!ref.isEmpty()&&ref!=old.selector.role&&!(ref=="source_audio"&&nativeKind(old.selector.role)=="audio"))continue;
            auto p=old;if(extendPart(s,p))continuations.append(i);
        }
        if(continuations.size()>1)return need(QStringLiteral("请明确该参数对应哪项素材。"));
        if(continuations.size()==1){
            const auto i=continuations.first();auto p=r.parts.at(i);
            if(!extendPart(s,p))return need(QStringLiteral("请确认素材参数。"));
            r.parts[i]=p;last=i;continue;
        }
        Part p;if(!parsePart(s,p)){
            // A generic role property must not become a new asset selector
            // after its intended continuation failed (duplicate/conflict).
            if(!ref.isEmpty())return need(QStringLiteral("请明确素材及其源时间、放置时间。"));
            return need(QStringLiteral("请单独说明未识别的编排要求。"));
        }
        // If an earlier declaration for this role exists, a repeated
        // generic declaration needs a separately named/selected source.
        if(p.selector.unique&&p.selector.label.isEmpty()){
            for(const auto&old:r.parts)if(old.selector.role==p.selector.role)
                return need(QStringLiteral("请分别指定每项素材。"));
        }
        r.parts.append(p);last=r.parts.size()-1;
    }
    if(!r.action)return need(QStringLiteral("请确认制作草稿。"));
    qsizetype pictureCount=0,audioCount=0,captionCount=0;
    for(const auto&p:r.parts){if(p.selector.role=="video")++pictureCount;else if(p.selector.role=="subtitle")++captionCount;else ++audioCount;}
    // Picture-only work stays in existing routes. Do not steal a familiar
    // request merely because it says preserve the videos' original sound.
    if(!audioCount&&!captionCount)return {};
    if(pictureCount==0)return need(QStringLiteral("请指定视频素材和片段范围。"));
    if(pictureCount>P::maxPictures||audioCount>P::maxAudio||captionCount>P::maxCaptions)return need(QStringLiteral("请减少本次素材项数。"));
    if(!SourceUnderstandingPlan::emptyDraft(doc)||doc.value("id").toString().isEmpty())return need(QStringLiteral("请在当前空白草稿编排。"));
    if(r.total<1||r.total>P::maxTimelineMs)return need(QStringLiteral("请明确草稿总时长。"));
    if(r.holdDimensions&&(r.w>=0||r.ratioW>=0))return need(QStringLiteral("请确认画布尺寸是否修改。"));
    if(r.holdFPS&&r.fps>=0)return need(QStringLiteral("请确认帧率是否修改。"));
    const auto oldW=P::integer(doc.value("width"),2,8192),oldH=P::integer(doc.value("height"),2,8192),oldF=P::integer(doc.value("fps"),1,120);
    if(oldW<0||oldH<0||oldF<0||oldW%2||oldH%2)return need(QStringLiteral("请确认当前画布与帧率。"));
    const bool resize=r.w>=0||r.ratioW>=0,fixFPS=r.fps>=0;
    if(r.ratioW>0){
        if(r.w>=0){if(r.w*r.ratioH!=r.h*r.ratioW)return need(QStringLiteral("请确认尺寸和比例一致。"));}
        // An unchanged requested ratio retains the native dimensions.
        // 9:16 is the existing finite portrait preset; 16:9 is the native
        // new-project format. Other changed ratios need explicit pixels.
        else if(oldW*r.ratioH==oldH*r.ratioW){r.w=oldW;r.h=oldH;}
        else if(r.ratioW*16==r.ratioH*9){r.w=1080;r.h=1920;}
        else if(r.ratioW*9==r.ratioH*16){r.w=1920;r.h=1080;}
        else return need(QStringLiteral("请指定该比例的像素尺寸。"));
    }
    const auto w=r.w<0?oldW:r.w,h=r.h<0?oldH:r.h,fps=fixFPS?r.fps:oldF;
    if(w<2||h<2||w>8192||h>8192||w%2||h%2)return need(QStringLiteral("请指定有效的偶数像素尺寸。"));
    if(fps<1||fps>120)return need(QStringLiteral("请指定有效的整数帧率。"));
    QJsonArray pictures,audio,captions;QSet<QString> ids,captionIds;
    struct Interval{QString lane;qint64 l=0,r=0;};QList<Interval> audioIntervals;
    qint64 next=0;int index=0;bool lastPicture=false,music=false;
    for(const auto&p:r.parts){
        const auto role=p.selector.role;const auto row=resolve(p.selector,doc,currentSelectedAssets);
        if(row.isEmpty())return need(role=="video"?QStringLiteral("请确认唯一当前视频素材。"):
            role=="subtitle"?QStringLiteral("请确认唯一当前字幕素材。"):QStringLiteral("请确认唯一当前音频及用途。"));
        const auto id=row.value("id").toString();ids.insert(id);
        if(ids.size()>P::maxSources)return need(QStringLiteral("请减少不同素材的数量。"));
        if(role=="video"){
            ++index;if(lastPicture||(p.first&&index!=1)||(p.after&&index==1)||(p.ordinal&&p.ordinal!=index))return need(QStringLiteral("请确认视频拼接顺序。"));
            lastPicture=p.last;
            // A single picture's placement is forced by the independent
            // total; for multiple pictures ordering must be explicitly
            // encoded by the owner or each actual destination interval.
            const bool order=p.at>=0||r.ordered||p.ordinal||p.first||p.after||pictureCount==1;
            if(!order)return need(QStringLiteral("请指定视频的拼接顺序。"));
            qint64 in=0,n=0,at=0;
            if(!timing(p,row,next,in,n,at))return need(QStringLiteral("请明确视频源入点和时长。"));
            if(at!=next||!P::interval(at,n,r.total))return need(QStringLiteral("请确认视频时间线连续且无重叠。"));
            if(p.txt||p.cues||p.offset>=0||p.gain>=0)return need(QStringLiteral("请明确视频的独立要求。"));
            pictures.append(QJsonObject{{"assetId",id},{"timelineStartMs",at},{"sourceInMs",in},{"durationMs",n}});next+=n;
        }else if(role=="subtitle"){
            if(captionIds.contains(id))return need(QStringLiteral("请确认字幕只放入一次。"));captionIds.insert(id);
            if(!p.txt||!p.cues)return need(QStringLiteral("请确认保留字幕原文和原时码。"));
            if(p.offset<0||p.offset>=r.total)return need(QStringLiteral("请指定字幕整体时码偏移。"));
            if(p.in>=0||p.end>=0||p.duration>=0||p.at>=0||p.timelineEnd>=0||p.tail>=0||p.full||p.gain>=0)
                return need(QStringLiteral("请明确字幕只按原时码整体平移。"));
            // Actual cue count, first cue and maximum end are intentionally
            // absent. Only the independently held authored receipt may add
            // those facts. Source-time vs timeline offset is never rebased.
            captions.append(QJsonObject{{"assetId",id},{"timelineOffsetMs",p.offset},{"preserveAll",true}});
        }else {
            if(!QStringList{"voice","music","effect","source_audio"}.contains(role))return need(QStringLiteral("请指定音频用途。"));
            const auto gain=p.gain<0&&p.selector.original?10000:p.gain;
            if(gain<0||gain>20000)return need(QStringLiteral("请指定独立音频音量。"));
            qint64 in=0,n=0,at=0;
            if(p.at<0)return need(QStringLiteral("请指定音频时间线放置位置。"));
            if(!timing(p,row,-1,in,n,at))return need(QStringLiteral("请明确音频源入点和时长。"));
            if(!P::interval(at,n,r.total))return need(QStringLiteral("请确认音频在草稿时长内。"));
            if(p.txt||p.cues||p.offset>=0)return need(QStringLiteral("请确认音频的独立要求。"));
            const QString track=role=="voice"?QStringLiteral("voice"):QStringLiteral("audio");
            for(const auto&i:audioIntervals)if(i.lane==track&&P::overlaps(at,at+n,i.l,i.r))return need(QStringLiteral("请避免同音轨重叠。"));
            audioIntervals.append({track,at,at+n});music|=role=="music";
            audio.append(QJsonObject{{"assetId",id},{"purpose",role},{"track",track},{"timelineStartMs",at},{"sourceInMs",in},{"durationMs",n},{"gain",double(gain)/10000.}});
        }
    }
    if(next!=r.total)return need(QStringLiteral("请确认视频总长与草稿总长一致。"));
    if(music&&r.noMusic)return need(QStringLiteral("请确认是否使用已选音乐。"));
    return {State::Ready,{{"pictures",pictures},{"audio",audio},{"captions",captions},
        {"canvas",QJsonObject{{"width",w},{"height",h},{"fps",fps},{"resizeDimensions",resize},{"fixFPS",fixFPS}}},
        {"totalMs",r.total},{"protections",QJsonObject{{"preserveSourceAudio",true},{"noGenerated",true},{"noMusic",!music},{"noExport",true}}}}, {}};
}
} // RoleCompositionOwner
