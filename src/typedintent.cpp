#include "typedintent.h"
#include "core/readevidence.h"
#include "typedintentsession.h"
#include "scopeevidence.h"
#include "clausecertificate.h"
#include "ownerroute.h"
#include "turnexecutioncontract.h"
#include "common.h"
#include "core/analysisinput.h"
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QHash>
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#ifdef ANTCUT_TYPED_INTENT_PILOT
#include "antcut_intent_v1.h"
#include <memory>
#endif

namespace {
QJsonObject wire(const QJsonObject &object,bool hash=false) {
#ifdef ANTCUT_TYPED_INTENT_PILOT
    const auto bytes=QJsonDocument(object).toJson(QJsonDocument::Compact);
    if(bytes.size()>32*1024*1024)return {{"ok",false},{"failure","size"}};
    std::unique_ptr<AntCutIntentReplyV1,decltype(&antcut_intent_reply_free_v1)> result(
        antcut_intent_request_v1(reinterpret_cast<const uint8_t*>(bytes.constData()),size_t(bytes.size()),hash),
        antcut_intent_reply_free_v1);
    size_t n=0;
    const auto p=result?antcut_intent_reply_bytes_v1(result.get(),&n):nullptr;
    if(!p||n>64*1024*1024)return {{"ok",false},{"failure","internal"}};
    const auto reply=QJsonDocument::fromJson(QByteArray(reinterpret_cast<const char*>(p),qsizetype(n))).object();
    if(reply.value("ok").isBool())return reply;
#endif
    return {{"ok",false},{"failure","unavailable"}};
}
int ordinal(QString s) {
    bool ok=false;const int n=s.toInt(&ok);
    if(ok)return n>=1&&n<=999?n:0;
    const QString digits=QStringLiteral("〇一二三四五六七八九");
    auto one=[&](QChar c){return digits.indexOf(c);};
    if(s.size()==1&&s!="十")return qMax(0,int(one(s[0])));
    if(s=="十")return 10;
    const auto ten=s.indexOf(QChar(u'十'));
    if(ten<0||s.size()>3||ten>1||s.size()-ten>2)return 0;
    int high=ten==0?1:int(one(s[0]));
    int low=ten==s.size()-1?0:int(one(s[ten+1]));
    return high>=1&&low>=0?high*10+low:0;
}
qint64 milliseconds(const QString &s) {
    bool ok=false;const double value=s.toDouble(&ok);
    if(!ok||!std::isfinite(value)||value<=0||value>double(std::numeric_limits<int>::max())/1000)return -1;
    return qRound64(value*1000);
}
struct Action {
    QString track="video",op;int n=0; qint64 amount=0;double gain=0;QString text;
    bool historical=false,selected=false;qint64 fadeIn=-1,fadeOut=-1;
    bool middle=false,relativeGain=false,reverseOrdinal=false;qint64 tailAmount=0;
    qint64 chosenIn=-1; // a host-bounded flexible subrange, never an arbitrary timeline write
    bool musicOnly=false, historyTrackUnspecified=false;
    QString replacedNumber, replacementNumber, numberUnit, oldLiteral, newLiteral, numericField;
    bool uniqueCaption=false,selectedOnly=false;QString audioRole;
    QString stableId, exactTargetName;
};
struct TargetProtection {Action target;QString family;};
struct Parsed {
    bool matched=false;QString problem;QList<Action> actions;QList<int> protectedOrdinals;
    bool selectedRequired=false; bool preserveNoTailMusic=false; QString exactName;
    bool preserveTiming=false,forbidRemove=false,preserveOriginalAudio=false,relativePreserve=false,preserveMusic=false,preserveTextOnly=false,preserveCaption=false;QList<double> forbiddenPrices;QList<Action> picturePreserved;QList<TargetProtection> targetProtections;
};
// Tokenize complete clauses into target/action/range/constraint atoms. The
// grammar is intentionally finite, but each lexeme participates compositionally.
struct Words {
    QString text;qsizetype pos=0;
    bool end()const{return pos==text.size();}
    bool eat(QStringView s){if(QStringView(text).mid(pos).startsWith(s)){pos+=s.size();return true;}return false;}
    bool one(std::initializer_list<QStringView> words){for(auto w:words)if(eat(w))return true;return false;}
    bool digit(QChar x)const{return (x>=u'0'&&x<=u'9')||QStringLiteral("零〇一二三四五六七八九十百两").contains(x);}
    QString number(bool decimal=false){
        const auto start=pos;while(!end()&&digit(text.at(pos)))++pos;
        if(decimal&&!end()&&(text.at(pos)==u'.'||text.at(pos)==u'点')){
            ++pos;const auto after=pos;while(!end()&&digit(text.at(pos)))++pos;
            if(pos==after){pos=start;return {};}
        }
        return text.mid(start,pos-start);
    }
    QString literal(){
        if(end())return {};const auto open=text.at(pos);
        QChar close;if(open==u'「')close=u'」';else if(open==u'『')close=u'』';else if(open==u'“')close=u'”';else if(open==u'"')close=u'"';else return {};
        const auto begin=++pos;while(!end()&&text.at(pos)!=close)++pos;
        if(end())return {};const auto result=text.mid(begin,pos-begin);++pos;
        return result;
    }
};
int chineseInt(QString token){
    token.replace(u'两',u'二').replace(u'零',u'〇');
    bool ok=false;const int arabic=token.toInt(&ok);if(ok)return arabic>=0&&arabic<=999?arabic:-1;
    const auto digits=QStringLiteral("〇一二三四五六七八九");
    auto digit=[&](QChar c){return int(digits.indexOf(c));};
    if(token.size()==1&&digit(token.at(0))>=0)return digit(token.at(0));
    const auto hundred=token.indexOf(u'百');
    int prefix=0;
    if(hundred>=0){
        if(hundred!=1||digit(token.at(0))<=0)return -1;
        prefix=100*digit(token.at(0));token=token.mid(hundred+1);
        const bool explicitZero=token.startsWith(u'〇');
        if(explicitZero)token.remove(0,1);
        if(token.isEmpty())return explicitZero?-1:prefix;
        // Spoken "一百五" may mean 150 or 105; require an explicit
        // 十/零 marker for exact editing rather than choose an offset.
        if(token.size()==1&&!explicitZero&&token.at(0)!=u'十')return -1;
    }
    const int n=ordinal(token);
    return n>0?prefix+n:-1;
}
double numberValue(QString token){
    bool ok=false;const double value=token.toDouble(&ok);if(ok)return value;
    const auto dot=token.indexOf(u'点');
    if(dot<0)return chineseInt(token);
    const int integer=chineseInt(token.left(dot));if(integer<0)return -1;
    const auto fraction=token.mid(dot+1);if(fraction.isEmpty()||fraction.size()>3)return -1;
    double place=.1,answer=integer;
    for(auto x:fraction){const int n=chineseInt(QString(x));if(n<0||n>9)return -1;answer+=n*place;place*=.1;}
    return answer;
}
struct AtomTarget {
    int ordinal=0;bool historical=false,selected=false,middle=false,newCounter=false,reverseOrdinal=false;
    QString track="video";bool musicOnly=false,historyTrackUnspecified=false,uniqueCaption=false,selectedOnly=false;QString audioRole;
    QString stableId, exactTargetName;
};
bool targetMedia(Words &w,AtomTarget&t){
    auto r=w;
    if(r.one({u"字幕文字",u"现有文字",u"字幕",u"文字"})){t.track="subtitle";w=r;return true;}
    if(r.one({u"背景音乐",u"独立伴奏",u"音乐",u"配乐",u"伴奏",u"BGM",u"bgm"})){if(t.track=="subtitle")return false;t.track="audio";t.musicOnly=true;w=r;return true;}
    if(r.one({u"原声音轨",u"原声轨"})){if(t.track=="subtitle")return false;t.track="audio";t.audioRole="original";w=r;return true;}
    if(r.one({u"音效轨",u"效果音",u"音效"})){if(t.track=="subtitle")return false;t.track="audio";t.audioRole="effect";w=r;return true;}
    if(r.one({u"配音片段",u"旁白片段",u"配音",u"旁白"})){if(t.track=="subtitle")return false;t.track="voice";w=r;return true;}
    if(r.one({u"音频片段",u"音频素材",u"音频",u"音轨"})){if(t.track=="subtitle")return false;t.track="audio";w=r;return true;}
    if(r.one({u"视频片段",u"视频",u"镜头",u"画面"})){if(t.track=="subtitle")return false;t.track="video";w=r;return true;}
    return false;
}
bool target(Words &w,AtomTarget &t,const QJsonObject *finiteDoc=nullptr,const QJsonArray &selection={}){
    if(finiteDoc){
        auto r=w;
        bool byId=r.one({u"片段ID为",u"片段ID",u"ID为",u"ID",u"id为",u"id"});
        bool byName=!byId&&r.one({u"名为",u"名称为",u"叫作",u"叫"});
        if(byId||byName){
            const auto selector=r.literal();
            r.eat(u"的");
            AtomTarget candidate;const bool media=targetMedia(r,candidate);
            if(!media)r.eat(u"片段");
            if(selector.isEmpty())return false;
            // The same host-visible label semantics as default native
            // authority; model aliases and hidden row names are not names.
            if(byName){
                const auto role=candidate.musicOnly?QStringLiteral("music"):!candidate.audioRole.isEmpty()?candidate.audioRole:
                    media?candidate.track:QString();
                const auto resolved=OwnerLocator::resolveVisible(*finiteDoc,{0,0,OwnerLocator::Kind::ExplicitName,selector,role,false});
                if(!resolved.valid())return false;
                candidate.track=resolved.row["track"].toString();candidate.stableId=resolved.id;candidate.exactTargetName=selector;
            }else{
                const auto row=ScopeEvidence::referenceRow(*finiteDoc,selector);
                if(row.isEmpty()||row["disabled"].toBool()||(media&&row["track"]!=candidate.track)||
                   (candidate.musicOnly&&ScopeEvidence::musicRole(*finiteDoc,row)!=1)||
                   (!candidate.audioRole.isEmpty()&&ScopeEvidence::independentAudioRole(row,candidate.audioRole)!=1))return false;
                candidate.track=row["track"].toString();candidate.stableId=selector;
            }
            candidate.newCounter=true;t=candidate;w=r;return true;
        }
        r=w;
        if(r.one({u"当前选中的",u"当前选中",u"已选中的",u"选中的",u"所选的",u"所选",u"选中",u"当前片段"})){
            auto m=r;AtomTarget chosen;
            if(!targetMedia(m,chosen)){
                // Selected ordinal still has to agree with selection, so
                // leave its explicit ordinal to the ordinary parser.
                if(!QStringView(r.text).mid(r.pos).startsWith(u"第")){
                    r.eat(u"片段");
                    if(selection.size()!=1)return false;
                    const auto row=ScopeEvidence::referenceRow(*finiteDoc,selection.first().toString());
                    if(row.isEmpty()||row["disabled"].toBool())return false;
                    chosen.track=row["track"].toString();chosen.selectedOnly=true;
                    chosen.selected=true;chosen.newCounter=true;t=chosen;w=r;return true;
                }
            }
        }
    }
    auto r=w;
    if(r.one({u"最后一个",u"最后一段",u"最后一条",u"最末的",u"末尾的",u"结尾的"})){
        if(!targetMedia(r,t))return false;
        t.ordinal=1;t.reverseOrdinal=true;t.newCounter=true;w=r;return true;
    }
    r=w;
    if(r.one({u"首个",u"首段",u"开场的",u"开头的"})){
        if(!targetMedia(r,t))return false;
        t.ordinal=1;t.newCounter=true;w=r;return true;
    }
    r=w;
    if(r.one({u"中间的",u"中间"})){
        if(!targetMedia(r,t))return false;
        t.middle=true;w=r;return true;
    }
    if(r.one({u"刚才改过的",u"刚刚改过的",u"上次编辑过的",u"上次编辑的",u"上次改过的",u"刚才的",u"刚才那个",u"刚改的",u"刚刚改的",u"上次的"})){
        t.historical=true;
        auto media=r;
        const bool demonstrative=media.one({u"那条",u"那个",u"那段"});
        if(targetMedia(media,t)){w=media;return true;}
        auto caption=r;caption.one({u"价格",u"售价",u"那条",u"那个",u"那段"});
        if(caption.one({u"字幕文字",u"字幕",u"现有文字"})){t.track="subtitle";w=caption;return true;}
        if(demonstrative){t.historyTrackUnspecified=true;w=media;return true;}
    }
    if(!t.historical&&r.one({u"刚才改过的那段",u"上次改过的那段",u"它",u"刚才那段",u"刚才这个",u"同一段",u"同一个",u"那段",u"那条"})){t.historical=true;t.historyTrackUnspecified=true;w=r;return true;}
    if(!t.historical&&r.one({u"背景音乐",u"独立伴奏",u"配乐",u"伴奏"})){
        t.track="audio";t.musicOnly=true;t.newCounter=true;w=r;return true;
    }
    if(!t.historical){
        auto selected=r;
        if(selected.one({u"当前选中的",u"当前选中",u"已选中的",u"选中的",u"所选的",u"所选",u"选中"})){
            auto media=selected;AtomTarget chosen=t;
            if(targetMedia(media,chosen)){
                chosen.selected=true;chosen.selectedOnly=true;chosen.newCounter=true;t=chosen;w=media;return true;
            }
            t.selected=true;r=selected;
        }
        auto existing=r;
        if(!t.selected&&existing.one({u"现有字幕",u"已有字幕",u"当前字幕",u"字幕"})){
            t.track="subtitle";t.uniqueCaption=true;t.newCounter=true;
            if(finiteDoc){
                QList<QJsonObject> rows;
                for(auto v:(*finiteDoc)["clips"].toArray())if(v.toObject()["track"]=="subtitle")rows.append(v.toObject());
                if(rows.size()==1){
                    const auto row=rows.first(); // read-only snapshot
                    const auto rowId=row["id"].toString();
                    if(!row["disabled"].toBool()&&ScopeEvidence::referenceRow(*finiteDoc,rowId)==row){t.stableId=rowId;t.uniqueCaption=false;}
                }
            }
            w=existing;return true;
        }
    }
    t.reverseOrdinal=r.eat(u"倒数");
    if(t.reverseOrdinal)t.newCounter=true;
    if(!r.eat(u"第"))return false;
    const int n=chineseInt(r.number());
    if(n<=0)return false;
    bool songCounter=false,lineCounter=false;
    if(r.eat(u"行")){t.track="subtitle";t.newCounter=true;}
    else if(r.eat(u"首")){songCounter=true;t.newCounter=true;}
    else if(r.eat(u"条")){lineCounter=true;t.newCounter=true;}
    else if(!r.one({u"个",u"段"}))return false;
    auto media=r;media.eat(u"的");
    bool explicitMedia=targetMedia(media,t);
    if(!explicitMedia&&finiteDoc&&media.eat(u"片段")){
        QSet<QString> tracks;
        for(auto v:(*finiteDoc)["clips"].toArray())tracks.insert(v.toObject()["track"].toString());
        if(tracks.size()!=1)return false;
        t.track=*tracks.begin();explicitMedia=true;
    }
    if(explicitMedia)r=media;
    if((songCounter&&!t.musicOnly)||(lineCounter&&!explicitMedia&&t.track!="subtitle"))return false;
    t.ordinal=n;w=r;return true;
}
bool removal(Words &w){return w.one({u"删除",u"移除",u"剪掉",u"删掉",u"裁掉",u"去掉",u"拿掉",u"剪去",u"删去",u"删",u"裁去"});}
qint64 interval(Words &w){
    auto r=w;r.one({u"那",u"这"});const bool first=r.eat(u"第");
    const bool half=r.eat(u"半");
    double n=half?.5:numberValue(r.number(true));
    if(!half){
        if(r.eat(u"分之")){const auto numerator=numberValue(r.number(true));if(n<=0||numerator<0)return -1;n=numerator/n;}
        else if(r.eat(u"/")){const auto denominator=numberValue(r.number(true));if(n<0||denominator<=0)return -1;n/=denominator;}
    }
    const bool milli=r.one({u"毫秒",u"ms"});if(!milli&&!r.one({u"秒",u"s"}))return -1;
    if(!milli)r.eat(u"钟");
    if(!milli&&!first&&!half&&r.eat(u"半"))n+=.5;
    if(!std::isfinite(n)||n<=0||n>(milli?double(std::numeric_limits<int>::max()):double(std::numeric_limits<int>::max())/1000.)||
        (first&&(milli||n!=1)))return -1;
    const auto value=n*(milli?1.:1000.);
    const auto result=qRound64(value);
    if(result<=0||std::abs(value-double(result))>.000001)return -1;
    w=r;return result;
}
QString edgeName(Words &w){
    auto r=w;r.eat(u"的");r.eat(u"从");
    QString op;
    if(r.one({u"片头",u"最前面",u"最前",u"头上",u"头部",u"开场",u"开头",u"起始",u"开始的",u"前面",u"前",u"头"}))op="head";
    else if(r.one({u"片尾",u"末尾",u"结尾",u"最后面",u"最后",u"后面",u"尾巴",u"尾部",u"后",u"尾"}))op="tail";
    else if(QStringView(r.text).mid(r.pos).startsWith(u"第"))op="head";
    if(!op.isEmpty())w=r;return op;
}
struct EdgeRange{QString op;qint64 amount=0;};
bool edge(Words &w,EdgeRange &e){
    auto r=w;e.op=edgeName(r);if(e.op.isEmpty())return false;
    const auto amount=interval(r);if(amount<=0)return false;
    e.amount=amount;w=r;return true;
}
bool audioProperty(Words &w){
    auto r=w;r.one({u"里面的",u"里的",u"中的",u"的"});
    if(!r.one({u"原声音轨音量",u"原声音轨",u"原声轨",u"原声音量",u"原音音量",u"原声音频",u"原声",u"原音",u"声音",u"音量"}))return false;w=r;return true;
}
struct Atom {Action action;bool complex=false;AtomTarget target;};
Action commandFor(const AtomTarget&t,QString op,qint64 amount=0,double gain=0){
    Action a{t.track,op,t.ordinal,amount,gain};a.historical=t.historical;a.selected=t.selected;a.middle=t.middle;a.reverseOrdinal=t.reverseOrdinal;a.musicOnly=t.musicOnly;a.historyTrackUnspecified=t.historyTrackUnspecified;a.uniqueCaption=t.uniqueCaption;a.selectedOnly=t.selectedOnly;a.audioRole=t.audioRole;a.stableId=t.stableId;a.exactTargetName=t.exactTargetName;return a;
}
void consumeRequestPrefix(Words &w){
    w.one({u"请帮我",u"麻烦帮我",u"麻烦你",u"请你",u"给我",u"替我",u"请",u"帮我",u"直接",u"那就",u"接着",u"继续"});
    w.one({u"只要",u"只",u"就"});
    w.one({u"把",u"将",u"从",u"给",u"为"});
}
struct GainValue{double ratio=-1;enum Unit{Percent,Fraction,Multiple}unit=Percent;};
GainValue gainValue(Words&w){
    auto r=w;
    if(r.eat(u"百分之")){
        const auto n=numberValue(r.number(true));if(n<0||!std::isfinite(n))return {};
        w=r;return {n/100.,GainValue::Percent};
    }
    if(r.one({u"一半",u"半"})){w=r;return {.5,GainValue::Fraction};}
    const auto n=numberValue(r.number(true));if(n<0||!std::isfinite(n))return {};
    if(r.one({u"%",u"％"})){w=r;return {n/100.,GainValue::Percent};}
    if(r.eat(u"分之")){const auto numerator=numberValue(r.number(true));if(n<=0||numerator<0)return {};
        w=r;return {numerator/n,GainValue::Fraction};}
    if(r.eat(u"/")){const auto den=numberValue(r.number(true));if(den<=0)return {};
        w=r;return {n/den,GainValue::Fraction};}
    if(r.eat(u"倍")){w=r;return {n,GainValue::Multiple};}
    return {};
}
bool parseVolumeProperty(Words w,const AtomTarget&t,Atom &out){
    if(!audioProperty(w))return false;
    w.one({u"也",u"先",u"直接",u"再"});
    if((removal(w)||w.one({u"关掉",u"关了",u"静音",u"无声"}))&&w.end()){
        out={commandFor(t,"volume",0,0),true,t};return true;
    }
    if(w.one({u"减半",u"减一半",u"降一半"})&&w.end()){
        auto a=commandFor(t,"volume",0,.5);a.relativeGain=true;out={a,true,t};return true;
    }
    auto r=w;
    if(r.one({u"降低到",u"降低为",u"调低到",u"调小到",u"降成",u"降为",u"降到",u"提高到",u"调高到",u"增加到",u"减少到",u"设置为",u"设为",u"调整为",u"调为",u"调到",u"调成",u"改为",u"改成"})){
        const bool relative=r.one({u"原来音量的",u"当前音量的",u"原音量的",u"原有音量的",u"原来的",u"原来",u"现在的",u"当前的"});
        const auto value=gainValue(r);
        if(r.end()&&value.ratio>=0&&value.ratio<=4&&(relative||value.unit==GainValue::Percent)){
            auto a=commandFor(t,"volume",0,value.ratio);a.relativeGain=relative;out={a,true,t};return true;
        }
        // Half without explicit reference is the familiar relative command.
        if(r.end()&&value.unit==GainValue::Fraction&&value.ratio==.5&&EditOutcome::any(w.text.mid(w.pos),{"一半","半"})){
            auto a=commandFor(t,"volume",0,.5);a.relativeGain=true;out={a,true,t};return true;
        }
    }
    r=w;const bool down=r.one({u"降低",u"调低",u"调小",u"减少",u"减去",u"下降",u"减掉",u"降",u"减"});
    if(down||r.one({u"提高",u"调高",u"调大",u"增加",u"提升",u"增大"})){
        r.eat(u"了");const auto value=gainValue(r);
        if(r.end()&&value.ratio>=0&&value.unit!=GainValue::Multiple&&(!down||value.ratio<=1)&&value.ratio<=3){
            auto a=commandFor(t,"volume",0,down?1.-value.ratio:1.+value.ratio);a.relativeGain=true;out={a,true,t};return true;
        }
    }
    return false;
}
bool actionAfter(Words w,const AtomTarget&t,Atom&out,bool finite=false){
    const bool scoped=t.historical||t.selected||t.middle||t.newCounter;
    const auto start=w;EdgeRange e;
    if(t.track=="subtitle"){
        w.one({u"只",u"先",u"也"});
        auto partial=w;
        partial.one({u"里面的",u"里的",u"中的",u"里面",u"里",u"中",u"的"});
        partial.one({u"唯一的",u"只把",u"只将",u"只改",u"把",u"将"});
        const auto replaceVerb=[](Words&r){return r.one({u"替换成",u"替换为",u"改为",u"改成",u"换成",u"变成",u"改",u"换"});};
        auto quoted=partial;
        const auto oldText=quoted.literal();
        if(!oldText.isEmpty()&&replaceVerb(quoted)){
            const auto newText=quoted.literal();
            if(quoted.end()&&!newText.isEmpty()&&oldText.size()<=120&&newText.size()<=120){
                auto a=commandFor(t,"caption_text");a.oldLiteral=oldText;a.newLiteral=newText;out={a,true,t};return true;
            }
        }
        QString label;
        for(auto key:QStringList{"实际售价","当前售价","售价","现价","原价","价格","金额","数字"}){
            if(partial.eat(key)){label=key;break;}
        }
        const QRegularExpression exactNumber(QStringLiteral(R"(^[0-9]+(?:\.[0-9]+)?$)"));
        const auto old=partial.number(true);const bool oldYuan=partial.eat(u"元");
        if(!old.isEmpty()&&replaceVerb(partial)){
            const auto next=partial.number(true);const bool nextYuan=partial.eat(u"元");
            if(partial.end()&&oldYuan==nextYuan&&exactNumber.match(old).hasMatch()&&exactNumber.match(next).hasMatch()&&old.size()<=16&&next.size()<=16){
                auto a=commandFor(t,"caption_text");a.replacedNumber=old;a.replacementNumber=next;
                a.numberUnit=oldYuan?QStringLiteral("元"):QString();out={a,true,t};return true;
            }
        }
        // An explicit price field and explicit new value can be substituted
        // only in a unique exact current editor label+numeric currency span.
        if(old.isEmpty()&&!label.isEmpty()&&label!="数字"&&replaceVerb(partial)){
            const auto value=partial.number(true);const bool yuan=partial.eat(u"元");
            if(yuan&&partial.end()&&value.size()<=16&&exactNumber.match(value).hasMatch()){
                auto a=commandFor(t,"caption_text");a.numericField=label;a.replacementNumber=value;a.numberUnit="元";out={a,true,t};return true;
            }
        }
        if(t.uniqueCaption)return false; // do not replace guessed whole row
        if(!w.one({u"改为",u"改成",u"变成",u"换成",u"写成",u"写为",u"改",u"写"}))return false;
        auto literal=w.literal();
        if(literal.isEmpty()||literal.size()>120||!w.end())return false;
        auto a=commandFor(t,"caption_text");a.text=literal;out={a,true,t};return true;
    }
    const bool timedMedia=t.track=="video"||t.track=="audio"||t.track=="voice";
    if(!timedMedia)return false;
    w.one({u"先",u"也",u"整个"});
    auto afterParticle=w;
    if(removal(w)){
        if(edge(w,e)&&w.end()){out={commandFor(t,e.op,e.amount),true,t};return true;}
        if(t.track=="video"&&audioProperty(w)&&w.end()){out={commandFor(t,"volume",0,0),true,t};return true;}
        if(w.end()){out={commandFor(t,"remove"),scoped||afterParticle.pos!=start.pos,t};return true;}
    }
    w=start;
    if(edge(w,e)&&removal(w)&&w.end()){out={commandFor(t,e.op,e.amount),true,t};return true;}
    w=start;const auto namedEdge=edgeName(w);
    if(!namedEdge.isEmpty()&&(removal(w)||w.one({u"裁",u"剪",u"缩短"}))){
        const auto len=interval(w);if(len>0&&w.end()){out={commandFor(t,namedEdge,len),true,t};return true;}
    }
    w=start;w.eat(u"只");
    if(w.one({u"保留",u"留"})){
        if(w.one({u"后半段",u"后半部分",u"后半"})&&w.end()){out={commandFor(t,"keep_tail_half"),true,t};return true;}
        if(w.one({u"前半段",u"前半部分",u"前半"})&&w.end()){out={commandFor(t,"keep_head_half"),true,t};return true;}
        if(edge(w,e)&&w.end()){out={commandFor(t,e.op=="head"?"keep":"keep_tail",e.amount),true,t};return true;}
        const auto amount=interval(w);if(amount>0&&w.end()){out={commandFor(t,"keep",amount),true,t};return true;}
    }
    if(parseVolumeProperty(start,t,out))return true;
    if(finite&&(t.track=="audio"||t.track=="voice")){
        const auto continuation=start.text.mid(start.pos);
        // Whole independent audio object's gain is its sound property,
        // but a bare numeric edit on a visual row implies no such unit.
        if(parseVolumeProperty(Words{QStringLiteral("音量")+continuation},t,out))return true;
    }
    if(finite){
        w=start;
        if(w.one({u"时长缩短到",u"时长改为",u"时长调到",u"缩短到",u"缩短为",u"缩至",u"剪成",u"裁成",u"裁短到"})){
            const auto amount=interval(w);
            if(amount>0&&w.end()){out={commandFor(t,"keep",amount),true,t};return true;}
        }
    }
    w=start;w.one({u"先",u"也"});
    if(w.one({u"静音",u"无声"})){
        const bool explicitSound=audioProperty(w);
        if(w.end()){out={commandFor(t,"volume",0,0),scoped||explicitSound,t};return true;}
    }
    w=start;
    if(w.one({u"音量调到",u"音量改为",u"音量设为"})){
        const auto v=numberValue(w.number(true));
        if(v>=0&&v<=400&&w.one({u"%",u"％"})&&w.end()){out={commandFor(t,"volume",0,v/100.),scoped,t};return true;}
    }
    if(t.track!="video")return false; // visual fade only in current Rust contract
    w=start;w.one({u"的画面",u"画面",u"的"});w.one({u"先",u"开头",u"开始",u"结尾",u"末尾",u"再"});w.eat(u"的");
    w.one({u"设置",u"添加",u"加个",u"加",u"做"});
    auto fadeValue=[](Words &r,bool &in,qint64 &amount){
        auto copy=r;
        const bool cancel=copy.one({u"取消",u"去掉",u"移除"});
        in=copy.eat(u"淡入");
        if(in||copy.eat(u"淡出")){
            if(cancel||copy.one({u"取消",u"去掉",u"移除"})){amount=0;r=copy;return true;}
            copy.eat(u"时长");copy.one({u"设为",u"设置为",u"改为",u"改成",u"时长为",u"为"});
            amount=interval(copy);
            if(amount>0){r=copy;return true;}
        }
        copy=r;amount=interval(copy);
        if(amount>0){copy.eat(u"的");in=copy.eat(u"淡入");if(in||copy.eat(u"淡出")){r=copy;return true;}}
        return false;
    };
    bool fi=false;qint64 amount=0;
    if(fadeValue(w,fi,amount)){
        auto a=commandFor(t,"fade");if(fi)a.fadeIn=amount;else a.fadeOut=amount;
        if(!w.end()){
            if(!w.one({u"并且",u"然后",u"以及",u"和",u"、",u"并",u"再"}))return false;
            w.one({u"开头",u"结尾",u"末尾",u"再"});
            bool next=false;qint64 nextAmount=0;
            if(!fadeValue(w,next,nextAmount)||next==fi)return false;
            if(next)a.fadeIn=nextAmount;else a.fadeOut=nextAmount;
        }
        if(w.end()){out={a,true,t};return true;}
    }
    return false;
}
bool parseAtom(QString clause,Atom &out,const std::optional<AtomTarget>&topic={},const QJsonObject *finiteDoc=nullptr,const QJsonArray &selection={}){
    Words w{clause};consumeRequestPrefix(w);const auto start=w;
    AtomTarget t;EdgeRange e;
    if(removal(w)&&target(w,t,finiteDoc,selection)){
        if(edge(w,e)&&w.end()&&QStringList{"video","audio","voice"}.contains(t.track)){out={commandFor(t,e.op,e.amount),true,t};return true;}
        if(audioProperty(w)&&w.end()&&t.track=="video"){out={commandFor(t,"volume",0,0),true,t};return true;}
        if(w.end()&&QStringList{"video","audio","voice"}.contains(t.track)){out={commandFor(t,"remove"),t.historical||t.selected||t.middle||t.newCounter||t.track!="video",t};return true;}
    }
    w=start;t={};w.eat(u"只");
    if(w.one({u"保留",u"留"})&&target(w,t,finiteDoc,selection)&&QStringList{"video","audio","voice"}.contains(t.track)){
        if(edge(w,e)&&w.end()){out={commandFor(t,e.op=="head"?"keep":"keep_tail",e.amount),true,t};return true;}
    }
    w=start;t={};
    if(target(w,t,finiteDoc,selection)){
        // A demonstrative refers to an immediately grounded topic in this
        // utterance, not a historical or selected object chosen by the model.
        if(t.historical&&t.ordinal==0&&topic&&(t.track==topic->track||t.historyTrackUnspecified)&&!t.middle)t=*topic;
        if(actionAfter(w,t,out,finiteDoc!=nullptr))return true;
    }
    if(topic&&actionAfter(start,*topic,out,finiteDoc!=nullptr)){out.complex=true;return true;}
    return false;
}
bool sameTarget(const Action&a,const Action&b){
    return a.track==b.track&&a.n==b.n&&a.historical==b.historical&&a.middle==b.middle&&a.selected==b.selected&&a.reverseOrdinal==b.reverseOrdinal&&a.musicOnly==b.musicOnly&&a.historyTrackUnspecified==b.historyTrackUnspecified&&a.selectedOnly==b.selectedOnly&&a.uniqueCaption==b.uniqueCaption&&a.audioRole==b.audioRole&&a.stableId==b.stableId&&a.exactTargetName==b.exactTargetName;
}
QStringList splitAtoms(const QString&p,bool&valid){
    QStringList result;QString clause;QChar close;valid=true;
    for(auto ch:p){
        if(!close.isNull()){
            clause+=ch;if(ch==close)close=QChar();continue;
        }
        if(ch==u'「')close=u'」';else if(ch==u'『')close=u'』';else if(ch==u'“')close=u'”';else if(ch==u'"')close=u'"';
        if(!close.isNull()){clause+=ch;continue;}
        if(ch==u'？'||ch==u'?'){valid=false;return {};}
        if(QStringLiteral("，,；;。！!\n").contains(ch)){
            if(!clause.trimmed().isEmpty())result.append(clause.trimmed());clause.clear();
        }else clause+=ch;
    }
    if(!close.isNull()){valid=false;return {};}
    if(!clause.trimmed().isEmpty())result.append(clause.trimmed());return result;
}
bool preserveClause(QString part,Parsed&r,const std::optional<AtomTarget>&topic,const QJsonObject *finiteDoc=nullptr,const QJsonArray&selection={}){
    Words w{part};w.one({u"但是",u"但",u"并",u"也"});
    const auto beginning=w;
    auto property=[](Words &q){
        auto v=q;v.eat(u"的");
        QString family;
        if(v.one({u"原声音轨",u"原声音量",u"原声音频",u"原声",u"原音",u"音量",u"声音"}))family="sound";
        else if(v.one({u"视频画面",u"画面"}))family="picture";
        else if(v.one({u"开始和结束时刻",u"开始和结束时间",u"起止时间",u"时长",u"长度",u"位置",u"时间点"}))family="timing";
        else if(v.one({u"入点",u"片头"}))family="in";
        else if(v.one({u"出点",u"片尾"}))family="out";
        else if(v.one({u"淡入淡出",u"淡入",u"淡出",u"转场"}))family="fade";
        else if(v.one({u"字幕文字",u"文字",u"字幕"}))family="caption";
        if(!family.isEmpty())q=v;
        return family;
    };
    auto noChange=[](Words &q){return q.one({u"都保持原样",u"都保持不变",u"保持原状",u"保持原样",u"保持不变",u"不用处理",u"不要改动",u"不要动",u"不要变",u"都不动",u"都不变",u"别碰",u"别动",u"不改动",u"不改",u"不变",u"不动"})&&q.end();};
    auto resolveTopic=[&](AtomTarget target){
        if(topic&&target.historical&&target.ordinal==0&&(target.historyTrackUnspecified||target.track==topic->track))return *topic;
        return target;
    };
    // A negative ordinal without a media noun (e.g. "别删第三条")
    // is not a new positive selector. When the immediately preceding
    // independently parsed topic has a concrete track/role, the abbreviated
    // protected ordinal inherits just that domain, never its stable ID or
    // operation. A conflicting protected ordinal still rejects the plan.
    auto protectionTarget=[&](Words &q,AtomTarget &result){
        auto candidate=q;
        const bool topicKnown=topic&&!topic->historyTrackUnspecified&&QStringList{"video","audio","voice","subtitle"}.contains(topic->track);
        if(target(candidate,result,finiteDoc,selection)){
            // An explicit media noun wins; a bare counter can inherit the
            // previous domain only when that domain is itself known.
            static const QRegularExpression bare(QStringLiteral(
                R"(^(?:倒数)?第[0-9０-９零〇一二两三四五六七八九十百]+(?:个|段|条)$)"));
            if(topicKnown&&bare.match(q.text.mid(q.pos,candidate.pos-q.pos)).hasMatch()){
                result.track=topic->track;result.musicOnly=topic->musicOnly;result.audioRole=topic->audioRole;
            }
            q=candidate;return true;
        }
        if(!topicKnown)return false;
        candidate=q;AtomTarget ordinalTarget;
        ordinalTarget.reverseOrdinal=candidate.eat(u"倒数");
        if(!candidate.eat(u"第"))return false;
        const auto n=chineseInt(candidate.number());
        if(n<=0||!candidate.one({u"条",u"个",u"段"}))return false;
        ordinalTarget.ordinal=n;ordinalTarget.track=topic->track;
        ordinalTarget.musicOnly=topic->musicOnly;ordinalTarget.audioRole=topic->audioRole;
        ordinalTarget.newCounter=true;q=candidate;result=ordinalTarget;return true;
    };
    // Complete, specifically named targets can protect an individual field
    // without freezing an unrelated video/music/caption operation globally.
    AtomTarget named;
    if(protectionTarget(w,named)&&!(named.musicOnly&&named.ordinal==0&&!named.historical&&!named.selectedOnly)&&!named.uniqueCaption){
        auto family=property(w);
        if(noChange(w)){
            r.targetProtections.append({commandFor(resolveTopic(named),""),family.isEmpty()?QStringLiteral("all"):family});return true;
        }
    }
    w=beginning;named={};
    if(w.one({u"不要",u"不用",u"别",u"禁止",u"不能",u"不"})){
        QString family;
        if(removal(w))family="remove";
        else if(w.one({u"静音",u"关闭原声",u"关掉声音",u"降低音量",u"改音量"}))family="sound";
        else if(w.one({u"修剪",u"裁剪",u"缩短",u"剪短"}))family="timing";
        if(!family.isEmpty()&&protectionTarget(w,named)&&w.end()){
            r.targetProtections.append({commandFor(resolveTopic(named),""),family});return true;
        }
    }
    w=beginning;
    if(w.one({u"现有字幕",u"字幕文字",u"字幕"})&&noChange(w)){r.preserveCaption=true;return true;}
    w=beginning;
    const auto scopePart=part.mid(w.pos);
    // Common preservation constraints keep all current other rows by default.
    if(w.one({u"其他",u"其它",u"其余",u"别的",u"前面的镜头",u"后面的镜头",u"背景声轨",u"背景音乐",u"背景音轨",u"配乐",u"原声音轨",u"原声音频",u"原声",u"原音",u"声音"})){
        if(EditOutcome::starts(scopePart,{"其他","其它","其余","别的"}))w.one({u"所有片段",u"片段",u"镜头",u"素材",u"音轨",u"字幕",u"视频"});
        if(w.one({u"都不动",u"都别动",u"都不变",u"都保持原样",u"保持原状",u"不动",u"不变",u"别动",u"不改动",u"不改",u"不要改",u"不要变",u"保持原样",u"保持不变"})&&w.end()){
            if(part.contains("前面的镜头")||part.contains("后面的镜头"))r.relativePreserve=true;
            if(EditOutcome::starts(scopePart,{"原声音轨","原声音频","原声","原音","声音"}))r.preserveOriginalAudio=true;
            if(EditOutcome::starts(scopePart,{"背景声轨","背景音乐","背景音轨","配乐"}))r.preserveMusic=true;
            return true;
        }
    }
    w={part};
    if(topic&&topic->track=="video"&&w.one({u"画面",u"视频画面"})&&
       w.one({u"保持原样",u"保持不变",u"不变",u"不动",u"不要动",u"别动"})&&w.end()){
        r.picturePreserved.append(commandFor(*topic,""));return true;
    }
    w={part};
    if(w.one({u"只改文字",u"只修改文字",u"只改字幕文字"})&&w.end()){
        r.preserveTiming=true;r.preserveTextOnly=true;return true;
    }
    w={part};
    if(w.one({u"时长",u"长度",u"开始和结束时刻",u"开始和结束时间",u"开始结束时间",u"时间点"})){
        if(w.one({u"别再变",u"不要变",u"别变",u"不变",u"不改",u"保持不变",u"保持"})&&w.end()){
            r.preserveTiming=true;return true;
        }
    }
    w={part};w.one({u"也",u"但"});
    if(w.one({u"不是",u"不要",u"别",u"不用",u"禁止",u"不"})){
        if(w.one({u"重排时间线",u"移动其他片段",u"自动收拢空白",u"收拢空白",u"连着挪后面那条",u"连带移动后面的片段",u"重新听写声音",u"重新识别原声",u"重新生成字幕"})&&w.end())return true;
        const bool removing=removal(w);
        if(removing||w.one({u"静音",u"关闭原声",u"关掉声音"})){
            AtomTarget n;
            if(removing&&w.one({u"视频",u"镜头",u"画面"})&&w.end()){r.forbidRemove=true;return true;}
            if(protectionTarget(w,n)&&w.end()&&n.ordinal>0&&!n.historical&&!n.selected&&!n.reverseOrdinal&&n.track=="video"){
                r.protectedOrdinals.append(n.ordinal);return true;
            }
        }
    }
    w={part};AtomTarget n;
    if(protectionTarget(w,n)&&w.one({u"不用处理",u"不要动",u"不改",u"保持原样",u"保持不变"})&&w.end()&&
       n.ordinal>0&&!n.historical&&!n.selected&&!n.reverseOrdinal&&n.track=="video"){
        r.protectedOrdinals.append(n.ordinal);return true;
    }
    w={part};
    if(w.one({u"价格",u"售价"})&&w.one({u"不要改成",u"不要改为",u"别改成",u"不改成"})){
        auto num=w.number(true);const auto value=numberValue(num);w.eat(u"元");
        if(value>=0&&w.end()){r.forbiddenPrices.append(value);return true;}
    }
    return false;
}
bool observationTopic(QString part,AtomTarget&topic,bool &protectPicture){
    Words w{part};consumeRequestPrefix(w);
    if(!target(w,topic))return false;
    if(w.one({u"开场",u"开头",u"头上",u"前面"})){
        w.one({u"有点",u"稍微",u"太",u"比较"});if(w.one({u"拖沓",u"拖",u"慢",u"长"})&&w.end())return true;
    }
    if(w.one({u"我留着",u"留着",u"我保留",u"要保留"})&&w.end()){protectPicture=topic.track=="video";return true;}
    if(topic.track=="subtitle"&&w.one({u"加一个空格",u"加空格",u"加个空格",u"整理文字"})&&w.end())return true;
    return false;
}
Parsed composeAtoms(const QString &p,const QJsonObject *finiteDoc=nullptr,const QJsonArray&selection={},
                    const QList<ClauseCertificate::Act>&acts={}){
    bool valid=false;const auto clauses=splitAtoms(p,valid);if(!valid||clauses.size()>6)return {};
    Parsed r;bool complex=false,positive=false;std::optional<AtomTarget> topic;QList<AtomTarget> picturePreserved;
    if(finiteDoc&&acts.size()!=clauses.size())return {};
    qsizetype clauseIndex=0;
    for(auto raw:clauses){
        using A=ClauseCertificate::Act;
        const auto act=finiteDoc?acts[clauseIndex]:A::Unknown;++clauseIndex;
        if(finiteDoc&&(act==A::Deferred||act==A::QueryNow)){topic.reset();continue;}
        auto part=raw.trimmed();if(part.endsWith(u'吧'))part.chop(1);
        if(part.isEmpty())return {};
        // Scope modifiers may be expressed as a separate complete clause.
        if((!finiteDoc||act==A::LocalHold)&&preserveClause(part,r,topic,finiteDoc,selection)){complex=true;continue;}
        if(finiteDoc&&act==A::LocalHold){
            // Bounded native ops cannot create a track/clip or an export.
            // The existing immutable allowed_ops/export-null Guard and
            // outside-scope checks prove these negative requirements.
            if(TypedIntent::ownerRouteEnabled()&&(OwnerRoute::noAddition(part)||OwnerRoute::noExport(part))){complex=true;continue;}
            return {};
        }
        Atom a;
        if((!finiteDoc||act==A::EditNow)&&parseAtom(part,a,topic,finiteDoc,selection)){
            complex|=a.complex;
            if(a.action.op=="fade"&&!r.actions.isEmpty()&&r.actions.last().op=="fade"&&sameTarget(r.actions.last(),a.action)){
                auto &prior=r.actions.last();
                if((prior.fadeIn>=0&&a.action.fadeIn>=0)||(prior.fadeOut>=0&&a.action.fadeOut>=0)){
                    r.problem="淡入淡出要求冲突。";r.matched=true;return r;
                }
                if(a.action.fadeIn>=0)prior.fadeIn=a.action.fadeIn;
                if(a.action.fadeOut>=0)prior.fadeOut=a.action.fadeOut;
            }else if(!r.actions.isEmpty()&&sameTarget(r.actions.last(),a.action)&&
                     ((r.actions.last().op=="head"&&a.action.op=="tail")||(r.actions.last().op=="tail"&&a.action.op=="head"))){
                auto &prior=r.actions.last();
                const auto head=prior.op=="head"?prior.amount:a.action.amount;
                const auto tail=prior.op=="tail"?prior.amount:a.action.amount;
                prior.op="trim_edges";prior.amount=head;prior.tailAmount=tail;
            }else r.actions.append(a.action);
            topic=a.target;positive=true;continue;
        }
        AtomTarget candidate;bool protectPicture=false;
        if(finiteDoc&&act==A::Topic){
            Words w{part};consumeRequestPrefix(w);
            if(target(w,candidate,finiteDoc,selection)&&w.end()){
                topic=candidate;complex=true;continue;
            }
        }
        if((!finiteDoc||act==A::Topic)&&observationTopic(part,candidate,protectPicture)){
            if(protectPicture){picturePreserved.append(candidate);r.picturePreserved.append(commandFor(candidate,""));}
            topic=candidate;complex=true;continue;
        }
        // An unknown substantive clause cannot be stripped to authorize a
        // partial destructive action. Keep the existing guarded fallback.
        return {};
    }
    if(r.actions.size()>1)complex=true;
    if(!positive||(!complex&&!finiteDoc))return {};
    if(r.actions.size()>3)r.problem="请分开编辑多个片段。";
    if(r.preserveCaption&&std::any_of(r.actions.begin(),r.actions.end(),[](const auto&a){return a.track=="subtitle";}))r.problem="字幕保留要求有冲突。";
    if(r.preserveTextOnly&&std::any_of(r.actions.begin(),r.actions.end(),[](const auto&a){return a.op!="caption_text";}))r.problem="只改文字要求有冲突。";
    if(r.forbidRemove&&std::any_of(r.actions.begin(),r.actions.end(),[](const auto&a){return a.op=="remove";}))r.problem="删除要求有冲突。";
    if(r.relativePreserve&&r.actions.size()>1)r.problem="请确认需保留的镜头范围。";
    if(r.preserveOriginalAudio&&std::any_of(r.actions.begin(),r.actions.end(),[](const auto&a){
        // Keeping original sound includes its source interval and audible
        // content. A trim/removal of an attached video would also cut sound.
        return a.track=="video"&&(a.op=="volume"||a.op=="head"||a.op=="tail"||a.op.startsWith("keep")||a.op=="remove"||a.op=="trim_edges");
    }))r.problem="原声要求有冲突。";
    for(const auto &t:picturePreserved)for(const auto &cmd:r.actions)
        if(sameTarget(commandFor(t,""),cmd)&&cmd.op!="volume")r.problem="画面保留要求有冲突。";
    if(r.preserveTiming&&std::any_of(r.actions.begin(),r.actions.end(),[](const auto&a){return a.op=="head"||a.op=="tail"||a.op.startsWith("keep")||a.op=="remove";}))
        r.problem="时间范围要求冲突。";
    if(!r.forbiddenPrices.isEmpty()){
        bool caption=false;const QRegularExpression tokens(QStringLiteral("[0-9０-９]+(?:[.][0-9０-９]+)?|[零〇一二两三四五六七八九十百]+(?:点[零〇一二三四五六七八九]+)?"));
        for(const auto&a:r.actions)if(a.op=="caption_text"){
            caption=true;auto it=tokens.globalMatch(a.text);
            if(!a.replacementNumber.isEmpty()&&r.forbiddenPrices.contains(numberValue(a.replacementNumber)))r.problem="字幕数字要求冲突。";
            while(it.hasNext()){
                auto token=it.next().captured();
                for(auto &ch:token)if(ch>=QChar(0xff10)&&ch<=QChar(0xff19))ch=QChar(ushort(ch.unicode()-0xff10+'0'));
                const auto v=numberValue(token);if(r.forbiddenPrices.contains(v))r.problem="字幕数字要求冲突。";
            }
        }
        if(!caption)r.problem="请确认应保留的价格文字。";
    }
    r.matched=true;return r;
}

// Independently ground model proposal authority from atomic source evidence.
// No full sentence template, provider command, or model-supplied Guard is
// used here. Unsupported/ambiguous semantic evidence remains a clarification.
struct TimeFact {qint64 ms=0;qsizetype start=0,end=0;};
QString asciiDigits(QString v){for(auto &c:v)if(c>=QChar(0xff10)&&c<=QChar(0xff19))c=QChar(ushort(c.unicode()-0xff10+'0'));return v;}
QList<TimeFact> timeFacts(const QString&text){
    static const QRegularExpression re(QStringLiteral(R"(([零〇一二两三四五六七八九十百]+分之[零〇一二两三四五六七八九十百]+|[0-9０-９]+(?:[.][0-9０-９]+)?|[零〇一二两三四五六七八九十百]+(?:点[零〇一二三四五六七八九]+)?|半)(毫秒|秒钟|秒|ms|s)(半)?)"));
    QList<TimeFact> facts;auto it=re.globalMatch(text);
    while(it.hasNext()){
        const auto m=it.next();auto number=asciiDigits(m.captured(1));
        double n=number=="半"?.5:numberValue(number);
        const auto sep=number.indexOf("分之");
        if(sep>=0){
            const auto den=numberValue(number.left(sep)),num=numberValue(number.mid(sep+2));
            n=den>0&&num>0?num/den:-1;
        }
        const bool milli=m.captured(2)=="毫秒"||m.captured(2)=="ms";
        if(m.captured(3)=="半"){if(milli)n=-1;else n+=.5;}
        const auto value=n*(milli?1.:1000.);
        if(!std::isfinite(value)||value<=0||value>std::numeric_limits<qint32>::max()||
            std::abs(value-qRound64(value))>.000001)return {};
        facts.append({qRound64(value),m.capturedStart(),m.capturedEnd()});
    }
    return facts;
}
QString nearestLabel(const QString&text,const TimeFact&fact,const QStringList&a,const QStringList&b){
    int best=std::numeric_limits<int>::max();QString result;bool tie=false;
    auto scan=[&](const QStringList&words,QString kind){
        for(const auto &w:words)for(int at=text.indexOf(w);at>=0;at=text.indexOf(w,at+1)){
            // Distance between disjoint atom intervals, not arbitrary words.
            const auto finish=at+w.size();
            const int distance=finish<=fact.start?int(fact.start-finish):at>=fact.end?int(at-fact.end):0;
            if(distance<best){best=distance;result=kind;tie=false;}
            else if(distance==best&&result!=kind)tie=true;
        }
    };
    scan(a,"first");scan(b,"last");return tie||best>20?QString():result;
}
bool preservationOnly(QString s){
    s=s.trimmed();
    return EditOutcome::starts(s,{"其他","其余","另两个","另外","原位置","开始和结束","位置","字幕和","原视频声画","音频原样","原声原样","背景音轨","背景声轨",
        "不用删除","保留画面","不重排","不要重排","不要自动","不要合并","不要重新","别自动","别合并","别重排","不改","只改","时间轴留下"})&&
        EditOutcome::any(s,{"不动","不变","保持","保留","别碰","不改","空位","重新","重排","合并","只改","不用删除"})||
        EditOutcome::any(s,{"不要动","不用处理","别碰","别动","不动","保持原样","保持不变","原样保留"})&&
        EditOutcome::expected(s,true).isEmpty();
}
// Media questions often omit the noun "video": "前几秒他说的那句是啥",
// "开场那个人在干嘛". Require an observation speech act plus an actual
// recorded-content cue (and, for generic nouns, local media/time context).
// This is deliberately not an edit recognizer or an authority grant.
bool naturalMediaObservation(const QString &text){
    static const QRegularExpression context(QStringLiteral(
        R"(原片|原视频|素材|视频|画面|镜头|片段|现场|原声|原音|音频|声音|口播|成片|片子|影像|开头|开场|片首|片尾|结尾|末尾|从头到尾|最后|最开始|前[几两一二三四五六七八九十0-9０-９]+秒|后[几两一二三四五六七八九十0-9０-９]+秒|第[0-9０-９零〇一二两三四五六七八九十百]+(?:个|段|秒|条)|这段|那段|这一幕|那一幕|这一帧|那一帧|头一段|首段|前半段|后半段|里头|里面|其中|屏幕上)"));
    static const QRegularExpression ask(QStringLiteral(
        R"(怎么|如何|怎样|为什么|什么|啥|干嘛|何时|哪里|哪(?:个|些|段|种|句|几个)|几(?:个|人|行|句|声|字)|多少|有没有|有无|是不是|是否|会不会|能不能|能否|还是|吗|么|吵不吵|响不响|清不清楚|看不看得清|听不听得清)"));
    static const QRegularExpression observeRequest(QStringLiteral(
        R"(^(?:(?:请|麻烦|帮我|替我|给我|仔细|认真|先|再|从头到尾|现在|只|仅|听着|你|您)[ 　]*)*(?:听听|听一下|听一听|听下|听一会|看看|看一下|看下)(?![ ]*(?:怎么|如何|怎样)))"));
    static const QRegularExpression actualSignal(QStringLiteral(
        R"(听(?:得|不|到|见|清|出|着|上去|起来|一下|一听|听)|看(?:见|到|清|出|上去|起来)|说(?:了|的|话|过|完|到|什么)|讲(?:话|了|的|完|到|什么)|念(?:了|的|到)|提到|喊(?:了|的|叫)|对白|台词|口播|人声|说话的|笑声|哭声|咳嗽|狗叫|叫声|鸣叫|敲门声|脚步声|声响|响声|动静|没声|无声|有(?:没有)?声音|听不清|吵不吵|响不响|吵闹|噪声|杂音|语言|在(?:干嘛|干什么|做什么)|拿着|穿着|手里|左上角|右上角|左下角|右下角|出现|冒出|闪(?:过|现|一下)|那一闪|(?:画面|屏幕)(?:里|中|上)(?:的)?(?:文字|字|字幕)|写着|写了|有没有写|字样|那行字|几行字|(?:(?:那几个字|这几个字|那些字|这些字|那两字|这两字|那两个字|这两个字|哪几个字|哪些字|那串字符|这串字符|那些字符|这些字符|那串数字|这串数字)(?:到底|究竟|读起来|念起来|是)?(?:是什么|什么|是啥|啥|是什么意思|怎么念|读什么|是多少|多少))|那个词|哪个词|英文|中文|二维码|白天|晚上|黑屏|人物|行人|颜色|物体|场景|动作|场面|情节|主题)"));
    // Direct sensory references and actual speech need no explicit asset
    // noun; conversational "你上一轮说..." is not an observation of media.
    static const QRegularExpression implicitSignal(QStringLiteral(
        R"(听(?:得|不|到|见|清|出|着|上去|起来|一下|一听|听)|看(?:见|清|出|上去|起来)|(?:有没有|有无|哪里有|有)(?:人|谁)(?:在)?(?:说话|讲话)|(?:他说|她说|他们说|说的那句|讲的那句)|屏幕上)"));
    static const QRegularExpression dialogueQuestion(QStringLiteral(
        R"(^(?:你|您|助手|模型)(?:刚才|之前|上一轮|上次|先前|原来)?(?:说|讲|回答|回复))"));
    static const QRegularExpression editState(QStringLiteral(
        R"((?:帧率|分辨率|文件(?:大小|体积|类型|格式|容量|名字|名称)|编码|时间线(?:位置|时长|空位)|(?:总|当前|现有|已有)时长|(?:音量|音轨|帧率|速度)(?:设置|数值|值|当前|目前)|是否(?:关闭|静音|启用)|有(?:没有)?音轨))"));
    static const QRegularExpression genuinePerception(QStringLiteral(
        R"(听(?:得|不|到|见|清|出|着|上去|起来|一下|一听|听)|看(?:见|到|清|出|上去|起来)|画面(?:里|中|上)|屏幕上|录到|拍到|他说|她说|说话|讲话|笑声|咳嗽)"));
    static const QRegularExpression interiorQuestion(QStringLiteral(
        R"((?:画面|镜头|原片|视频|片子)(?:里|中|上|内|里面)[^，。；！？;!?\n]{0,12}(?:有什么|是什么|有哪些|有啥|在干嘛))"));
    const auto phrase=text.trimmed();
    if(dialogueQuestion.match(phrase).hasMatch())return false;
    if(editState.match(phrase).hasMatch()&&!genuinePerception.match(phrase).hasMatch())return false;
    const bool reading=observeRequest.match(phrase).hasMatch();
    if(!reading&&!ask.match(phrase).hasMatch())return false;
    return implicitSignal.match(phrase).hasMatch()||interiorQuestion.match(phrase).hasMatch()||
        (context.match(phrase).hasMatch()&&(actualSignal.match(phrase).hasMatch()||reading&&
            (phrase.contains("原声")||phrase.contains("原音")||phrase.contains("画面"))));
}
bool explicitConsultation(const QString&prompt){
    if(TypedIntent::ownerRouteEnabled()){
        const auto route=TypedIntent::finiteRoute(prompt);
        if(route==TypedIntent::FiniteRoute::ReadOnly)return true;
        if(route!=TypedIntent::FiniteRoute::Legacy)return false;
    }
    if(TypedIntent::finiteAuthorityEnabled()){
        const auto route=TypedIntent::finiteRoute(prompt);
        if(route==TypedIntent::FiniteRoute::ReadOnly||route==TypedIntent::FiniteRoute::NoWrite)return true;
        if(route==TypedIntent::FiniteRoute::Edit)return false;
    }
    static const QRegularExpression literal(QStringLiteral(R"re(「[^」]*」|“[^”]*”|"[^"]*"|『[^』]*』)re"));
    static const QRegularExpression separator(QStringLiteral("[，,。；;！？!?\\n]+|然后|随后|接着"));
    static const QRegularExpression globalHold(QStringLiteral(
        R"(^(?:我|我们)?(?:(?:未确认|没确认|确认之前|确认前)(?:先|暂时)?|先|暂时|暂|目前|现在|当前|当下)?(?:还)?(?:不要|不用|无需|不必|不想|不打算|不允许|别|不|禁止)(?:任何|先|实际|直接|立刻|马上|真正|再)*(?:修改|更改|改动|改|执行|操作|动手|应用|写入|剪辑|剪|动)(?:现有|当前|原来的|原|这个|本)?(?:草稿|时间线|项目|视频)?$)"));
    static const QRegularExpression production(QStringLiteral(
        R"((?:剪(?:辑)?(?:成|为|出|(?:一|1)?[条个段部支份])|做(?:成|为|出|(?:一|1)?[条个段部支份])|制作|整理成|产出|精剪|重剪|重新剪|(?:来|整|搞|弄)(?:一|1)?[条个部支]))"));
    static const QRegularExpression interrogative(QStringLiteral(
        R"((?:怎么|如何|怎样|为什么|什么(?:方法|步骤|状态|内容|格式|名字|名称|设置)?|啥|是什么样|能否告诉|是否|是不是|会不会|能不能|可不可以|可以不可以|多长|多久|多大|多宽|多高|几(?:个|段|条|秒|行|帧|分钟|种|处|层|项|轨)|多少|哪(?:个|些|一[个段条行处]|段|条|行|种|儿|里|边)|何(?:处|时|种|项|个|意)|有没有|有无))"));
    static const QRegularExpression explicitRead(QStringLiteral(
        R"(^(?:(?:先|再|现在|目前|当前|此刻|当下|这次|本次|这一轮|只|仅|只想|仅需|帮我|替我|给我|可以|能否|能不能|你能|你可以|请)\s*)*(?:告诉我|只告诉我|说说|只说|问一下|请问|问|教我|讲讲|解释|说明|查询|查一下|查下|查看|看一下|看下|看看|了解|列出|统计|汇总|核查|核对|检查|确认(?:一下)?|演示|展示(?:一下)?|提(?:个|几个)?建议|提(?:个|几个)?方案))"));
    static const QRegularExpression queryPrefix(QStringLiteral(
        R"(^(?:怎么|如何|怎样|为什么|请问|我想知道|我想问|想知道|想了解|你觉得|我能|我可以|能不能|能否|可否|可以不可以|可不可以|是否|会不会|有没有|假如|假设|如果|若是|要不要))"));
    static const QRegularExpression directAbility(QStringLiteral(
        R"(^(?:你|您)?(?:能不能|可不可以|可以不可以|能否|可以|能)(?:帮我|替我|请你|直接))"));
    // Future intention and owner-dependent decisions do not authorize a
    // simultaneous edit. Keep them distinct from a same-turn sequence
    // such as "先剪短，随后告诉我时长".
    static const QRegularExpression ownerDeferred(QStringLiteral(
        R"(^(?:(?:稍后|晚点|之后|以后|回头|过会儿|下次|将来|后面)(?:我|我们)(?:再|会|准备|打算|想|考虑|决定)?|(?:我|我们)(?:还|会|准备|打算|想|计划|考虑)?(?:稍后|晚点|之后|以后|回头|过会儿|下次|将来|后面)(?:再|才|会|准备|打算|想|决定)?|(?:等|待)(?:我|我们)[^，。；！？;!?\n]{1,40}(?:后|之后|以后|了|时)?(?:再|才)|(?:要不要|是否|何时|怎么|什么时候|剪不剪)[^，。；！？;!?\n]{0,28}(?:我|我们)(?:稍后|之后|晚点|回头|自己|再|来)(?:决定|确定|考虑)))"));
    static const QRegularExpression futureTemporal(QStringLiteral(
        R"((?:稍后|晚点|晚些时候|待会儿?|过一会儿?|过会儿|之后|以后|将来|未来|回头|到时候|后续|后面|下回|下次|下一次|下一轮|明天|下个阶段))"));
    static const QRegularExpression ownerModal(QStringLiteral(
        R"((?:(?:我|我们)[^，。；！？;!?\n]{0,18}(?:会|将|打算|准备|计划|再|决定|确认|考虑|想|希望)|(?:由我|由我们)(?:来)?(?:决定|确认|处理|选择)))"));
    static const QRegularExpression futureStatement(QStringLiteral(
        R"(^(?:稍后|晚点|晚些时候|待会儿?|过会儿|之后|以后|将来|未来|回头|到时候|后续|后面|下回|下次|下一轮|明天)(?:我|我们)?(?:还|仍|再)?(?:会|将会|将|考虑|准备|打算|计划|想|希望))"));
    static const QRegularExpression presentMarker(QStringLiteral(
        R"((?:现在|当前|目前|当下|此刻|这次|本次|这一轮|马上|立刻|直接))"));
    // Exclusive current read verbs are their own authority constraint,
    // regardless of the genre/action mentioned in another future clause.
    static const QRegularExpression currentReadOnly(QStringLiteral(
        R"(^(?:(?:我|我们|现在|当前|目前|当下|此刻|这次|本次|这一轮|先|暂时)\s*)*(?:只|仅)(?:想|需|需要|要)?(?:核查|核对|查一下|查下|查询|查看|看一下|看下|看看|查|看|了解|问|确认(?:一下)?|检查|告诉我|说说|说明|解释)(?:一下|下)?)"));
    static const QRegularExpression currentAction(QStringLiteral(
        R"((?:剪短|缩短|截短|裁短|裁剪|剪辑|剪掉|删掉|删除|静音|关闭|加上|添加|调高|降低|移走|移除|替换|修改|生成|导出|改变|应用|重剪|移动))"));
    // A real positive component directive in a neighboring clause must not
    // be demoted merely because the owner also asks how it sounds/looks.
    // This only blocks a read-only classification; it grants no edit authority.
    static const QRegularExpression explicitEffect(QStringLiteral(
        R"(^(?:(?:先|现在|马上|帮我|替我|请你|请)[ 　]*)?(?:给|把|将)[^，。；！？;!?\n]{1,32}(?:加(?:上|点|一点|一些|个|一个)?|添加|加入|去除|取消|移除)(?:一点|一些)?(?:回声|混响|颤音|降噪|变声|音乐|配乐|音效|滤镜|字幕|贴纸|转场))"));
    // Direct literal-text alterations remain a positive owner directive;
    // the demonstrative "那几个字" must not be mistaken for asking how many.
    // This only rejects read-only classification; it grants no edit authority.
    static const QRegularExpression explicitTextChange(QStringLiteral(
        R"(^(?:(?:请|帮我|替我|先|再|马上|现在|直接)[ 　]*)*(?:把|将)[^，。；！？;!?\n]{0,20}(?:画面|屏幕|原片|视频|镜头)[^，。；！？;!?\n]{0,24}(?:字|字符|文字|字幕)[^，。；！？;!?\n]{0,8}(?:改成|改为|换成|替换成|替换为|删掉|删除|去掉|重写))"));
    auto p=prompt.trimmed();p.replace(literal,QStringLiteral(" 引文 "));
    bool readQuestion=false,localProtection=false,positive=false,unclassified=false;
    bool exclusiveCurrentRead=false,definiteImmediate=false;
    for(auto c:p.split(separator,Qt::SkipEmptyParts)){
        c=c.trimmed();
        for(const auto&prefix:QStringList{"麻烦您","麻烦你","麻烦","请您","请你","请"})
            if(c.startsWith(prefix)){c.remove(0,prefix.size());c=c.trimmed();break;}
        if(globalHold.match(c).hasMatch())return true;
        const auto onlyRead=currentReadOnly.match(c);
        if(onlyRead.hasMatch()&&!EditOutcome::starts(c.mid(onlyRead.capturedEnd()).trimmed(),
            {"执行","应用","提交","导出","删除","修改","重剪","重新剪辑","发布"})){
            exclusiveCurrentRead=true;readQuestion=true;continue;
        }
        if(QStringList{"先别动","先不要动","先不要做","先不执行","别执行","不要实际执行","先不要实际执行","不要实际修改",
            "不要修改草稿","不要动时间线","不改时间线","不修改时间线","不改草稿","别改草稿","仅预览","只看","只给建议","只给方案",
            "只告诉我怎么做","不要执行","不要操作","别动","不执行","先不要改动","先别操作","先别改草稿","不要改动"}.contains(c)||
           EditOutcome::starts(c,{"只回答","只解释","只给我建议","只给我方案","只做方案"}))return true;
        const bool direct=directAbility.match(c).hasMatch();
        const auto output=production.match(c),ask=interrogative.match(c);
        const auto readVerb=explicitRead.match(c),questionHead=queryPrefix.match(c),action=currentAction.match(c);
        const auto future=futureTemporal.match(c),now=presentMarker.match(c);
        const bool currentBeforeFuture=now.hasMatch()&&action.hasMatch()&&now.capturedStart()<action.capturedStart()&&
            (!future.hasMatch()||now.capturedStart()<future.capturedStart())&&!readVerb.hasMatch()&&!questionHead.hasMatch();
        const bool futureOwner=future.hasMatch()&&(ownerModal.match(c).hasMatch()||futureStatement.match(c).hasMatch())&&!currentBeforeFuture&&!direct;
        if((ownerDeferred.match(c).hasMatch()||futureOwner)&&!currentBeforeFuture){
            // No independently authorized write in this deferred clause.
            // A subsequent actual question still receives a real answer.
            unclassified=true;continue;
        }
        if(explicitTextChange.match(c).hasMatch()&&!questionHead.hasMatch()&&!readVerb.hasMatch()){
            positive=true;definiteImmediate=true;continue;
        }
        bool question=!direct&&(questionHead.hasMatch()||readVerb.hasMatch()||
            c.endsWith("前")||c.endsWith("之前")||
            (ask.hasMatch()&&(!output.hasMatch()||ask.capturedStart()<output.capturedStart())));
        const bool immediate=EditOutcome::starts(c,{"先","现在","目前","直接","帮我","替我","把","将","然后","接着","再","马上","立刻"})&&
            action.hasMatch()&&!readVerb.hasMatch()&&!questionHead.hasMatch()&&
            (!ask.hasMatch()||action.capturedStart()<ask.capturedStart())&&!EditOutcome::expected(c,true).isEmpty();
        // "做一条展示怎样洗手的教程" describes content. The same
        // noun/verb after an actual how-to question is a consultation.
        if(!direct&&!output.hasMatch()&&EditOutcome::any(c,{"操作步骤","操作方法","剪辑教程","的效果预览","效果怎么样","效果如何",
            "剪辑建议","给我方案","提几个建议","比较好","怎么做","问一下","的利弊","是否可行","的时长","当前是什么状态"})&&
            EditOutcome::expected(c,true).isEmpty())question=true;
        if(!direct&&!output.hasMatch()&&c.endsWith("吗")&&EditOutcome::expected(c,true).isEmpty())question=true;
        if(!direct&&!output.hasMatch()&&naturalMediaObservation(c))question=true;
        if(immediate)question=false;
        if(question){readQuestion=true;continue;}
        if(EditOutcome::starts(c,{"我不要","我不想","不要","不用","不需要","别","不改","不删","不剪","不静音","保持","保留","不导出"})&&
            EditOutcome::expected(c,true).isEmpty()){localProtection=true;continue;}
        const bool explicitComponent=explicitEffect.match(c).hasMatch();
        const bool hasPositive=output.hasMatch()||explicitComponent||!EditOutcome::expected(c,true).isEmpty()||
            EditOutcome::starts(c,{"只让","仅让","让","使","只把","仅把","直接"});
        positive|=hasPositive;unclassified|=!hasPositive;
        if(hasPositive){
            const auto targetScope=ScopeEvidence::inspect(c,true);
            const bool condensedDirective=targetScope.action&&targetScope.scoped&&!targetScope.readOnly;
            definiteImmediate|=direct||immediate||currentBeforeFuture||condensedDirective||explicitComponent||
                (action.hasMatch()&&action.capturedStart()==0)||(output.hasMatch()&&output.capturedStart()==0)||
                EditOutcome::starts(c,{"把","将","帮我","替我","先","再","直接","现在","马上","立刻","你给我","请","只让","仅让","让","使"});
        }
    }
    // A current-only query supersedes a prospective/declarative editing
    // idea. It cannot excuse an independent same-turn imperative.
    if(exclusiveCurrentRead&&!definiteImmediate)return true;
    // A local preservation constraint alone can be acknowledged. It is
    // not evidence that an adjacent unrecognized positive clause is
    // merely a question (e.g. "保留画面，只让第2段无声").
    // Unrecognized language still confers no edit authority by itself.
    return !positive&&(readQuestion||(localProtection&&!unclassified));
}
// A valid structured Query has no commands/targets/postcondition and
// therefore only returns an answer. Determine truth by the presence of an
// independently positive editing demand, not a list of question synonyms.
bool canCompleteReadOnlyAnswer(const QString&owner){
    if(explicitConsultation(owner))return true;
    if(EditRequest::exportOnly(owner)||EditRequest::splitExportCount(owner)>1||!EditOutcome::expected(owner,true).isEmpty())return false;
    const auto scope=ScopeEvidence::inspect(owner,true);
    if(scope.action||EditRequest::classify(owner,true)==EditRequest::Kind::Edit)return false;
    // An unrecognized owner imperative cannot be discharged by a model
    // answer. Look at addressed-object grammar and action stems, not a
    // finite list of complete phrased instructions. Explicit read verbs
    // and protective clauses remain read-only.
    static const QRegularExpression literal(QStringLiteral(R"re(「[^」]*」|“[^”]*”|"[^"]*"|『[^』]*』)re"));
    static const QRegularExpression separator(QStringLiteral("[，,。；;！？!?\\n]+"));
    static const QRegularExpression actionStem(QStringLiteral(R"((?:剪|裁|截|删|改|调|挪|移|缩|延|加|去除|静音|关闭|开启|生成|制作|设置|替换|处理|应用|执行))"));
    auto text=owner;text.replace(literal,QStringLiteral(" 引文 "));
    for(auto clause:text.split(separator,Qt::SkipEmptyParts)){
        clause=clause.trimmed();
        if(EditOutcome::starts(clause,{"不","不要","不用","别","先别","保持","保留"})||
           EditOutcome::any(clause,{"告诉我","只说","说说","看看","查询","查看","解释","说明","怎么","如何","为什么","是否","有多","多少","几秒","多长"}))continue;
        bool requested=false;
        for(auto prefix:QStringList{"麻烦你","麻烦","请你","请","帮我","替我","直接","给我"})
            if(clause.startsWith(prefix)){requested=true;clause.remove(0,prefix.size());clause=clause.trimmed();break;}
        const auto action=actionStem.match(clause);
        if(EditOutcome::starts(clause,{"把","将"})||(action.hasMatch()&&(requested||action.capturedStart()==0)))return false;
    }
    return true;
}
struct ProposalHint {QString span,id,op;QJsonObject command;};
QString effectFamily(const QString&op){
    if(op=="trim")return "trim";if(op=="remove")return "remove";if(op=="volume")return "sound";
    if(op=="fade")return "fade";if(op=="caption_text")return "caption";return {};
}
std::optional<QList<ProposalHint>> parseHints(const QString&prompt,const QJsonObject&doc,const QJsonObject&candidate,const QJsonArray&evidence){
    const auto commands=candidate["commands"].toArray(),targets=candidate["target_ids"].toArray();
    if(candidate["kind"]!="edit"||commands.isEmpty()||commands.size()>3||commands.size()!=evidence.size())return {};
    QSet<QString> actualIds,proposedIds;QList<ProposalHint> hints;
    for(auto v:doc["clips"].toArray()){
        const auto id=v.toObject()["id"].toString();
        if(id.isEmpty()||actualIds.contains(id))return {};
        actualIds.insert(id);
    }
    for(auto v:targets){const auto id=v.toString();if(id.isEmpty()||!actualIds.contains(id)||proposedIds.contains(id))return {};proposedIds.insert(id);}
    QSet<QString> usedIds;
    for(qsizetype i=0;i<commands.size();++i){
        if(!commands.at(i).isObject()||!evidence.at(i).isObject())return {};
        const auto c=commands.at(i).toObject(),e=evidence.at(i).toObject();
        const auto id=c["clip_id"].toString(),op=c["op"].toString(),span=e["user_text"].toString();
        if(!proposedIds.contains(id)||effectFamily(op).isEmpty()||e.keys().size()!=3||e["clip_id"]!=id||e["op"]!=op||
           span.size()<2||span.size()>4096||!prompt.contains(span))return {};
        QSet<QString> fields{"op","clip_id"};
        if(op=="trim")fields.unite({"in_ms","duration_ms"});else if(op=="volume")fields.insert("gain");
        else if(op=="fade")fields.unite({"fade_in_ms","fade_out_ms"});else if(op=="caption_text")fields.insert("text");
        QSet<QString> got;for(auto it=c.begin();it!=c.end();++it)got.insert(it.key());if(got!=fields)return {};
        usedIds.insert(id);hints.append({span,id,op,c});
    }
    if(usedIds!=proposedIds)return {};
    return hints;
}
bool positiveAnchor(QString clause,const QString&family){
    // Ignore quoted content as action language. A model cannot extract an
    // imperative from the caption literal or from a negated predicate.
    static const QRegularExpression quoted(QStringLiteral(R"re(「[^」]*」|“[^”]*”|"[^"]*"|『[^』]*』)re"));
    clause.replace(quoted,QStringLiteral(" 引文 "));
    if(EditOutcome::starts(clause,{"能不能","可不可以","可以不可以"})&&EditOutcome::any(clause,{"帮我","替我","请你","直接"})){
        for(const auto&prefix:QStringList{"能不能","可不可以","可以不可以"})if(clause.startsWith(prefix)){clause.remove(0,prefix.size());break;}
    }
    if(explicitConsultation(clause)||EditOutcome::starts(clause,{"不要","别","不用","不必","不能","不可以","不应","先不","不想","不建议","不是","不改"}))return false;
    QStringList operations;
    if(family=="trim")operations={"剪","裁","去掉","拿掉","保留","只留","缩短","截取","删去","删掉","移除"};
    else if(family=="remove")operations={"删除","删掉","删去","移除","去掉","拿掉"};
    else if(family=="sound")operations={"静音","无声","关","调","降","减","提高","增加","去掉","小一点","低一点","大一点","高一点"};
    else if(family=="fade")operations={"淡入","淡出"};
    else if(family=="caption")operations={"改","换","写","替换"};
    const auto action=EditOutcome::earliest(clause,operations);
    const auto negative=EditOutcome::earliest(clause,{"不要","别","不用","不必","不能","不可以","不应","不想","不建议","不允许","禁止","不删","不剪","不静音","不改","不调整","不降低","不降","不减","不调"});
    if(action<0||(negative>=0&&negative<=action))return false;
    if(family=="trim")return EditOutcome::any(clause,{"剪","裁","去掉","拿掉","保留","只留","缩短","截取","删去","删掉","移除"})&&
        !timeFacts(clause).isEmpty();
    if(family=="remove")return EditOutcome::any(clause,{"删除","删掉","删去","移除","去掉","拿掉"})&&
        timeFacts(clause).isEmpty()&&!EditOutcome::any(clause,{"原声","声音","原音","字幕文字"});
    if(family=="sound")return EditOutcome::any(clause,{"静音","无声","原声","原音","声音","音量"})&&
        EditOutcome::any(clause,{"静音","无声","关","调","降","低","减","提高","增加","小","大","去掉"});
    if(family=="fade")return EditOutcome::any(clause,{"淡入","淡出"})&&
        !EditOutcome::any(clause,{"原声","原音","音频","声音的","音量"});
    if(family=="caption")return EditOutcome::any(clause,{"字幕","文字"})&&
        EditOutcome::any(clause,{"改","换","写成","写为","替换"});
    return false;
}
std::optional<ScopeEvidence::Mention> mentionForId(const QJsonObject&doc,const QString&id){
    QString track;
    for(auto v:doc["clips"].toArray()){const auto row=v.toObject();if(row["id"]==id){track=row["track"].toString();break;}}
    if(track!="video"&&track!="subtitle"&&track!="audio"&&track!="voice")return {};
    // Use the same actual ordered resolution/ambiguity contract as explicit
    // owner ordinals, not an ordinal supplied by a model. Sort once, then
    // validate only the resulting ordinal rather than rescanning each row.
    QList<QJsonObject> rows;
    for(auto v:doc["clips"].toArray())if(v.toObject()["track"]==track)rows.append(v.toObject());
    std::stable_sort(rows.begin(),rows.end(),[](const auto&a,const auto&b){return a["startMs"].toInteger()<b["startMs"].toInteger();});
    for(qsizetype i=0;i<rows.size();++i)if(rows.at(i)["id"]==id){
        ScopeEvidence::Mention m{int(i+1),track,false,false};
        return ScopeEvidence::resolve(doc,m)==id?std::optional<ScopeEvidence::Mention>(m):std::nullopt;
    }
    return {};
}
std::optional<Action> groundedEffect(const QString&text,const QString&family,const ScopeEvidence::Mention&m,
                                      const QJsonObject&row={},const QJsonObject&hint={}){
    Action a{m.track,"",m.ordinal,0,0};a.reverseOrdinal=m.reverse;a.musicOnly=m.musicOnly;a.audioRole=m.audioRole;
    if(family=="caption"){
        if(m.track!="subtitle")return {};
        static const QRegularExpression quotes(QStringLiteral(R"re(「([^」]*)」|“([^”]*)”|"([^"]*)")re"));
        auto it=quotes.globalMatch(text);
        if(it.hasNext()){
            const auto match=it.next();if(it.hasNext())return {};
            for(int i:{1,2,3})if(!match.captured(i).isEmpty())a.text=match.captured(i);
        }else if(!hint.isEmpty()&&hint["text"].isString()&&positiveAnchor(text,"caption")){
            // A literal supplied after a textual assignment marker can be
            // unquoted. This accepts only exact owner text, never new facts
            // generated from an ASR guess or model paraphrase.
            const auto proposed=hint["text"].toString();
            if(proposed.isEmpty()||!text.endsWith(proposed))return {};
            const auto prefix=text.left(text.size()-proposed.size()).trimmed();
            if(!EditOutcome::any(prefix,{"字幕","文字","第"}))return {};
            const QStringList markers{"改成","改为","换成","变成","写成","写为","替换成","替换为","文字为","字幕是"};
            if(!std::any_of(markers.begin(),markers.end(),[&](const auto&m){return prefix.endsWith(m)||prefix.endsWith(m+"：")||prefix.endsWith(m+":");}))return {};
            a.text=proposed;
        }else return {};
        if(a.text.isEmpty()||a.text.size()>120)return {};
        a.op="caption_text";return a;
    }
    if(m.track!="video"&&!(family=="sound"&&
        ((m.track=="audio"&&EditOutcome::any(text,{"音频片段","音频素材","音轨","音频","音乐","配乐","伴奏","BGM","bgm","音效","效果音","原声轨","原声音轨"})&&
          (!EditOutcome::any(text,{"音乐","配乐","伴奏","BGM","bgm"})||m.musicOnly))||
         (m.track=="voice"&&EditOutcome::any(text,{"配音","旁白"})))))return {};
    if(family=="remove"){
        if(!timeFacts(text).isEmpty()||EditOutcome::any(text,{"秒","毫秒","帧","原声","原音","声音"}))return {};
        a.op="remove";return a;
    }
    if(family=="sound"){
        if(!timeFacts(text).isEmpty()||EditOutcome::any(text,{"秒","毫秒","帧"}))return {}; // no implicit interval mute
        bool relative=EditOutcome::any(text,{"原来的","原来","当前的音量","现在的音量","原有的","减半","降一半","一半"});
        static const QRegularExpression percent(QStringLiteral(R"(([0-9０-９]+(?:[.][0-9０-９]+)?|[零〇一二两三四五六七八九十百]+(?:点[零〇一二三四五六七八九]+)?)[%％])"));
        static const QRegularExpression fraction(QStringLiteral(R"(([0-9零〇一二两三四五六七八九十百]+)分之([0-9零〇一二两三四五六七八九十百]+))"));
        auto it=percent.globalMatch(text),fractions=fraction.globalMatch(text);double gain=-1;
        qsizetype valueAt=-1;bool fractional=false;
        if(it.hasNext()){
            const auto match=it.next();gain=numberValue(asciiDigits(match.captured(1)))/100.;valueAt=match.capturedStart();
            if(it.hasNext()||fractions.hasNext())return {};
        }else if(fractions.hasNext()){
            const auto match=fractions.next();const auto den=numberValue(match.captured(1)),num=numberValue(match.captured(2));
            if(den<=0||num<0||fractions.hasNext())return {};
            gain=num/den;valueAt=match.capturedStart();
            // "百分之" is the usual absolute percentage unit, while a
            // fraction of the previous gain needs a clear relative reference.
            fractional=match.captured(1)!="百"&&match.captured(1)!="一百";
        }
        if(valueAt>=0){
            // Unit-free ratios are independent of the model. Use the
            // nearest explicit operation before the number to distinguish
            // an absolute level from a relative increase/decrease.
            const auto prefix=text.left(valueAt);
            auto last=[&](const QStringList&words){qsizetype end=-1;for(const auto&w:words)end=qMax(end,prefix.lastIndexOf(w));return end;};
            const auto level=last({"调低到","调小到","降低到","降到","降为","降成","调到","调成","设为","改为","变成","调整为","提高到","调高到","增加到","减少到"});
            const auto down=last({"降低","调低","调小","减少","下降","减去","减掉","减","少","降"});
            const auto up=last({"提高","调高","调大","增加","提升","增大"});
            // Compare position + known level suffix, so "降低到" is not
            // accidentally parsed as the inner "降低" decrement.
            const bool levelSuffix=EditOutcome::any(prefix,{"到原来","到当前","到现在","成原来","成当前","为原来"})||
                prefix.endsWith("到")||prefix.endsWith("成")||prefix.endsWith("为");
            const bool levelRequested=level>=0&&(level>=down&&level>=up||levelSuffix);
            if(!levelRequested&&down>=0&&down>=up){gain=1.-gain;relative=true;}
            else if(!levelRequested&&up>=0){gain=1.+gain;relative=true;}
            else if(levelRequested&&fractional&&!relative)return {};
            else if(!levelRequested&&!relative)return {};
        }
        else if(EditOutcome::any(text,{"静音","无声","原音关掉","原声关掉","声音关掉","关掉原声","关掉原音","关掉声音","关了","设为0","调为0"}))gain=0;
        else if(EditOutcome::any(text,{"一半","减半"}))gain=.5;
        else if(!hint.isEmpty()&&hint["gain"].isDouble()&&positiveAnchor(text,"sound")&&
                EditOutcome::any(text,{"一点","一些","稍微"})){
            const double old=row.contains("volume")?row["volume"].toDouble(-1):1.;
            const double candidate=hint["gain"].toDouble(-1);
            const bool lower=EditOutcome::any(text,{"调低","降低","调小","减小","小一点","低一点"});
            const bool higher=EditOutcome::any(text,{"调高","提高","调大","增大","大一点","高一点"});
            if(!std::isfinite(old)||old<0||old>4||lower==higher)return {};
            if(lower&&candidate>=old*.5&&candidate<old&&candidate>0)gain=candidate;
            else if(higher&&candidate>old&&candidate<=qMin(4.,qMax(.5,old*1.5)))gain=candidate;
            else return {};
            relative=false; // candidate is actual constrained absolute gain
        }
        if(!std::isfinite(gain)||gain<0||gain>4)return {};
        a.op="volume";a.gain=gain;a.relativeGain=relative;return a;
    }
    const auto facts=timeFacts(text);
    if(family=="fade"){
        if(facts.isEmpty()&&!hint.isEmpty()&&positiveAnchor(text,"fade")&&
           !EditOutcome::any(text,{"秒","帧","毫秒","ms"})){
            const auto len=row["durationMs"].toInteger(-1);
            const auto cap=qMin<qint64>(1000,len/2);
            const bool fi=text.contains("淡入"),fo=text.contains("淡出");
            const auto oldIn=row["fadeInMs"].toInteger(0),oldOut=row["fadeOutMs"].toInteger(0);
            const auto ni=hint["fade_in_ms"].toInteger(-1),no=hint["fade_out_ms"].toInteger(-1);
            if(cap<=0||(!fi&&!fo)||(fi?(ni<=0||ni>cap):ni!=oldIn)||(fo?(no<=0||no>cap):no!=oldOut))return {};
            a.op="fade";a.fadeIn=fi?ni:-1;a.fadeOut=fo?no:-1;return a;
        }
        if(facts.isEmpty()||facts.size()>2)return {};
        a.op="fade";
        for(const auto&f:facts){
            const auto k=nearestLabel(text,f,{"淡入"},{"淡出"});
            if(k=="first"&&a.fadeIn<0)a.fadeIn=f.ms;
            else if(k=="last"&&a.fadeOut<0)a.fadeOut=f.ms;
            else return {};
        }
        if((text.contains("淡入")&&a.fadeIn<0)||(text.contains("淡出")&&a.fadeOut<0))return {};
        return a;
    }
    if(family=="trim"){
        if(facts.isEmpty()||facts.size()>2)return {};
        const bool keep=EditOutcome::any(text,{"保留","只留","留下"});
        const bool remove=EditOutcome::any(text,{"裁掉","裁去","剪掉","剪去","去掉","拿掉","删除","删掉","删头","删尾","移除"});
        if(keep==remove){
            // A user who specifies final length but no particular edge
            // authorizes a source subrange inside this clip, not a move,
            // extension or change to another track. The planner chooses
            // only that bounded subrange; the host checks it independently.
            if(!keep&&!remove&&facts.size()==1&&!hint.isEmpty()&&
               EditOutcome::any(text,{"缩短到","缩短为","剪成","裁成","压缩到","时长改为","时长调到"})&&
               !EditOutcome::any(text,{"开头","末尾","结尾","前面","后面","入点","出点"})){
                const auto amount=facts.first().ms;
                const auto chosen=hint["in_ms"].toInteger(-1),len=row["durationMs"].toInteger(-1),in=row["inMs"].toInteger(-1);
                if(in<0||len<=0||len>std::numeric_limits<qint32>::max()||in>std::numeric_limits<qint32>::max()||
                   amount<=0||amount>=len||hint["duration_ms"].toInteger(-1)!=amount||chosen<in||
                   chosen-in>len-amount)return {};
                a.op="subrange";a.amount=amount;a.chosenIn=chosen;return a;
            }
            return {};
        }
        qint64 head=-1,tail=-1;
        for(auto f:facts){
            const auto at=nearestLabel(text,f,{"最前面","最前","头部","头上","开头","开场","开始","入点","起点","前面","前","头"},
                {"最末","末尾","尾部","结尾","最后","后面","后","尾"});
            if(at=="first"&&head<0)head=f.ms;
            else if(at=="last"&&tail<0)tail=f.ms;
            else return {};
        }
        if(keep){
            if(facts.size()!=1)return {};
            a.op=head>=0?"keep":"keep_tail";a.amount=head>=0?head:tail;return a;
        }
        if(head>=0&&tail>=0){a.op="trim_edges";a.amount=head;a.tailAmount=tail;return a;}
        a.op=head>=0?"head":"tail";a.amount=head>=0?head:tail;return a;
    }
    return {};
}
Parsed groundProposal(const QString&prompt,const QJsonObject&doc,const QList<ProposalHint>&hints={},
                      const QJsonArray&selected={},const QString&priorTarget={}){
    Parsed r;r.matched=true;
    auto clarification=[&](QString reason){r.actions.clear();r.problem=reason;return r;};
    bool valid=false;auto raw=splitAtoms(prompt,valid);
    if(!valid||raw.isEmpty()||raw.size()>6)return clarification("请明确目标与操作。");
    // Split explicit conjunctions between action clauses outside quoted
    // content. The same target may be carried only along a grounded topic.
    QStringList clauses;
    static const QRegularExpression conjunction(QStringLiteral("并且|然后|并(?=(?:再|把|将|静音|调低|音量|淡入|淡出|保留|删除|剪))"));
    for(auto c:raw){if(c.contains(u'「')||c.contains(u'“')||c.contains(u'"'))clauses.append(c);else clauses+=c.split(conjunction,Qt::SkipEmptyParts);}
    if(clauses.size()>8)return clarification("请分开编辑多个目标。");
    std::optional<ScopeEvidence::Mention> topic;
    QSet<QString> protectedIds,positiveIds;
    QHash<QString,QSet<QString>> effects;
    QHash<QString,QString> literalEvidence;
    bool audioProtected=false,pictureProtected=false,timingProtected=false,inProtected=false,outProtected=false,fadeProtected=false;
    for(auto clause:clauses){
        clause=clause.trimmed();if(clause.isEmpty())continue;
        const auto scope=ScopeEvidence::inspect(clause,true);
        auto families=scope.effects;
        QList<ProposalHint> relevant;
        for(const auto &hint:hints){
            // Exact original evidence may identify a smaller operation span
            // within this clause or encompass it. It never introduces text.
            if((hint.span.contains(clause)||clause.contains(hint.span))&&positiveAnchor(clause,effectFamily(hint.op)))
                relevant.append(hint);
        }
        if((families.isEmpty()||families==QSet<QString>{"timeline"})&&!preservationOnly(clause)&&
           relevant.size()==1&&!explicitConsultation(prompt))families={effectFamily(relevant.first().op)};
        // A following independently actionable clause may refer to the
        // last unambiguous explicit topic. Negative/query text cannot gain
        // authority from this continuation.
        if((families.isEmpty()||families==QSet<QString>{"timeline"})&&scope.mentions.isEmpty()&&topic&&!scope.readOnly&&!preservationOnly(clause)&&
           !EditOutcome::starts(clause,{"不要","别","不用","不必","不","先别","只解释","怎么","如何"})){
            const auto expanded=QStringLiteral("第%1%2%3").arg(topic->ordinal).arg(topic->track=="subtitle"?"条":"个").arg(topic->track=="subtitle"?"字幕":topic->track=="video"?"视频":"音轨")+clause;
            families=EditOutcome::expected(expanded,true);
        }
        // A literal caption replacement may be inferred from existing row +
        // explicit quoted user text, but never create one.
        if(scope.existingCaption&&EditOutcome::any(clause,{"改","写成","换成","变成"})&&
           (clause.contains(u'「')||clause.contains(u'“')||clause.contains(u'"')))families.insert("caption");
        QList<ScopeEvidence::Mention> mentioned;
        for(const auto&m:scope.mentions){
            if(ScopeEvidence::resolve(doc,m).isEmpty())return clarification("请确认实际目标片段。");
            mentioned.append(m);
        }
        if(families.isEmpty()){
            const bool explicitProtect=!mentioned.isEmpty()&&(std::all_of(mentioned.begin(),mentioned.end(),[](const auto&m){return m.protectedTarget;})||
                (EditOutcome::any(clause,{"不要","不用","不必","别","不降低","不改","不静音"})&&
                 !EditOutcome::any(clause,{"但","同时","并且","然后","仍然","只要","只把"})));
            if(!preservationOnly(clause)&&!explicitProtect)return clarification("请明确需保留或修改的范围。");
            const bool otherOnly=mentioned.isEmpty()&&EditOutcome::starts(clause,{"其他","其余","另几个","另外几个"});
            const bool preserveField=EditOutcome::any(clause,{"不变","保持","不动","不要动","别动","保留","不改","原样","别碰"});
            if(!otherOnly&&preserveField&&EditOutcome::any(clause,{"画面","视频画面"}))pictureProtected=true;
            if(!otherOnly&&preserveField&&EditOutcome::any(clause,{"原声","原音","原始音频","声音","音频"}))audioProtected=true;
            if(!otherOnly&&preserveField&&EditOutcome::any(clause,{"淡入","淡出","转场时长"}))fadeProtected=true;
            if(EditOutcome::any(clause,{"时长","长度","持续时间","开始和结束","起止时间"})&&
               EditOutcome::any(clause,{"不变","别变","不动","保持","不改","保留","原样"}))timingProtected=true;
            if(EditOutcome::any(clause,{"入点不变","入点不动","起点保持","开头不动"}))inProtected=true;
            if(EditOutcome::any(clause,{"出点不变","出点不动","尾端保持","结尾不动"}))outProtected=true;
            if(mentioned.size()==1&&!EditOutcome::starts(clause,{"不要","别","不用","不是","不改"})&&
               EditOutcome::any(clause,{"原声","画面","位置","时长"}))topic=mentioned.first();
            else for(const auto&m:mentioned)protectedIds.insert(ScopeEvidence::resolve(doc,m));
            continue;
        }
        if(families.contains("timeline")||families.size()!=1)return clarification("请明确具体操作。");
        if(!hints.isEmpty()&&!positiveAnchor(clause,*families.begin()))return clarification("请确认该操作是否需要执行。");
        ScopeEvidence::Mention m;bool selectedAnchor=false,historyAnchor=false;
        if(mentioned.size()==1)m=mentioned.first();
        else if(mentioned.isEmpty()&&topic)m=*topic;
        else if(mentioned.isEmpty()&&EditOutcome::any(clause,{"选中","当前选区","当前片段"})&&selected.size()==1){
            const auto bound=mentionForId(doc,selected.first().toString());if(!bound)return clarification("请确认选中片段。");
            m=*bound;selectedAnchor=true;
        }else if(mentioned.isEmpty()&&!priorTarget.isEmpty()&&
                 EditOutcome::any(clause,{"刚才","刚刚","上次","它","那条","那段"})){
            const auto bound=mentionForId(doc,priorTarget);if(!bound)return clarification("请确认刚才的目标。");
            m=*bound;historyAnchor=true;
        }else return clarification("请确认具体目标片段。");
        if(m.protectedTarget)return clarification("保护目标不能修改。");
        const auto id=ScopeEvidence::resolve(doc,m);
        if(id.isEmpty())return clarification("请确认实际目标片段。");
        const auto family=*families.begin();
        if(effects[id].contains(family))return clarification("同一片段操作有歧义。");
        if((family=="remove"&&!effects[id].isEmpty())||effects[id].contains("remove"))
            return clarification("删除与其他操作冲突。");
        QJsonObject row,chosen;
        for(auto v:doc["clips"].toArray())if(v.toObject()["id"]==id){row=v.toObject();break;}
        if(m.track=="homogeneous")m.track=row["track"].toString();
        for(const auto &hint:relevant)if(effectFamily(hint.op)==family&&hint.id==id){
            if(!chosen.isEmpty())return clarification("同一操作有多个候选。");chosen=hint.command;
        }
        auto action=groundedEffect(clause,family,m,row,chosen);
        if(!action)return clarification("请确认精确时间或数值。");
        action->selected=selectedAnchor;action->historical=historyAnchor;
        if(audioProtected&&action->op=="volume")return clarification("原声保留要求有冲突。");
        r.actions.append(*action);effects[id].insert(family);positiveIds.insert(id);topic=m;
    }
    if(r.actions.isEmpty()||r.actions.size()>3)return clarification("请明确具体剪辑步骤。");
    if(audioProtected&&std::any_of(r.actions.begin(),r.actions.end(),[](const auto&a){
        return a.op=="volume"||a.op=="head"||a.op=="tail"||a.op.startsWith("keep")||a.op=="remove"||a.op=="trim_edges"||a.op=="subrange";
    }))return clarification("原声保留要求有冲突。");
    if(pictureProtected&&std::any_of(r.actions.begin(),r.actions.end(),[](const auto&a){return a.track=="video"&&a.op!="volume";}))return clarification("画面保留要求有冲突。");
    for(const auto&id:positiveIds)if(protectedIds.contains(id))return clarification("保护目标与修改冲突。");
    for(const auto &a:r.actions){
        const bool trim=a.op=="head"||a.op=="tail"||a.op.startsWith("keep")||a.op=="trim_edges"||a.op=="subrange";
        if(fadeProtected&&(trim||a.op=="remove"||a.op=="fade"))return clarification("淡入淡出保留要求有冲突。");
        if((timingProtected&&(trim||a.op=="remove"))||
           (inProtected&&(a.op=="head"||a.op=="keep_tail"||a.op=="trim_edges"||a.op=="subrange"||a.op=="remove"))||
           (outProtected&&(a.op=="tail"||a.op=="keep"||a.op=="trim_edges"||a.op=="subrange"||a.op=="remove")))
            return clarification("时间范围与保留要求冲突。");
    }
    return r;
}

Parsed parsePrompt(const QString &original) {
    if(original.size()>512)return {};
    auto p=original.trimmed();
    bool wide=false;QChar close;QString compact;
    auto numeric=[](QChar c){return c.isDigit()||QStringLiteral("零〇一二三四五六七八九十百两.点").contains(c);};
    for(qsizetype i=0;i<p.size();++i){
        QChar c=p.at(i);
        if(!close.isNull()){compact+=c;if(c==close)close=QChar();continue;}
        if(c==u'「'||c==u'『'||c==u'“'||c==u'"'){close=c==u'「'?u'」':c==u'『'?u'』':c==u'“'?u'”':u'"';compact+=c;continue;}
        if(c.isSpace()&&c!=u'\n'){
            auto next=i+1;while(next<p.size()&&p.at(next).isSpace()&&p.at(next)!=u'\n')++next;
            if(!compact.isEmpty()&&next<p.size()&&numeric(compact.back())&&numeric(p.at(next)))compact+=u' ';
            i=next-1;continue;
        }
        if(c>=QChar(0xFF10)&&c<=QChar(0xFF19)){c=QChar(ushort(c.unicode()-0xFF10+'0'));wide=true;}
        compact+=c;
    }
    p=compact;
    if(p.endsWith("。"))p.chop(1);
    // Finite full-string forms. No substring matching, generic keyword expansion,
    // quoting/negation stripping, or inference from source text/history.
    const QString digit=QStringLiteral("(第(?:[1-9][0-9]{0,2}|[一二三四五六七八九十]{1,3}))");
    const QString sec=QStringLiteral("([0-9]{1,7}(?:[.][0-9]{1,3})?)");
    auto match=[&](QString pattern){
        pattern.replace("<N>",digit);pattern.replace("<S>",sec);
        return QRegularExpression("^"+pattern+"$").match(p);
    };
    auto n=[&](const QRegularExpressionMatch&m,int i=1){auto s=m.captured(i);return ordinal(s.mid(1));};
    auto simple=[&](Action a,QList<int> keep={}){Parsed r;r.matched=true;r.actions={a};r.protectedOrdinals=keep;return r;};
    QRegularExpressionMatch m;
    if((m=match(QStringLiteral("删除<N>段视频时只剪掉后<S>秒"))).hasMatch())
        return simple({"video","tail",n(m),milliseconds(m.captured(2))});
    if((m=match(QStringLiteral("不要去掉视频的画面[，,]只让<N>段无声"))).hasMatch())
        return simple({"video","volume",n(m),0,0});
    if((m=match(QStringLiteral("把<N>段视频前<S>秒移除"))).hasMatch())
        return simple({"video","head",n(m),milliseconds(m.captured(2))});
    if((m=match(QStringLiteral("<N>段裁成<S>秒[，,]但<N>段不动"))).hasMatch())
        return simple({"video","keep",n(m),milliseconds(m.captured(2))},{n(m,3)});
    if((m=match(QStringLiteral("<N>段视频保留<S>秒[，,]末尾不配乐"))).hasMatch()){
        auto r=simple({"video","keep",n(m),milliseconds(m.captured(2))});r.preserveNoTailMusic=true;return r;
    }
    if((m=match(QStringLiteral("删除<N>段视频\\s*[（(]不是<N>段[）)]"))).hasMatch())
        return simple({"video","remove",n(m)}, {n(m,2)});
    if(wide&&(m=match(QStringLiteral("把<N>个视频静音"))).hasMatch())
        return simple({"video","volume",n(m),0,0});
    if((m=match(QStringLiteral("把<N>个视频音量调到<S>[%％][，,]不是删除"))).hasMatch())
        return simple({"video","volume",n(m),0,m.captured(2).toDouble()/100});
    if((m=match(QStringLiteral("删除<N>段开头([0-9]{1,7})毫秒"))).hasMatch())
        return simple({"video","head",n(m),m.captured(2).toLongLong()});
    if((m=match(QStringLiteral("<N>段静音[，,]<N>段裁成<S>秒[，,](?:其余|其他)不动"))).hasMatch()){
        auto r=simple({"video","volume",n(m),0,0});
        r.actions.append({"video","keep",n(m,2),milliseconds(m.captured(3))});return r;
    }
    if((m=match(QStringLiteral("把<N>条字幕改为「([^「」\\n]{1,120})」[，,]只改文字[，,](?:其余|其他)不动"))).hasMatch())
        return simple({"subtitle","caption_text",n(m),0,0,m.captured(2)});
    if((m=match(QStringLiteral("选中的<N>段视频静音"))).hasMatch()){
        auto r=simple({"video","volume",n(m),0,0});r.selectedRequired=true;return r;
    }
    if((m=match(QStringLiteral("删除名为([^\\n？?「」]{1,50})的镜头"))).hasMatch()){
        if(wide)return {true,QStringLiteral("请确认镜头原名称。")};
        auto r=simple({"video","remove",0});r.exactName=m.captured(1);return r;
    }
    if(match(QStringLiteral("把<N>段视频开始处静音<S>秒")).hasMatch())
        return {true,QStringLiteral("请先分割静音区间。")};
    if(match(QStringLiteral("删除<N>个视频的前([0-9]{1,7})帧")).hasMatch())
        return {true,QStringLiteral("请确认精确毫秒区间。")};
    return composeAtoms(p);
}
// The new bounded compiler accepts only independently current directive
// clauses and complete local protections. Quoted content remains exact.
QString finiteClause(QString phrase){
    phrase=ClauseCertificate::speechHead(phrase);
    static const QRegularExpression direct(QStringLiteral(
        R"(^(?:你|您)?(?:能不能|可不可以|可以不可以|能否|可以|能|是否能)(?=帮我|替我|请你|直接|为我))"));
    phrase.remove(direct);
    static const QRegularExpression politeEnd(QStringLiteral(R"((?:可以吗|行吗|好吗|麻烦了|吧)$)"));
    phrase.remove(politeEnd);
    QChar close;QString result;
    for(qsizetype i=0;i<phrase.size();++i){auto c=phrase.at(i);
        if(!close.isNull()){result+=c;if(c==close)close=QChar();continue;}
        close=ClauseCertificate::quoteEnd(c);
        if(c.isSpace()){
            auto j=i+1;while(j<phrase.size()&&phrase.at(j).isSpace())++j;
            auto numeral=[](QChar n){return n.isDigit()||QStringLiteral("零〇一二两三四五六七八九十百点.").contains(n);};
            if(!result.isEmpty()&&j<phrase.size()&&numeral(result.back())&&numeral(phrase.at(j)))result+=u' ';
            i=j-1;continue;
        }
        if(c>=QChar(0xff10)&&c<=QChar(0xff19))c=QChar(ushort(c.unicode()-0xff10+'0'));
        result+=c;
    }
    return result;
}
bool spanCertifies(const QString&prompt,QString evidence){
    const auto turn=ClauseCertificate::classify(prompt);
    if(!turn.complete||evidence.size()<2)return false;
    // Exact entire live directive. If provider chose a smaller span within
    // a live clause, it must at least be outside any quoted-only substring;
    // full native command equality separately proves target and quantity.
    int occurrences=0;bool live=false;qsizetype start=0;
    while((start=prompt.indexOf(evidence,start))>=0){
        ++occurrences;
        for(const auto &span:turn.spans)if(span.act==ClauseCertificate::Act::EditNow&&
            start>=span.start&&start+evidence.size()<=span.start+span.length){
            const auto masked=ClauseCertificate::masked(prompt,span).mid(start-span.start,evidence.size());
            if(!masked.trimmed().isEmpty())live=true;
        }
        ++start;
    }
    return live&&occurrences==1;
}
Parsed parseCertified(const QString&prompt,const QJsonObject&doc,const QJsonArray&selected,QString&postRead){
    using A=ClauseCertificate::Act;
    const auto certificate=ClauseCertificate::classify(prompt);
    auto fail=[](QString why){Parsed p;p.matched=true;p.problem=why;return p;};
    if(!certificate.complete)return fail("请明确完整操作。");
    QStringList current;QList<A> acts;bool positive=false;
    for(const auto &span:certificate.spans){
        const auto raw=ClauseCertificate::text(prompt,span);
        switch(span.act){
        case A::GlobalHold:return fail("当前要求不修改草稿。");
        case A::Deferred:current.append(QStringLiteral("延后"));acts.append(span.act);continue;
        case A::Unknown:return fail("请明确未核实要求。");
        case A::QueryNow:{
            // A simple post-edit read of duration can be fulfilled from
            // the verified actual row, no source decoding or second write.
            const auto clause=finiteClause(raw);
            if(positive&&postRead.isEmpty()&&QRegularExpression(QStringLiteral(
                R"(^(?:并|再)?(?:告诉我|说一下|告诉|看看)(?:它|这段|那段|修改后|剪完后|现在|当前|最终|实际|剩余)?(?:的)?(?:时长|长度|多长|多少秒|有多长|还剩多少秒)$)")).match(clause).hasMatch()){
                postRead="duration";current.append(QStringLiteral("时长咨询"));acts.append(span.act);continue;
            }
            return fail("请分开当前编辑和咨询。");
        }
        case A::Topic:case A::LocalHold:case A::EditNow:
            current.append(finiteClause(raw));acts.append(span.act);positive|=span.act==A::EditNow;break;
        }
    }
    if(!positive||current.isEmpty())return fail("当前没有编辑要求。");
    auto parsed=composeAtoms(current.join("，"),&doc,selected,acts);
    // Existing anchored finite forms are still admissible only if every
    // original current clause has been accounted for. Do not run the old
    // fuzzy proposal/legacy fallback after a rejected certificate.
    if(!parsed.matched&&acts.size()==1&&acts.first()==A::EditNow)parsed=parsePrompt(current.first());
    if(!parsed.matched||parsed.actions.isEmpty())return fail("请明确实际目标与参数。");
    if(!postRead.isEmpty()&&(parsed.actions.size()!=1||parsed.actions.first().op=="remove"))
        return fail("请明确需查询的片段。");
    return parsed;
}

// A semantic candidate is useful only when the host can reconstruct a
// completely parsed owner utterance. Here the only additional normalization
// is a delimiter-explicit literal: model may identify the literal, but its
// exact bytes, boundary, all subsequent clauses, role and operation are
// independently checked. No permissive keyword fallback or model Guard.
std::optional<QString> exactSemanticText(const QString&prompt){
    const auto cert=ClauseCertificate::classify(prompt);
    if(!cert.complete||cert.spans.size()!=1||cert.spans.first().act!=ClauseCertificate::Act::EditNow)return {};
    const auto raw=ClauseCertificate::text(prompt,cert.spans.first());
    static const QRegularExpression explicitText(QStringLiteral(R"((?:改为|改成|变成|换成|写成|写为|替换为|替换成)[：:]\s*([^「」『』“”"‘’\r\n]{1,120})$)"));
    const auto m=explicitText.match(raw);
    if(!m.hasMatch()||m.captured(1).trimmed()!=m.captured(1))return {};
    // This is only a candidate shape, not evidence of a valid target.
    if(!raw.left(m.capturedStart()).contains("字幕"))return {};
    return m.captured(1);
}
Parsed recoverSemantic(const QString&prompt,const QJsonObject&doc,const QJsonArray&selected,
                       const QJsonObject&candidate,const QJsonArray&evidence){
    const auto literal=exactSemanticText(prompt);if(!literal||!parseHints(prompt,doc,candidate,evidence))return {};
    const auto ops=candidate["commands"].toArray();
    if(ops.size()!=1||evidence.size()!=1||ops.first().toObject()["op"]!="caption_text"||ops.first().toObject()["text"]!=*literal||
        !spanCertifies(prompt,evidence.first().toObject()["user_text"].toString()))return {};
    // Transform only explicit text delimiters; consume ALL target,
    // predicate and value grammar in the pre-existing finite compiler.
    auto canonical=prompt;auto after=canonical.lastIndexOf(*literal);
    if(after<=0||after+literal->size()!=canonical.trimmed().size())return {};
    const auto colon=canonical.lastIndexOf(QRegularExpression(QStringLiteral("[：:]")),after-1);
    if(colon<0||!canonical.mid(colon+1,after-colon-1).trimmed().isEmpty())return {};
    canonical.replace(colon,after+literal->size()-colon,QStringLiteral("「")+*literal+QStringLiteral("」"));
    QString postRead;return parseCertified(canonical,doc,selected,postRead);
}

struct CaptionRange{qsizetype start=-1,length=0;int count=0;};
CaptionRange captionRange(const Action&a,const QJsonObject&row){
    const auto text=row["text"].toString();
    CaptionRange found;
    if(!a.oldLiteral.isEmpty()){
        const auto at=text.indexOf(a.oldLiteral);if(at<0)return found;
        found={at,a.oldLiteral.size(),1};
        if(text.indexOf(a.oldLiteral,at+1)>=0)found.count=2;
        return found;
    }
    QString pattern;int capture=0;
    if(!a.numericField.isEmpty()){
        const auto label=a.numericField=="价格"?QStringLiteral("(?:实际售价|当前售价|售价|现价|原价|价格|金额)"):
            QRegularExpression::escape(a.numericField);
        pattern=label+QStringLiteral(R"(\s*[:：]?\s*([0-9]+(?:\.[0-9]+)?)\s*元)");
        capture=1;
    }else if(!a.replacedNumber.isEmpty()){
        pattern=QStringLiteral("(?<![0-9０-９.])")+QRegularExpression::escape(a.replacedNumber)+
            QStringLiteral("(?![0-9０-９.])")+(a.numberUnit.isEmpty()?QString():QStringLiteral("(?=\\s*元)"));
    }else return found;
    auto matches=QRegularExpression(pattern).globalMatch(text);
    while(matches.hasNext()){
        const auto match=matches.next();
        if(++found.count==1){found.start=match.capturedStart(capture);found.length=match.capturedLength(capture);}
        else break;
    }
    return found;
}
bool partialCaption(const Action&a){return !a.oldLiteral.isEmpty()||!a.replacedNumber.isEmpty()||!a.numericField.isEmpty();}
QString literalCaption(const Action&a,const QJsonObject&row){
    if(!partialCaption(a))return a.text;
    const auto range=captionRange(a,row);if(range.count!=1||range.start<0)return {};
    auto result=row["text"].toString();
    result.replace(range.start,range.length,a.oldLiteral.isEmpty()?a.replacementNumber:a.newLiteral);
    return result;
}
QList<QJsonObject> ordered(const QJsonObject &doc,const QString &track,bool musicOnly=false,const QString&audioRole={}) {
    QList<QJsonObject> rows;QSet<QString> lanes,ids;
    QHash<QString,QString> mediaKinds;
    if(track=="video")for(auto v:doc["assets"].toArray()){auto a=v.toObject();mediaKinds.insert(a["id"].toString(),a["kind"].toString());}
    for(auto v:doc["clips"].toArray()){
        const auto c=v.toObject();if(c["track"]!=track)continue;
        if(musicOnly){const auto role=ScopeEvidence::musicRole(doc,c);require(role>=0,"音轨用途待确认");if(!role)continue;}
        if(!audioRole.isEmpty()){const auto role=ScopeEvidence::independentAudioRole(c,audioRole);require(role>=0,"音轨用途待确认");if(!role)continue;}
        // "第几个视频" versus visual stills/disabled tracks can be ambiguous.
        // This early pilot does not guess whether user counts them.
        if(track=="video"){
            require(mediaKinds.value(c["assetId"].toString())=="video"&&!c["disabled"].toBool(),"请确认视频编号");
        }
        require(!c["id"].toString().isEmpty()&&!ids.contains(c["id"].toString())&&!c["disabled"].toBool(),"片段编号冲突");
        ids.insert(c["id"].toString());lanes.insert(c["videoLane"].toString());rows.append(c);
    }
    require(lanes.size()<=1, "请确认具体轨道");
    std::stable_sort(rows.begin(),rows.end(),[](const auto&a,const auto&b){return a["startMs"].toInteger()<b["startMs"].toInteger();});
    for(qsizetype i=1;i<rows.size();++i){
        require(rows[i]["startMs"].toInteger()>rows[i-1]["startMs"].toInteger(),"片段位置有歧义");
    }
    return rows;
}
void addUnique(QJsonArray &a,const QJsonValue &v){if(!a.contains(v))a.append(v);}
QJsonObject clipFields(const QJsonValue&id,const QJsonObject&fields){return {{"kind","clip_fields"},{"clip_id",id},{"fields",fields}};}
}

bool TypedIntent::enabled(){
#ifdef ANTCUT_TYPED_INTENT_PILOT
    return qEnvironmentVariable("ANTCUT_TYPED_INTENT_ENABLE")==QStringLiteral("1");
#else
    return false;
#endif
}
bool TypedIntent::structuredEnabled(){return enabled()&&qEnvironmentVariable("ANTCUT_STRUCTURED_INTENT_ENABLE")==QStringLiteral("1");}
bool TypedIntent::ownerRouteEnabled(){return finiteAuthorityEnabled()&&OwnerRoute::enabled();}
bool TypedIntent::finiteAuthorityEnabled(){
    return enabled()&&qEnvironmentVariable("ANTCUT_CLAUSE_AUTHORITY_ENABLE")==QStringLiteral("1");
}
TypedIntent::FiniteRoute TypedIntent::finiteRoute(const QString&prompt){
    if(!finiteAuthorityEnabled())return FiniteRoute::Legacy;
    if(ownerRouteEnabled()){
        // The durable execution disposition is authoritative for reads and
        // holds. In particular, do not let a writer-only lexical fallback
        // convert a present consultation to an unbound write proposal.
        if(ClauseCertificate::ownerArbitrationEnabled()){
            const auto t=TurnExecutionContract::inspect(prompt);
            using K=TurnExecutionContract::Kind;
            if(t.kind==K::Read||t.kind==K::SourceRead)return FiniteRoute::ReadOnly;
            if(t.kind==K::Hold)return FiniteRoute::NoWrite;
            if(t.kind==K::Clarify)return FiniteRoute::Clarify;
            if(t.directionalShorten||t.selectedStyleShorten)return FiniteRoute::Edit;
        }
        const auto r=OwnerRoute::inspect(prompt).kind;
        switch(r){
            case OwnerRoute::Kind::Finite:return FiniteRoute::Edit;
            case OwnerRoute::Kind::WholeCandidate:return FiniteRoute::WholeCandidate;
            case OwnerRoute::Kind::Read:return FiniteRoute::ReadOnly;
            case OwnerRoute::Kind::Hold:return FiniteRoute::NoWrite;
            case OwnerRoute::Kind::Clarify:return FiniteRoute::Clarify;
            default:break;
        }
    }
    using A=ClauseCertificate::Act;
    const auto turn=ClauseCertificate::classify(prompt);
    static const QRegularExpression finiteTarget(QStringLiteral(
        R"((?:倒数)?第[0-9０-９零〇一二两三四五六七八九十百]+(?:个|段|条|行|首)|首段|首个|最后一(?:条|段|个|首)|中间(?:的)?(?:视频|音频|片段|字幕)|选中|所选|当前片段|刚才|刚刚|刚改|刚编辑|上次|同一段|那段|这段|那条|现有字幕|已有字幕|名为|名称为|(?:片段)?ID|片段id|画面不|原声不|背景音乐|独立伴奏|配乐|原声音轨|音效轨|音量|静音|淡入|淡出|剪短|缩短|字幕(?:文字)?(?:改|换|替换|写)|(?:旁白|配音|音频|音轨|音效)(?:调|降|减|改|静音|删除))"));
    static const QRegularExpression explicitWhole(QStringLiteral(
        R"((?:全部|所有|整部|整条|整个|整段|整片|全片|整支)(?:素材|原片|视频|成片|时间线|影片|作品|剪辑)|(?:剪|做|制作|整理)(?:出|成|为|一条|一部|一个|一支))"));
    bool positive=false,hold=false,localHold=false,query=false,deferred=false,unknown=false,scoped=false,whole=false;
    if(turn.complete)for(const auto &span:turn.spans){
        const auto clause=ClauseCertificate::masked(prompt,span);
        positive|=span.act==A::EditNow;hold|=span.act==A::GlobalHold;localHold|=span.act==A::LocalHold;
        query|=span.act==A::QueryNow;deferred|=span.act==A::Deferred;unknown|=span.act==A::Unknown;
        if(span.act==A::EditNow||span.act==A::LocalHold||span.act==A::Topic||span.act==A::Unknown)
            scoped|=finiteTarget.match(clause).hasMatch()||ScopeEvidence::inspect(clause,true).scoped;
        whole|=span.act==A::EditNow&&explicitWhole.match(clause).hasMatch();
    }
    if(!turn.complete)return finiteTarget.match(prompt).hasMatch()?FiniteRoute::NoWrite:FiniteRoute::Legacy;
    if(!positive&&query)return FiniteRoute::ReadOnly;
    if(hold&&positive)return FiniteRoute::NoWrite;
    if(!positive&&(hold||localHold||deferred||scoped))return FiniteRoute::NoWrite;
    if(positive&&scoped)return FiniteRoute::Edit;
    if(positive&&query&&!whole)return FiniteRoute::NoWrite;
    if(deferred&&!positive&&!query)return FiniteRoute::NoWrite;
    return FiniteRoute::Legacy;
}

bool TypedIntent::readOnlyRequest(const QString&prompt){return explicitConsultation(prompt);}
bool TypedIntent::readNeedsContent(const QString&prompt){
    if(!explicitConsultation(prompt))return false;
    if(ObservationNeed::strict())return ObservationNeed::hasSource(prompt);
    static const QRegularExpression literal(QStringLiteral(R"re(「[^」]*」|“[^”]*”|"[^"]*"|『[^』]*』)re"));
    auto text=prompt;
    // Keep quoted words when the owner asks whether the source uttered or
    // visually contains them; quoted commands may not become actions.
    const bool source=EditOutcome::any(text,{"原片","原视频","素材","视频","画面","镜头","片段","现场","原声","原音","音频","声音","口播","成片","片子","影像"});
    // Instruction on using existing controls is answerable without opening
    // any media, even when the control is named '画面/原声/识别'.
    static const QRegularExpression howTo(QStringLiteral(
        R"(^(?:请问|请|麻烦|我想知道)?(?:怎么|如何|怎样)(?:在(?:剪辑蚁|这里|应用里|软件里))?(?:使用|设置|操作|调整|添加|删除|裁剪|剪辑|静音|导出|生成|修改|提取|关闭|打开|切换|选中))"));
    if(howTo.match(text.trimmed()).hasMatch()||(ReadEvidence::enabled()&&QRegularExpression(QStringLiteral(
        "^(?:请问|请|麻烦|我想知道)?(?:怎么|如何|怎样)(?:在(?:剪辑蚁|这里|应用里|软件里))?(?:转录|听写|识别)")).match(text.trimmed()).hasMatch()))return false;
    if(ReadEvidence::enabled()&&!ReadEvidence::modes(prompt).isEmpty())return true;
    // Editor captions already have authoritative text; do not transcribe the
    // original recording to answer an explicit caption-track query.
    const bool captionState=text.contains("字幕")&&EditOutcome::any(text,{"时间线","字幕轨","现有","已有","第一行","第1行","第二行","第2行"})&&
        !EditOutcome::any(text,{"字幕之外","画面里","画面上","画面中","屏幕上","原片里","原片中","听到","听见","念的","说话","讲话"});
    if(captionState)return false;
    auto unquoted=text;unquoted.replace(literal,QStringLiteral(" 引文 "));
    static const QRegularExpression deferredRead(QStringLiteral(
        R"(^(?:(?:我|我们)(?:会|打算|准备|计划)?(?:稍后|晚点|以后|回头|明天|下次)|(?:稍后|晚点|以后|回头|明天|下次)(?:我|我们))(?:自己|再|会|打算|准备|想|先)*)"));
    QStringList currentParts;
    for(auto clause:unquoted.split(QRegularExpression(QStringLiteral("[，,。；;！？!?\\n]+")),Qt::SkipEmptyParts)){
        clause=clause.trimmed();
        if(!deferredRead.match(clause).hasMatch())currentParts.append(clause);
    }
    const auto currentRead=currentParts.join("，");
    if(naturalMediaObservation(currentRead)||std::any_of(currentParts.cbegin(),currentParts.cend(),
        [](const QString&part){return naturalMediaObservation(part);}))return true;
    if(!source)return false;
    text=currentRead;
    // These describe the recorded signal or its meaning, not an editable
    // state field. Mere track count, dimensions, duration, gain, source
    // range and caption-editor text remain minimal document queries.
    static const QRegularExpression observedVerb(QStringLiteral(
        R"((?:拍到|拍了|拍的(?:是什么|啥)|拍(?:什么|啥)|录到|看到|听到|看见|听见|出现|说了|说的是|说什么|讲了|讲的是|讲什么|念的是|在讲|在说|在做|内容(?:是什么|是啥|讲|有|怎样|如何)))"));
    static const QRegularExpression semanticObject(QStringLiteral(
        R"((?:哪|哪些|什么|有没有|是否(?:有|存在)?|有无|包含|含有)[^，。；！？;!?\n]{0,18}(?:人物|动作|物体|对象|场景|情节|主题|颜色|台词|语音内容|说话|人声|笑声|噪音|噪声|杂音|音乐内容|对白|画面文字|环境音))"));
    static const QRegularExpression perceptualQuality(QStringLiteral(
        R"((?:清晰|清楚|好看|模糊|抖动|过曝|欠曝|黑屏|冻帧|静默|沉默|噪音|噪声|杂音|失真|爆音|可读|好听|难看|好用来|适合作为|适合当|值得选|精彩|连贯|重复)(?:的?镜头|的?素材|的?画面|的?声音|吗|的是|的是哪|[？?。]?$))"));
    static const QRegularExpression semanticWork(QStringLiteral(
        R"((?:梳理|概括|总结|分析|描述|识别|判断|辨认|比较)[^，。；！？;!?\n]{0,20}(?:画面内容|素材内容|视频内容|原片内容|声音内容|语音内容|真实场景|实际说话|真实台词|色彩|构图|叙事|内容质量|画面质量|音质))"));
    text.replace(literal,QStringLiteral(" 引文 "));
    return observedVerb.match(text).hasMatch()||semanticObject.match(text).hasMatch()||
        perceptualQuality.match(text).hasMatch()||semanticWork.match(text).hasMatch();
}
bool TypedIntent::readNeedsVisualText(const QString &prompt){
    if(!readOnlyRequest(prompt)||!readNeedsContent(prompt))return false;
    if(ObservationNeed::strict())return ReadEvidence::modes(prompt)["visualText"].toBool();
    if(ReadEvidence::enabled()){
        const auto purpose=ReadEvidence::modes(prompt);
        if(!purpose.isEmpty())return purpose["visual"].toBool();
    }
    static const QRegularExpression literal(QStringLiteral(R"re(「[^」]*」|“[^”]*”|"[^"]*"|『[^』]*』)re"));
    static const QRegularExpression visual(QStringLiteral(
        R"(画面|屏幕|镜头|原片|视频|这一帧|那一帧|最后一帧|开头那帧|那一幕|看清|看见|看到|看不清|看得清)"));
    static const QRegularExpression actualText(QStringLiteral(
        R"(文字|字样|字卡|那行字|几行字|那几个字|这几个字|那些字|这些字|那两字|这两字|那两个字|这两个字|哪几个字|哪些字|那串字符|这串字符|那些字符|这些字符|那串数字|这串数字|写(?:着|了|的|的是|上)|有没有写|屏幕.{0,8}字幕|画面.{0,8}字幕|招牌|文字内容)"));
    auto text=prompt;text.replace(literal,QStringLiteral(" 引文 "));
    // A question about the design/colour/location of a sign or glyph is
    // ordinary semantic visual analysis, not a request to transcribe it.
    static const QRegularExpression property(QStringLiteral(
        R"(颜色|色彩|字体|位置|大小|字号|清晰|清楚|可读|模糊|排版|对齐|字体风格|字形|字数|有几个字|有多少字|字符数量)"));
    static const QRegularExpression literalRequest(QStringLiteral(
        R"(写了什么|写了啥|写的啥|写的是啥|写着什么|写着啥|写的是什么[？?。]|文字内容|哪几个字|哪些字|读出文字|文字是什么[？?。]|字幕是什么[？?。]|招牌写)"));
    static const QRegularExpression directChange(QStringLiteral(
        R"((?:把|将)[^，。；！？;!?\n]{0,50}(?:改成|改为|换成|替换成|替换为|删掉|删除|去掉|重写))"));
    if(directChange.match(text).hasMatch())return false;
    return visual.match(text).hasMatch()&&actualText.match(text).hasMatch()&&
        (!property.match(text).hasMatch()||literalRequest.match(text).hasMatch());
}
bool TypedIntent::mightPropose(const QString &prompt){
    if(!structuredEnabled())return false;
    const auto scope=ScopeEvidence::inspect(prompt,true);
    if(EditRequest::exportOnly(prompt)||EditRequest::splitExportCount(prompt)>1)return false;
    // Explicit positive requests whose other clause preserves a field can
    // be classified Advice by the older coarse classifier. Positive scope
    // evidence retains read-only proposal access, not write authority.
    if(scope.explicitNew&&!scope.scoped&&!explicitConsultation(prompt))return false;
    // A current timeline ordinal/property question is meaningful even
    // without an edit verb or a named media noun. Read-only proposals do not
    // grant write authority; real external/metadata routes stay in the host.
    static const QRegularExpression ordinal(QStringLiteral(
        R"((?:倒数)?第[0-9０-９零〇一二两三四五六七八九十百]+(?:个|段|条|行))"));
    if(explicitConsultation(prompt)||ordinal.match(prompt).hasMatch()||
        EditRequest::classify(prompt,true)==EditRequest::Kind::Advice)return true;
    // Initiating a read-only proposal needs no exact local interpretation.
    // Do not confuse the lexical scope classifier with write authorization.
    // Vague editing/creative requests get the same minimal, no-answer view.
    return scope.scoped||scope.action||scope.readOnly||EditRequest::classify(prompt,true)==EditRequest::Kind::Edit||
        EditOutcome::any(prompt,{"剪","裁","修剪","静音","字幕","配乐","画面","原声","原音","镜头","素材","节奏","转场","视频","音量","淡入","淡出",
            "删","移除","保留","选中","片段","开头","末尾","结尾","时长","缩短","加快","放慢","刚才","上一段","前一段","后一段","时间线","这段","那段","帧率","分辨率","画幅","比例","声道","采样率","编码","格式","多少","几秒","音频","音轨"});
}
bool TypedIntent::mightHandle(const QString &prompt){return enabled()&&parsePrompt(prompt).matched;}
bool TypedIntent::needsPriorTarget(const QString &prompt){
    if(!enabled())return false;
    if(finiteAuthorityEnabled()&&finiteRoute(prompt)==FiniteRoute::Edit){
        for(const auto &span:ClauseCertificate::classify(prompt).spans)
            if((span.act==ClauseCertificate::Act::EditNow||span.act==ClauseCertificate::Act::Topic)&&EditOutcome::any(ClauseCertificate::masked(prompt,span),
                {"刚才","刚刚","刚改","刚编辑","上次","它","那段","那条","同一段","同一个","再剪短","再缩短","继续缩短"}))return true;
        return false;
    }
    const auto parsed=parsePrompt(prompt);
    return (parsed.matched&&std::any_of(parsed.actions.begin(),parsed.actions.end(),[](const auto&a){return a.historical;}))||
        (structuredEnabled()&&EditOutcome::any(prompt,{"刚才","刚刚","上次","它","那段","那条","同一段","同一个","再剪短","再缩短","继续缩短"}));
}
bool TypedIntent::explicitEditedReference(const QString&prompt){
    const auto parsed=parsePrompt(prompt);
    return parsed.matched&&parsed.problem.isEmpty()&&
        std::any_of(parsed.actions.begin(),parsed.actions.end(),[](const Action&a){return a.historical;})&&
        EditOutcome::any(prompt,{"刚才改过","刚刚改过","刚才编辑","刚刚编辑","上次编辑","上次改过"});
}
bool TypedIntent::exceedsClipCap(const QJsonObject &doc){return doc["clips"].toArray().size()>512||doc["assets"].toArray().size()>512;}
QString TypedIntent::fingerprint(const QJsonObject &document){return wire(document,true).value("result").toString();}
namespace {
bool referenceReceiptProof(const QJsonObject&job,const QJsonObject&journal,QString &target,QJsonObject &terminal){
    const auto pid=job["projectId"].toString(),turn=job["messageId"].toString();
    const auto commands=job["commands"].toArray(),receipts=journal["verified"].toArray();
    if(pid.isEmpty()||turn.isEmpty()||job["id"].toString().isEmpty()||job["scope"]!=pid||
       job["status"]!="completed"||!job["typedIntentAccepted"].toBool()||commands.isEmpty()||
       receipts.size()!=commands.size()||!journal["legacy_applied"].toArray().isEmpty())return false;
    QJsonObject previous;QSet<QString> steps;
    for(qsizetype i=0;i<commands.size();++i){
        const auto command=commands.at(i).toObject(),receipt=receipts.at(i).toObject();
        const auto id=command["clipId"].toString(),step=command["stepId"].toString();
        const auto before=receipt["before_revision"].toInteger(-1),after=receipt["after_revision"].toInteger(-1);
        if(id.isEmpty()||step.isEmpty()||steps.contains(step)||receipt["project_id"]!=pid||receipt["turn_id"]!=turn||
           receipt["step_id"]!=step||receipt["plan_hash"].toString().size()!=64||
           receipt["before_hash"].toString().size()!=64||receipt["after_hash"].toString().size()!=64||
           before<0||after<=before||after-before!=1||(!target.isEmpty()&&target!=id))return false;
        if(!previous.isEmpty()&&(receipt["plan_hash"]!=previous["plan_hash"]||
           receipt["before_revision"]!=previous["after_revision"]||receipt["before_hash"]!=previous["after_hash"]))return false;
        target=id;previous=receipt;steps.insert(step);
    }
    terminal=previous;return true;
}
QString referenceSource(const QJsonObject&doc,const QJsonObject&row){
    if(row["track"]=="subtitle"&&row["assetId"].toString().isEmpty())return QStringLiteral("text-only");
    const auto aid=row["assetId"].toString();QJsonObject asset;
    if(aid.isEmpty())return {};
    for(auto v:doc["assets"].toArray()){
        const auto a=v.toObject();if(a["id"]!=aid)continue;
        if(!asset.isEmpty())return {};asset=a;
    }
    if(asset.isEmpty())return {};
    const auto signature=analysisFileSignature(asset["path"].toString());
    if(signature.isEmpty()||asset["contentSignature"]!=signature)return {};
    // Whole immutable source record, plus a fresh filesystem identity. Never
    // authorize on a label, duration, ordinal or old model description alone.
    const auto identity=ScopeEvidence::referenceAssetHash(doc,row);
    if(identity.size()!=64)return {};
    return TypedIntent::fingerprint(QJsonObject{{"asset",asset},{"identity",identity},{"signature",signature}});
}
}
QJsonObject TypedIntent::verifiedReferenceAnchor(const QJsonObject&job,const QJsonObject&basis,
                                                  const QJsonObject&journal,const QJsonObject&doc){
    QString target;QJsonObject terminal;
    if(!referenceReceiptProof(job,journal,target,terminal)||doc["id"]!=job["projectId"]||
       basis["acceptedIntent"].toObject()["target_ids"].toArray()!=QJsonArray{target}||
       terminal["after_revision"]!=doc["revision"]||terminal["after_hash"]!=fingerprint(doc))return {};
    const auto row=ScopeEvidence::referenceRow(doc,target);
    const auto hash=fingerprint(row),source=referenceSource(doc,row);
    if(row.isEmpty()||row["disabled"].toBool()||hash.size()!=64||source.isEmpty()||
       !QStringList{"video","audio","voice","subtitle"}.contains(row["track"].toString()))return {};
    return {{"version",2},{"targetId",target},{"track",row["track"]},{"rowHash",hash},{"sourceHash",source},
        {"projectId",doc["id"]},{"revision",doc["revision"]},{"turnId",job["messageId"]},{"jobId",job["id"]},
        {"terminalReceiptHash",fingerprint(terminal)}};
}
QString TypedIntent::resolveVerifiedReferenceAnchor(const QJsonObject&job,const QJsonObject&basis,
                                                      const QJsonObject&journal,const QJsonObject&doc){
    QString target;QJsonObject terminal;
    if(basis["state"]!="verified"||doc["id"]!=job["projectId"]||
       !referenceReceiptProof(job,journal,target,terminal))return {};
    const auto row=ScopeEvidence::referenceRow(doc,target);
    if(row.isEmpty()||row["disabled"].toBool())return {};
    const auto anchor=basis["referenceAnchor"].toObject();
    // Older completed receipts can still prove an exact current snapshot; a
    // version-one caption anchor additionally binds its exact text-only row.
    // Never infer a source-backed historical target from a version-one row.
    if(anchor["version"]==2){
        const auto source=referenceSource(doc,row);
        return anchor["targetId"]==target&&anchor["track"]==row["track"]&&anchor["projectId"]==doc["id"]&&
            anchor["turnId"]==job["messageId"]&&anchor["jobId"]==job["id"]&&
            anchor["revision"]==terminal["after_revision"]&&doc["revision"].toInteger(-1)>=anchor["revision"].toInteger(0)&&
            anchor["terminalReceiptHash"]==fingerprint(terminal)&&anchor["rowHash"].toString().size()==64&&
            anchor["rowHash"]==fingerprint(row)&&!source.isEmpty()&&anchor["sourceHash"]==source?target:QString();
    }
    if(terminal["after_revision"]==doc["revision"]&&terminal["after_hash"]==fingerprint(doc)&&!referenceSource(doc,row).isEmpty())return target;
    if(anchor["version"]==1&&row["track"]=="subtitle"&&referenceSource(doc,row)=="text-only"&&
       anchor["track"]==row["track"]&&anchor["targetId"]==target&&anchor["projectId"]==doc["id"]&&
       anchor["turnId"]==job["messageId"]&&anchor["revision"]==terminal["after_revision"]&&
       doc["revision"].toInteger(-1)>=anchor["revision"].toInteger(0)&&anchor["rowHash"].toString().size()==64&&
       anchor["rowHash"]==fingerprint(row))return target;
    return {};
}
QJsonObject TypedIntent::appliedProposalReference(const QJsonObject&job,const QJsonObject&record,
                                                   const QJsonObject&receipt,const QJsonObject&doc){
    const auto targets=record["candidate"].toObject()["target_ids"].toArray();
    const auto changes=record["changes"].toArray();
    if(job["status"]!="awaiting_confirmation"||record["state"]!="verifying"||targets.size()!=1||changes.size()!=1||
       changes.first().toObject()["clipId"]!=targets.first()||job["typedPendingProposalId"]!=record["id"]||
       record["jobId"]!=job["id"]||job["scope"]!=doc["id"]||job["projectId"]!=doc["id"]||
       record["projectId"]!=doc["id"]||record["binding"].toObject()["turn_id"]!=job["messageId"]||
       receipt["id"]!=record["id"]||receipt["projectId"]!=doc["id"]||receipt["jobId"]!=job["id"]||
       receipt["turnId"]!=job["messageId"]||receipt["candidateDigest"]!=record["candidateDigest"]||
       receipt["reviewedPreviewHash"]!=record["previewHash"]||receipt["sourceProof"]!=record["sourceProof"]||
       receipt["afterRevision"]!=doc["revision"]||receipt["afterHash"]!=fingerprint(doc))return {};
    const auto target=targets.first().toString();const auto row=ScopeEvidence::referenceRow(doc,target);
    const auto hash=fingerprint(row),source=referenceSource(doc,row);
    if(row.isEmpty()||row["disabled"].toBool()||hash.size()!=64||source.isEmpty())return {};
    return {{"version",2},{"receiptKind","confirmed_proposal"},{"targetId",target},{"track",row["track"]},
        {"rowHash",hash},{"sourceHash",source},{"projectId",doc["id"]},{"revision",doc["revision"]},
        {"turnId",job["messageId"]},{"jobId",job["id"]},{"terminalReceiptHash",fingerprint(receipt)}};
}
QString TypedIntent::resolveAppliedProposalReference(const QJsonObject&job,const QJsonObject&record,
                                                      const QJsonObject&receipt,const QJsonObject&doc){
    // Caller must also establish Store's atomic applied marker. Old applied
    // receipts without a reference stamp cannot prove a new target after drift.
    const auto anchor=receipt["referenceAnchor"].toObject();
    const auto changes=record["changes"].toArray();
    if(job["status"]!="completed"||job["stage"]!="proposal_applied"||!job["typedProposalApplied"].toBool()||
       job["scope"]!=doc["id"]||job["projectId"]!=doc["id"]||record["state"]!="applied"||
       record["id"]!=job["typedPendingProposalId"]||record["jobId"]!=job["id"]||
       record["projectId"]!=doc["id"]||record["binding"].toObject()["turn_id"]!=job["messageId"]||
       receipt["id"]!=record["id"]||receipt["projectId"]!=doc["id"]||receipt["jobId"]!=job["id"]||
       receipt["turnId"]!=job["messageId"]||receipt["candidateDigest"]!=record["candidateDigest"]||
       receipt["reviewedPreviewHash"]!=record["previewHash"]||receipt["beforeHash"]!=record["baseHash"]||
       receipt["beforeRevision"]!=record["baseRevision"]||receipt["afterHash"].toString().size()!=64||
       receipt["afterRevision"].toInteger(-1)-receipt["beforeRevision"].toInteger(-1)!=1||
       anchor["version"]!=2||anchor["receiptKind"]!="confirmed_proposal"||changes.size()!=1||
       changes.first().toObject()["clipId"]!=anchor["targetId"])return {};
    auto packed=receipt;packed.remove("referenceAnchor");
    const auto target=anchor["targetId"].toString();const auto row=ScopeEvidence::referenceRow(doc,target);
    const auto source=referenceSource(doc,row);
    if(row.isEmpty()||row["disabled"].toBool()||anchor["track"]!=row["track"]||anchor["projectId"]!=doc["id"]||
       anchor["turnId"]!=job["messageId"]||anchor["jobId"]!=job["id"]||
       anchor["revision"]!=receipt["afterRevision"]||doc["revision"].toInteger(-1)<anchor["revision"].toInteger(0)||
       anchor["terminalReceiptHash"]!=fingerprint(packed)||anchor["rowHash"].toString().size()!=64||
       anchor["rowHash"]!=fingerprint(row)||source.isEmpty()||source!=anchor["sourceHash"])return {};
    if(row["track"]!="subtitle"){
        const auto assetId=row["assetId"].toString();const auto proof=receipt["sourceProof"].toObject()[assetId].toObject();
        if(proof["sha256"].toString().size()!=64)return {};
        // Existing source hash binds the actual record/signature; ensure the
        // full-byte proof from explicit confirmation also named this asset.
        const auto assets=doc["assets"].toArray();const auto idx=indexOfId(assets,assetId);
        if(idx<0||proof["signature"]!=assets.at(idx).toObject()["contentSignature"])return {};
    }
    return target;
}
QString TypedIntent::resolveScopedReference(const QJsonObject&job,const QJsonObject&proof,const QJsonObject&doc){
    const auto steps=job["scopeBoundSteps"].toArray();const auto anchor=job["scopeReferenceAnchor"].toObject();
    if(job["status"]!="completed"||job["scope"]!=doc["id"]||job["projectId"]!=doc["id"]||
       !job["messageId"].isString()||steps.size()!=1||anchor["projectId"]!=doc["id"]||
       anchor["turnId"]!=job["messageId"]||proof["projectId"]!=doc["id"]||
       proof["beforeHash"].toString().size()!=64||proof["afterHash"].toString().size()!=64||
       proof["beforeRevision"].toInteger(-1)<0||proof["afterRevision"].toInteger(-1)-proof["beforeRevision"].toInteger(-1)!=1||
       doc["revision"].toInteger(-1)<proof["afterRevision"].toInteger(0))return {};
    const auto step=steps.first().toObject();
    const auto target=step["command"].toObject()["clipId"].toString();
    if(target.isEmpty()||step["stepId"].toString().isEmpty()||proof["stepId"]!=step["stepId"]||anchor["targetId"]!=target)return {};
    const auto row=ScopeEvidence::referenceRow(doc,target);
    const auto source=referenceSource(doc,row),asset=ScopeEvidence::referenceAssetHash(doc,row);
    if(row.isEmpty()||row["disabled"].toBool()||row["track"]!=anchor["track"]||
       anchor["rowHash"].toString().size()!=64||anchor["rowHash"]!=ScopeEvidence::snapshotHash(row)||
       source.isEmpty()||asset.isEmpty()||anchor["assetHash"]!=asset)return {};
    return target;
}
QJsonObject TypedIntent::request(const QJsonObject &basis,const QJsonObject &intent,const QJsonObject &action){
    return wire({{"document",basis["document"]},{"guard",basis["guard"]},{"intent",intent},{"action",action}});
}
QJsonObject TypedIntent::initialIntent(const QJsonObject&basis){return basis["intent"].toObject();}
QJsonArray TypedIntent::nativeCommands(const QJsonObject &v){QJsonArray a;for(auto s:v["steps"].toArray())a.append(s.toObject()["native_command"]);return a;}
bool TypedIntent::matchesCommands(const QJsonArray &expected,const QJsonArray &actual) {
    if(expected.size()!=actual.size())return false;
    for(qsizetype i=0;i<expected.size();++i){
        if(!actual[i].isObject())return false;
        auto a=actual[i].toObject();const auto b=expected[i].toObject();
        // Legacy helper may omit the explicit false default on a no-ripple removal.
        if(b["type"]=="remove"&&!a.contains("ripple"))a["ripple"]=false;
        if(a!=b)return false;
    }
    return true;
}
QString TypedIntent::reason(const QJsonObject &r){
    const auto e=r["failure"].toString();
    if(e=="stale"||e=="binding") return QStringLiteral("草稿已变，请发新指令。");
    if(e=="unverified_fact")return QStringLiteral("字幕文字待核实。");
    if(e=="uncertain_journal")return QStringLiteral("写入记录待核对。");
    if(e=="protected"||e=="outside_scope"||e=="no_authority")return QStringLiteral("方案超出授权范围。");
    if(e=="invalid_range"||e=="invalid_parameter"||e=="ambiguous_target")return QStringLiteral("请确认片段及时间区间。");
    if(e=="unsupported"||e=="invalid_document"||e=="size")return QStringLiteral("当前片段需精确调整。");
    return QStringLiteral("剪辑方案核验未通过。");
}
QJsonObject TypedIntent::freeze(const QString &prompt,const QJsonObject &doc,const QString &turn,
                                const QJsonArray &selected,qint64 playhead,const QString &priorTarget,bool propose,
                                const QJsonObject &candidate,const QJsonArray&evidence) {
    if(!enabled())return {};
    const auto ownerLocator=OwnerLocator::inspect(prompt);
    bool locatorRefusal=ownerLocator.hasLiteral&&(!ownerLocator.complete||ownerLocator.literals.isEmpty());
    for(const auto&l:ownerLocator.literals)locatorRefusal|=!OwnerLocator::resolveVisible(doc,l).valid();
    if(locatorRefusal)return {{"version",1},{"state","clarify"},{"ownerRouteMode","clarify_only"},{"reason","请确认唯一片段名称。"},
        {"prompt",prompt},{"projectId",doc["id"]},{"revision",doc["revision"]}};
    const auto route=finiteRoute(prompt);
    const bool certified=route==FiniteRoute::Edit||route==FiniteRoute::NoWrite;
    QString postRead;
    auto parsed=route==FiniteRoute::Edit?parseCertified(prompt,doc,selected,postRead):parsePrompt(prompt);
    const bool arbitration=ownerRouteEnabled()&&route!=FiniteRoute::Legacy;
    const bool semanticShape=arbitration&&route==FiniteRoute::Edit&&exactSemanticText(prompt).has_value();
    bool recovered=false;
    if(semanticShape&&!candidate.isEmpty()&&(!parsed.matched||!parsed.problem.isEmpty())){
        auto r=recoverSemantic(prompt,doc,selected,candidate,evidence);
        if(r.matched&&r.problem.isEmpty()&&!r.actions.isEmpty()){parsed=r;recovered=true;}
    }
    const bool boundedSnapshot=!exceedsClipCap(doc)&&prompt.size()<=4096&&
        !doc["id"].toString().isEmpty()&&doc["revision"].isDouble()&&!turn.isEmpty()&&
        QJsonDocument(doc).toJson(QJsonDocument::Compact).size()<=2*1024*1024;
    auto interpretation=[&](bool query,QString why){
        QJsonObject b{{"version",1},{"state","clarify"},{"ownerRouteMode",query?"query_only":"clarify_only"},
            {"prompt",prompt},{"projectId",doc["id"]},{"revision",doc["revision"]},{"finiteAuthorityVersion",1},{"reason",why}};
        if(propose&&structuredEnabled()&&boundedSnapshot){
            const auto hash=fingerprint(doc);
            if(hash.size()==64){
                b["state"]="proposal_unbound";b["binding"]=QJsonObject{{"project_id",doc["id"]},{"revision",doc["revision"]},{"turn_id",turn}};
                b["snapshotHash"]=hash;b["document"]=doc;b["selected"]=selected;b["playheadMs"]=playhead;
            }
        }
        return b;
    };
    if(arbitration&&(route==FiniteRoute::ReadOnly||route==FiniteRoute::WholeCandidate||route==FiniteRoute::Clarify)){
        const bool query=route==FiniteRoute::ReadOnly;
        // A typed model proposal never obtains the read-source gate. All
        // actual-source questions must already have been bound through
        // ReadEvidence scope before entering this fallback.
        if(query&&ObservationNeed::hasSource(prompt))return interpretation(false,"实际素材证据未获核对，请明确观察范围。");
        return interpretation(query,query?"当前仅提供答复。":QStringLiteral("当前写入范围尚未独立核实。"));
    }
    if(route==FiniteRoute::NoWrite){
        const auto clauses=ClauseCertificate::classify(prompt);
        const bool blocked=!clauses.complete||std::any_of(clauses.spans.begin(),clauses.spans.end(),
            [](const auto&s){return s.act==ClauseCertificate::Act::EditNow||s.act==ClauseCertificate::Act::Unknown;});
        return {{"version",1},{"state",blocked?"clarify":"finite_no_write"},{"prompt",prompt},{"projectId",doc["id"]},
            {"revision",doc["revision"]},{"finiteAuthorityVersion",1},{"reason",blocked?"当前操作未能核实，未修改。":"本轮未修改草稿。"}};
    }
    const bool proposed=propose&&structuredEnabled()&&(certified||mightPropose(prompt));
    auto stop=[&](QString why){
        if(arbitration&&route==FiniteRoute::Edit){
            auto b=interpretation(false,why);
            // A failed actual proof (including conflicts or wrong role)
            // never gets another model-derived attempt. Permit the candidate
            // only to describe a delimiter-explicit owner literal.
            if(semanticShape&&candidate.isEmpty()&&b["state"]=="proposal_unbound")b["ownerRouteMode"]="semantic_only";
            return b;
        }
        QJsonObject b{{"version",1},{"state","clarify"},{"prompt",prompt},
            {"projectId",doc["id"]},{"revision",doc["revision"]},{"reason",why}};
        if(certified)b["finiteAuthorityVersion"]=1;
        if(proposed&&boundedSnapshot&&!certified){
            // Read-only proposal authorization is separate from write
            // authorization. Opaque/unrecognized requests still get model
            // interpretation, but no candidate can supply its own Guard.
            const auto binding=QJsonObject{{"project_id",doc["id"]},{"revision",doc["revision"]},{"turn_id",turn}};
            const auto hash=fingerprint(doc);
            if(hash.size()==64){
                b["state"]="proposal_unbound";b["binding"]=binding;b["snapshotHash"]=hash;
                b["document"]=doc;b["selected"]=selected;b["playheadMs"]=playhead;b["priorTarget"]=priorTarget;
            }
        }
        return b;
    };
    if(proposed&&explicitConsultation(prompt))return stop("当前仅提供答复。");
    if(!parsed.matched&&proposed&&!certified){
        if(!boundedSnapshot)return stop("草稿过大，请精确编辑。");
        parsed=groundProposal(prompt,doc,{},selected,priorTarget);
    }
    // Only after an independent actual model proposal exists: use exact source
    // evidence as interpretation hints. A second bounded host derivation may
    // establish a known target/effect/range; no external authority is imported.
    if(proposed&&!certified&&!candidate.isEmpty()&&(!parsed.matched||!parsed.problem.isEmpty())&&!parsed.problem.contains("冲突")&&boundedSnapshot){
        const auto hints=parseHints(prompt,doc,candidate,evidence);
        if(hints)parsed=groundProposal(prompt,doc,*hints,selected,priorTarget);
    }
    if(!parsed.matched)return (proposed||certified)?stop("请明确剪辑意图。"):QJsonObject{};
    if(!parsed.problem.isEmpty())return stop(parsed.problem);
    if((certified&&!boundedSnapshot)||exceedsClipCap(doc)||QJsonDocument(doc).toJson(QJsonDocument::Compact).size()>2*1024*1024)return stop("草稿过大，请精确编辑。");
    try {
        if(parsed.preserveNoTailMusic){
            for(auto v:doc["clips"].toArray()){
                const auto row=v.toObject();
                require(row["track"]!="audio"||row["disabled"].toBool(),"已有音轨，请确认保留范围");
            }
        }
        const auto binding=QJsonObject{{"project_id",doc["id"]},{"revision",doc["revision"]},{"turn_id",turn}};
        QJsonArray targets,assets,lanes,ops,conditions,commands,protectedIds;
        QJsonObject protectedFields,evidence;
        auto bindTarget=[&](const Action&a,const QString&exactName){
            if(!a.stableId.isEmpty()){
                const auto row=ScopeEvidence::referenceRow(doc,a.stableId);
                require(!row.isEmpty()&&!row["disabled"].toBool()&&row["track"]==a.track&&
                    (!a.musicOnly||ScopeEvidence::musicRole(doc,row)==1)&&
                    (a.audioRole.isEmpty()||ScopeEvidence::independentAudioRole(row,a.audioRole)==1),
                    "指定对象待核实");
                return row;
            }
            // A receipt-backed historical ID is stronger than a new ordinal,
            // and may coexist with multiple lanes. Still require the same
            // explicit media kind where the owner names one.
            if(a.historical&&a.n==0){
                const auto row=ScopeEvidence::referenceRow(doc,priorTarget);
                require(!row.isEmpty()&&!row["disabled"].toBool()&&
                    (a.historyTrackUnspecified||row["track"]==a.track)&&
                    (!a.musicOnly||ScopeEvidence::musicRole(doc,row)==1)&&
                    (a.audioRole.isEmpty()||ScopeEvidence::independentAudioRole(row,a.audioRole)==1),"请确认刚才的目标");
                return row;
            }
            if(a.selectedOnly){
                require(selected.size()==1,"请选择一个片段");
                const auto row=ScopeEvidence::referenceRow(doc,selected.first().toString());
                require(!row.isEmpty()&&row["track"]==a.track&&!row["disabled"].toBool()&&
                    (!a.musicOnly||ScopeEvidence::musicRole(doc,row)==1)&&
                    (a.audioRole.isEmpty()||ScopeEvidence::independentAudioRole(row,a.audioRole)==1),"所选片段类型不符");
                return row;
            }
            if(a.uniqueCaption){
                require(partialCaption(a),"请明确现有字幕");
                QJsonObject result;int matches=0;
                for(auto v:doc["clips"].toArray()){
                    const auto row=v.toObject();if(row["track"]!="subtitle")continue;
                    const auto count=captionRange(a,row).count;
                    if(count>0){matches+=count;result=row;}
                    if(matches>1)break;
                }
                require(matches==1&&!result.value("disabled").toBool()&&ScopeEvidence::referenceRow(doc,result.value("id").toString())==result,
                    "请确认唯一字幕文字");
                return result;
            }
            if(!exactName.isEmpty()){
                const auto role=a.musicOnly?QStringLiteral("music"):!a.audioRole.isEmpty()?a.audioRole:a.track;
                const auto resolved=OwnerLocator::resolveVisible(doc,{0,0,OwnerLocator::Kind::ExplicitName,exactName,role,false});
                require(resolved.valid(),"请确认唯一片段名称");return resolved.row;
            }
            const auto rows=ordered(doc,a.track,a.musicOnly,a.audioRole);
            QJsonObject c;
            if(a.middle){
                require(rows.size()>0&&rows.size()%2==1,"请确认中间的片段");
                c=rows[rows.size()/2];
            }else if(a.historical){
                require(!priorTarget.isEmpty(),"请确认刚才的目标");
                QList<QJsonObject> refs;
                for(const auto &row:rows)if(row["id"]==priorTarget)refs.append(row);
                require(refs.size()==1,"请确认刚才的目标");
                if(a.n>0){
                    require(a.n<=rows.size(),"序号与刚才目标不一致");
                    const auto i=a.reverseOrdinal?rows.size()-a.n:a.n-1;
                    require(rows[i]["id"]==priorTarget,"序号与刚才目标不一致");
                }
                c=refs.first();
            }else if(a.musicOnly&&a.n==0){
                require(rows.size()==1,"请确认具体配乐");c=rows.first();
            }else{
                require(a.n>=1&&a.n<=rows.size(),"请确认目标片段");
                c=rows[a.reverseOrdinal?rows.size()-a.n:a.n-1];
            }
            require(ScopeEvidence::referenceRow(doc,c["id"].toString())==c&&!c.isEmpty(),"片段编号冲突");
            return c;
        };
        QSet<QString> preservedPictures;
        for(const auto &a:parsed.picturePreserved)preservedPictures.insert(bindTarget(a,{}).value("id").toString());
        auto trimOp=[](const QString&op){return QStringList{"head","tail","keep","keep_tail","keep_head_half","keep_tail_half","trim_edges","subrange"}.contains(op);};
        QHash<QString,QSet<QString>> protections;
        for(const auto &constraint:parsed.targetProtections){
            const auto row=bindTarget(constraint.target,{});
            if(constraint.target.selected)require(selected==QJsonArray{row["id"]},"保护选区待核实");
            protections[row["id"].toString()].insert(constraint.family);
        }
        QHash<QString,QSet<QString>> authorizedFields,seenOps;
        QList<QPair<Action,QJsonObject>> resolved;
        for(auto a:parsed.actions){
            const auto c=bindTarget(a,parsed.exactName);const auto id=c["id"].toString();
            if(a.historical&&a.historyTrackUnspecified){
                // For an unnamed reference, do not silently reinterpret a
                // visual or textual operation as one on a different lane.
                const auto actualTrack=c["track"].toString();
                require(actualTrack=="video"||(a.op=="volume"&&(actualTrack=="audio"||actualTrack=="voice")),"请明确刚才对象的操作");
                a.track=actualTrack;
            }
            const auto family=trimOp(a.op)?QStringLiteral("trim"):a.op;
            const auto protectedKinds=protections.value(id);
            require(!protectedKinds.contains("all")&&
                !(family=="remove"&&!protectedKinds.isEmpty())&&
                !(protectedKinds.contains("sound")&&(family=="volume"||family=="trim"))&&
                !(protectedKinds.contains("picture")&&(family=="trim"||family=="fade"))&&
                !(protectedKinds.contains("timing")&&family=="trim")&&
                !(protectedKinds.contains("fade")&&(family=="fade"||family=="trim"))&&
                !(protectedKinds.contains("caption")&&family=="caption_text")&&
                !(protectedKinds.contains("in")&&family=="trim"&&a.op!="tail"&&a.op!="keep"&&a.op!="keep_head_half")&&
                !(protectedKinds.contains("out")&&family=="trim"&&a.op!="head"&&a.op!="keep_tail"&&a.op!="keep_tail_half"),
                "同一目标保护条件有冲突");
            require(!seenOps[id].contains(family)&&(!seenOps[id].contains("remove"))&&
                (family!="remove"||seenOps[id].isEmpty()),"同一片段的操作有歧义");
            if(!seenOps[id].isEmpty())require(propose,"同一片段的操作有歧义");
            // Cross-dependent trim/fade with unspecified edge values must
            // not choose intermediate defaults on the original snapshot.
            if((family=="fade"&&seenOps[id].contains("trim"))||(family=="trim"&&seenOps[id].contains("fade")))
                require(false,"请分开确认修剪与淡入淡出");
            seenOps[id].insert(family);
            auto &keys=authorizedFields[id];
            if(family=="trim")keys.unite({"inMs","durationMs","speed","sourceDurationMs","fadeInMs","fadeOutMs","audioFadeInMs","audioFadeOutMs"});
            else if(family=="volume")keys.unite({"volume","audioDetached"});
            else if(family=="fade")keys.unite({"fadeInMs","fadeOutMs"});
            else if(family=="caption_text")keys.unite({"text","autoReadingMs"});
            resolved.append({a,c});
        }
        for(const auto &pair:resolved){
            const auto &a=pair.first;auto c=pair.second;
            const auto id=c["id"].toString();
            require(!preservedPictures.contains(id)||a.op=="volume","画面保留要求有冲突");
            require(!c["disabled"].toBool(),"请确认停用片段");
            require(!parsed.preserveMusic||ScopeEvidence::musicRole(doc,c)==0,"配乐保留要求有冲突");
            require(!parsed.preserveOriginalAudio||a.track=="video"||c["separatedFrom"].toString().isEmpty(),"原声保留要求有冲突");
            if(parsed.selectedRequired||a.selected)require(selected==QJsonArray{id},"选区与序号不一致");
            for(auto protectedOrdinal:parsed.protectedOrdinals){
                const auto videos=ordered(doc,"video");
                require(protectedOrdinal>=1&&protectedOrdinal<=videos.size()&&videos[protectedOrdinal-1]["id"]!=id,"保护目标与编辑冲突");
            }
            addUnique(targets,id);const auto asset=c["assetId"].toString();if(!asset.isEmpty())addUnique(assets,asset);
            addUnique(lanes,QJsonObject{{"track",a.track},{"lane",c["videoLane"].toString()}});
            auto op=a.op;QJsonObject spec{{"clip_id",id}},fields;
            const bool isTrim=trimOp(op);
            QJsonArray preserveKeys;
            for(auto it=c.begin();it!=c.end();++it){
                const auto k=it.key();
                if(op=="remove"||k=="id"||authorizedFields.value(id).contains(k))continue;
                preserveKeys.append(k);
            }
            if(isTrim){
                const auto len=c["durationMs"].toInteger(-1),in=c["inMs"].toInteger(-1);
                // The supported Rust trim contract interprets these as the
                // same 1x timeline and source range; non-1x stays unsupported.
                constexpr qint64 maxNativeMs=std::numeric_limits<qint32>::max();
                require(len>0&&len<=maxNativeMs&&in>=0&&in<=maxNativeMs,"片段时间需核实");
                auto amount=a.amount;
                if(op=="keep_head_half"||op=="keep_tail_half"){
                    require(len%2==0,"请确认半段精确时长");
                    amount=len/2;op=op=="keep_head_half"?"keep":"keep_tail";
                }
                require(amount>0&&amount<=len,"时间超出片段");
                const auto shift=op=="subrange"?a.chosenIn-in:op=="head"||op=="trim_edges"?amount:op=="keep_tail"?len-amount:0;
                require(shift>=0&&shift<=maxNativeMs-in,"片段时间超出范围");
                if(op=="subrange")require(shift<=len-amount,"候选范围超出原片");
                const auto nextIn=in+shift;
                if(op=="trim_edges")require(a.tailAmount>0&&a.tailAmount<len-amount,"修剪范围超出片段");
                const auto nextLen=op=="keep"||op=="keep_tail"||op=="subrange"?amount:
                    op=="trim_edges"?len-amount-a.tailAmount:len-amount;
                require(nextLen>0,"保留片段不能为空");
                op="trim";spec["in_ms"]=nextIn;spec["duration_ms"]=nextLen;fields={{"inMs",nextIn},{"durationMs",nextLen}};
            }else if(op=="fade"){
                auto currentFade=[&](const QString&key){
                    const auto val=c.value(key);
                    if(val.isUndefined()||val.isNull())return qint64(0);
                    const auto n=val.toInteger(-1);require(n>=0&&n<=std::numeric_limits<qint32>::max(),"淡入淡出时长需核实");return n;
                };
                const auto oldIn=currentFade("fadeInMs"),oldOut=currentFade("fadeOutMs");
                const auto fi=a.fadeIn<0?oldIn:a.fadeIn,fo=a.fadeOut<0?oldOut:a.fadeOut;
                const auto len=c["durationMs"].toInteger(-1);
                require(len>0&&len<=std::numeric_limits<qint32>::max()&&fi>=0&&fo>=0&&fi+fo<=len,"淡入淡出超出片段");
                spec["fade_in_ms"]=fi;spec["fade_out_ms"]=fo;
                fields={{"fadeInMs",fi},{"fadeOutMs",fo},
                        {"audioFadeInMs",c.contains("audioFadeInMs")?c.value("audioFadeInMs"):QJsonValue(oldIn)},
                        {"audioFadeOutMs",c.contains("audioFadeOutMs")?c.value("audioFadeOutMs"):QJsonValue(oldOut)}};
            }else if(op=="volume"){
                double gain=a.gain;
                if(a.relativeGain){
                    const auto currentGain=c.value("volume").isUndefined()?1.:c.value("volume").toDouble(-1);
                    require(std::isfinite(currentGain)&&currentGain>=0&&currentGain<=4,"原音量需核实");
                    gain*=currentGain;
                }
                require(std::isfinite(gain)&&gain>=0&&gain<=4,"音量超出范围");
                // Canonicalise computed relative ratios so mathematically
                // identical proposal values do not differ at binary ulps.
                if(a.relativeGain)gain=std::round(gain*1e9)/1e9;
                spec["gain"]=gain;fields={{"volume",gain}};
            }else if(op=="caption_text"){
                const auto literal=literalCaption(a,c);
                require(literal.trimmed()==literal&&!literal.isEmpty()&&literal.toUtf8().size()<=16384&&!literal.contains(QChar(0)),"字幕文字待核实");
                spec["text"]=literal;fields={{"text",literal},{"startMs",c["startMs"]},{"durationMs",c["durationMs"]}};
                evidence[id]=QJsonObject{{"exact_text",literal},{"provenance",QJsonObject{{"origin","user_supplied"}}}};
            }else if(op=="remove"){conditions.append(QJsonObject{{"kind","clip_absent"},{"clip_id",id}});}
            else return stop("操作尚不支持。");
            spec["op"]=op;commands.append(spec);addUnique(ops,op);
            if(!fields.isEmpty())conditions.append(clipFields(id,fields));
            if(!preserveKeys.isEmpty())protectedFields[id]=preserveKeys;
        }
        for(auto v:doc["clips"].toArray()){const auto c=v.toObject();if(!targets.contains(c["id"]))protectedIds.append(c["id"]);}
        QJsonObject sourceSignatures;
        for(auto value:assets){
            const auto media=doc["assets"].toArray();
            const auto index=indexOfId(media,value.toString());
            require(index>=0,"素材无法核实");
            const auto a=media[index].toObject();
            const auto actual=analysisFileSignature(a["path"].toString());
            require(!actual.isEmpty()&&a["contentSignature"].toString()==actual,"原片需核实，请重新关联");
            sourceSignatures[value.toString()]=actual;
        }
        QJsonObject guard{{"schema_version",1},{"binding",binding},{"snapshot_hash",fingerprint(doc)},
            {"authorized_kind","edit"},{"selected_ids",selected},{"playhead_ms",playhead},{"allowed_clips",targets},
            {"allowed_assets",assets},{"allowed_lanes",lanes},{"allowed_ops",ops},
            {"preserve",QJsonObject{{"clips",protectedIds},{"fields",protectedFields},{"project_fields",QJsonArray{"name","width","height","fps","markers","workRange","exportSegments"}},
                                    {"lanes",QJsonArray{}},{"source_spans",QJsonArray{}}}},
            {"required_conditions",conditions},{"caption_evidence",evidence},{"allow_proven_noop",true},{"export",QJsonValue::Null}};
        QJsonObject intent{{"schema_version",1},{"binding",binding},{"kind","edit"},{"objective",prompt},{"target_ids",targets},
            {"commands",commands},{"postconditions",conditions},{"export_ticket_id",QJsonValue::Null},{"clarification",QJsonValue::Null}};
        QJsonObject basis{{"version",1},{"state","bound"},{"prompt",prompt},{"projectId",doc["id"]},
            {"revision",doc["revision"]},{"document",doc},{"guard",guard},{"intent",intent},{"sourceSignatures",sourceSignatures}};
        if(certified){
            basis["finiteAuthorityVersion"]=1;
            if(recovered)basis["ownerRouteSemanticRecovered"]=true;
            if(!postRead.isEmpty())basis["finitePostRead"]=postRead;
        }
        const auto preflight=request(basis,intent,{{"kind","validate"}});
        if(!preflight["ok"].toBool())return stop(reason(preflight));
        if(propose&&structuredEnabled()){
            basis["state"]="proposal";basis["proposalMode"]=true;
            if(!priorTarget.isEmpty()&&targets.contains(priorTarget)&&
               std::any_of(parsed.actions.begin(),parsed.actions.end(),[](const auto&a){return a.historical;}))
                basis["priorTarget"]=priorTarget;
        }
        return basis;
    } catch(const std::exception&e){return stop(QString::fromUtf8(e.what()));}
}

// The following methods operate only on a job whose immutable basis was
// created by Studio::send before any worker response. They never trust a
// planner-supplied scope, snapshot, receipt, project or native command list.
#include "studio.h"
#include "priorreference.h"
#include "editplan.h"
#include "core/edits.h"
#include "core/store.h"

namespace {
bool typedSourcesCurrent(const QJsonObject&basis,const QJsonObject&document){
    const auto expected=basis["sourceSignatures"].toObject();
    const auto assets=document["assets"].toArray();
    for(auto it=expected.begin();it!=expected.end();++it){
        const auto index=indexOfId(assets,it.key());
        if(index<0)return false;
        const auto a=assets[index].toObject();
        const auto actual=analysisFileSignature(a["path"].toString());
        if(actual.isEmpty()||actual!=it.value().toString()||a["contentSignature"]!=it.value())return false;
    }
    return true;
}
}

// A separate scratch-plan authority. It is never passed to the automated
// write executor; confirmation revalidates the original frozen plan.
QJsonObject TypedIntent::prepareProposalPreview(const QJsonObject &basis,const QJsonObject &candidate,const QJsonArray &proof){
    const auto fail=[](QString reason){return QJsonObject{{"ok",false},{"reason",reason}};};
    try{
        require(basis["finiteAuthorityVersion"].toInt()==0,"候选权限不足，未修改");
        const auto prompt=basis["prompt"].toString();const auto doc=basis["document"].toObject();
        const auto binding=basis["binding"].toObject();
        require(!explicitConsultation(prompt)&&!doc.isEmpty()&&binding["project_id"]==doc["id"]&&
            binding["revision"]==doc["revision"]&&candidate["binding"]==binding&&candidate["objective"]==prompt,
            "当前仅咨询或草稿已变");
        const auto request=ScopeEvidence::inspect(prompt,true);
        require(!request.readOnly||request.action,"当前没有草稿修改要求");
        const auto hints=parseHints(prompt,doc,candidate,proof);
        require(bool(hints),"候选对象或原句待核对");
        const auto parsed=parsePrompt(prompt);
        require(!parsed.matched,"明确对象或参数未能核实");
        const auto explicitIds=ScopeEvidence::targets(doc,request,false),explicitProtected=ScopeEvidence::targets(doc,request,true);
        for(const auto&m:request.mentions)require(!ScopeEvidence::resolve(doc,m).isEmpty(),"片段编号无法核对");
        QSet<QString> requestedIds;
        for(auto v:candidate["target_ids"].toArray())requestedIds.insert(v.toString());
        for(const auto &id:requestedIds){
            require(!explicitProtected.contains(id)&&(explicitIds.isEmpty()||explicitIds.contains(id)),"候选超出明确片段范围");
        }
        if(EditOutcome::any(prompt,{"选中","所选","选区","当前片段","当前选择"})){
            const auto selected=basis["selected"].toArray();
            if(!selected.isEmpty())for(const auto&id:requestedIds)require(selected.contains(id),"候选不在当前选区");
        }
        if(EditOutcome::any(prompt,{"刚才","刚刚","上次","它","那段","那条"})&&!basis["priorTarget"].toString().isEmpty()&&explicitIds.isEmpty())
            for(const auto&id:requestedIds)require(id==basis["priorTarget"].toString(),"候选不是已核对的上轮对象");
        // Independently known preservation always holds, even for a scratch
        // preview. Unknown substantive interpretation remains user-reviewable.
        bool preserveAudio=false,preservePicture=false,preserveTime=false,preserveFade=false;
        QSet<QString> globallyForbidden;QHash<QString,QSet<QString>> forbiddenById;
        bool valid=false;const auto clauses=splitAtoms(prompt,valid);require(valid,"用户原句格式待确认");
        for(const auto &clause:clauses){
            const bool negative=EditOutcome::any(clause,{"不要","不用","不必","别","禁止","不降低","不调","不删","不剪","不静音"});
            const auto actualEffects=EditOutcome::expected(clause,true);
            if(negative&&actualEffects.isEmpty()&&!EditOutcome::any(clause,{"但","同时","并且","然后","仍然","只要","只把"})){
                QSet<QString> negatedOps;
                if(EditOutcome::any(clause,{"删除","删掉","移除","去掉整个","删"}))negatedOps.insert("remove");
                if(EditOutcome::any(clause,{"静音","无声","音量","原声","原音","声音","降低","调低"}))negatedOps.insert("volume");
                if(EditOutcome::any(clause,{"剪掉","裁掉","修剪","缩短","剪裁","不剪"}))negatedOps.insert("trim");
                if(EditOutcome::any(clause,{"淡入","淡出"}))negatedOps.insert("fade");
                if(EditOutcome::any(clause,{"字幕","文字"})&&EditOutcome::any(clause,{"改","换","替换"}))negatedOps.insert("caption_text");
                const auto local=ScopeEvidence::inspect(clause,true);
                if(local.mentions.isEmpty())globallyForbidden.unite(negatedOps);
                else for(const auto&m:local.mentions){
                    const auto id=ScopeEvidence::resolve(doc,m);require(!id.isEmpty(),"保护片段待核对");
                    forbiddenById[id].unite(negatedOps);
                }
            }
            const bool protects=EditOutcome::any(clause,{"不变","保持","不动","不要动","别动","保留","不改","原样","别碰","不调整","不删除"});
            if(!protects||!actualEffects.isEmpty())continue;
            if(EditOutcome::starts(clause,{"其他","其余","另外","另几个"}))continue; // every non-target is preserved below
            preserveAudio|=EditOutcome::any(clause,{"原声","原音","声音","原始音频","音频"});
            preservePicture|=EditOutcome::any(clause,{"画面","视频画面"});
            preserveTime|=EditOutcome::any(clause,{"时长","长度","持续时间","起止时间","开始和结束","入点","出点"});
            preserveFade|=EditOutcome::any(clause,{"淡入","淡出","转场时长"});
        }
        const auto clips=doc["clips"].toArray(),sourceAssets=doc["assets"].toArray();
        QJsonArray targets,assets,lanes,ops,conditions,protectedIds;
        QJsonObject protectedFields,captionEvidence;
        QHash<QString,QSet<QString>> allowedFields,seen;
        QHash<QString,QStringList> opLabels;
        for(const auto &hint:*hints){
            const auto id=hint.id,op=hint.op;
            const auto family=effectFamily(op);
            require(!globallyForbidden.contains(op)&&!forbiddenById.value(id).contains(op),"候选违反原话禁止操作");
            require(request.effects.isEmpty()||request.effects.contains("timeline")||request.effects.contains(family)||
                positiveAnchor(hint.span,family),"候选操作与原要求不一致");
            const auto index=indexOfId(clips,id);require(index>=0,"目标片段不存在");
            const auto row=clips.at(index).toObject();const auto track=row["track"].toString();
            require(!row["disabled"].toBool(),"目标片段不可用");
            require(!seen[id].contains(op)&&!seen[id].contains("remove")&&(op!="remove"||seen[id].isEmpty()),"候选重复或冲突");
            require(!(op=="trim"&&seen[id].contains("fade"))&&!(op=="fade"&&seen[id].contains("trim")),"请分开确认修剪与淡入淡出");
            seen[id].insert(op);opLabels[id].append(op);
            const bool range=op=="trim"||op=="remove";
            require(!parsed.preserveMusic||ScopeEvidence::musicRole(doc,row)==0,"候选违反配乐保留要求");
            require(!(preserveAudio&&(range||op=="volume"))&&!(preservePicture&&track=="video"&&op!="volume")&&
                !(preserveTime&&range)&&!(preserveFade&&(range||op=="fade")),"候选违反原话保护条件");
            addUnique(targets,id);const auto assetId=row["assetId"].toString();
            if(!assetId.isEmpty())addUnique(assets,assetId);
            addUnique(lanes,QJsonObject{{"track",track},{"lane",row["videoLane"].toString()}});addUnique(ops,op);
            const auto c=hint.command;auto &fields=allowedFields[id];QJsonObject wanted;
            // Check any independently derivable raw interval/value, even
            // when other natural-language terms prevented auto authorization.
            const auto mention=mentionForId(doc,id);
            const auto atom=mention?groundedEffect(hint.span,family,*mention,row,c):std::optional<Action>{};
            if(op=="trim"){
                const auto in=row["inMs"].toInteger(-1),len=row["durationMs"].toInteger(-1),ni=c["in_ms"].toInteger(-1),nl=c["duration_ms"].toInteger(-1);
                require(track=="video"&&in>=0&&in<=std::numeric_limits<qint32>::max()&&len>0&&len<=std::numeric_limits<qint32>::max()&&
                    ni>=in&&nl>0&&nl<=len&&ni-in<=len-nl,"候选修剪超出原片区间");
                if(atom){
                    auto amount=atom->amount;auto ai=in,al=len;
                    if(atom->op=="head"){ai+=amount;al-=amount;}
                    else if(atom->op=="tail")al-=amount;
                    else if(atom->op=="keep")al=amount;
                    else if(atom->op=="keep_tail"){ai+=len-amount;al=amount;}
                    else if(atom->op=="trim_edges"){ai+=amount;al-=amount+atom->tailAmount;}
                    else if(atom->op=="subrange"){ai=atom->chosenIn;al=amount;}
                    require(ni==ai&&nl==al,"候选时间与原话数字不符");
                }
                wanted={{"inMs",ni},{"durationMs",nl}};
                fields.unite({"inMs","durationMs","speed","sourceDurationMs","fadeInMs","fadeOutMs","audioFadeInMs","audioFadeOutMs"});
            }else if(op=="remove"){
                require(track=="video"||track=="audio"||track=="subtitle"||track=="voice","候选删除对象不可用");
                conditions.append(QJsonObject{{"kind","clip_absent"},{"clip_id",id}});
            }else if(op=="volume"){
                const auto gain=c["gain"].toDouble(-1);require(c["gain"].isDouble()&&std::isfinite(gain)&&gain>=0&&gain<=4,"候选音量无效");
                // Even an unbound preview must not mute or increase when
                // the clear user intent is a modest reduction (or vice versa).
                if(EditOutcome::any(hint.span,{"一点","一些","稍微"})){
                    const auto old=row["volume"].toDouble(1.);
                    const bool lower=EditOutcome::any(hint.span,{"调低","降低","调小","减小","小一点","低一点"});
                    const bool higher=EditOutcome::any(hint.span,{"调高","提高","调大","增大","大一点","高一点"});
                    if(lower&&!higher)require(gain>0&&gain<old&&gain>=old*.5,"候选不符合轻微降低要求");
                    if(higher&&!lower)require(gain>old&&gain<=qMin(4.,qMax(.5,old*1.5)),"候选不符合提高要求");
                }
                if(atom){
                    auto expected=atom->gain;
                    if(atom->relativeGain)expected=std::round(expected*row["volume"].toDouble(1.)*1e9)/1e9;
                    require(std::abs(expected-gain)<1e-9,"候选音量与原话不符");
                }
                wanted={{"volume",gain}};fields.unite({"volume","audioDetached"});
            }else if(op=="fade"){
                const auto fi=c["fade_in_ms"].toInteger(-1),fo=c["fade_out_ms"].toInteger(-1),len=row["durationMs"].toInteger(-1);
                require(track=="video"&&fi>=0&&fo>=0&&fi<=len&&fo<=len-fi,"候选淡入淡出超出片段");
                const auto oi=row["fadeInMs"].toInteger(0),oo=row["fadeOutMs"].toInteger(0);
                if(atom)require(fi==(atom->fadeIn<0?oi:atom->fadeIn)&&fo==(atom->fadeOut<0?oo:atom->fadeOut),"候选转场时长与原话不符");
                wanted={{"fadeInMs",fi},{"fadeOutMs",fo},{"audioFadeInMs",row.contains("audioFadeInMs")?row.value("audioFadeInMs"):QJsonValue(oi)},
                    {"audioFadeOutMs",row.contains("audioFadeOutMs")?row.value("audioFadeOutMs"):QJsonValue(oo)}};
                fields.unite({"fadeInMs","fadeOutMs"});
            }else if(op=="caption_text"){
                const auto literal=c["text"].toString();
                require(track=="subtitle"&&atom&&atom->op=="caption_text"&&atom->text==literal&&hint.span.contains(literal),
                    "字幕文字缺少确切用户原句");
                wanted={{"text",literal},{"startMs",row["startMs"]},{"durationMs",row["durationMs"]}};
                captionEvidence[id]=QJsonObject{{"exact_text",literal},{"provenance",QJsonObject{{"origin","user_supplied"}}}};
                fields.unite({"text","autoReadingMs"});
            }else return fail("候选操作尚不支持");
            if(!wanted.isEmpty())conditions.append(clipFields(id,wanted));
        }
        for(auto v:clips){
            const auto row=v.toObject();const auto id=row["id"].toString();
            if(!targets.contains(id)){protectedIds.append(id);continue;}
            if(seen[id].contains("remove"))continue;
            QJsonArray keys;for(auto it=row.begin();it!=row.end();++it)
                if(it.key()!="id"&&!allowedFields[id].contains(it.key()))keys.append(it.key());
            if(!keys.isEmpty())protectedFields[id]=keys;
        }
        const QJsonObject guard{{"schema_version",1},{"binding",binding},{"snapshot_hash",fingerprint(doc)},
            {"authorized_kind","edit"},{"selected_ids",basis["selected"]},{"playhead_ms",basis["playheadMs"]},
            {"allowed_clips",targets},{"allowed_assets",assets},{"allowed_lanes",lanes},{"allowed_ops",ops},
            {"preserve",QJsonObject{{"clips",protectedIds},{"fields",protectedFields},{"project_fields",QJsonArray{"name","width","height","fps","markers","workRange","exportSegments"}},
                {"lanes",QJsonArray{}},{"source_spans",QJsonArray{}}}},
            {"required_conditions",conditions},{"caption_evidence",captionEvidence},{"allow_proven_noop",false},{"export",QJsonValue::Null}};
        const auto checked=TypedIntent::request(QJsonObject{{"document",doc},{"guard",guard}},candidate,{{"kind","validate"}});
        require(checked["ok"].toBool(),TypedIntent::reason(checked));
        const auto validation=checked["result"].toObject();const auto native=TypedIntent::nativeCommands(validation);
        require(validation["disposition"]=="proposed"&&!native.isEmpty(),"候选没有实际差异");
        const auto prepared=EditPlan::prepare(doc,native,QString(),false,basis["playheadMs"].toInteger(),false,false);
        require(prepared==native,"候选超出原生受支持范围");
        auto staged=doc;const auto steps=validation["steps"].toArray();
        for(qsizetype i=0;i<native.size();++i){
            const auto cmd=native.at(i).toObject();const auto type=cmd["type"].toString();
            auto label=Edit::applyTimelineAction(staged,type,cmd);
            if(label.isEmpty())Edit::apply(staged,type,cmd);else Edit::updateFrameRate(staged);
            staged["revision"]=staged["revision"].toInteger()+1;
            require(fingerprint(staged)==steps.at(i).toObject()["after_hash"].toString(),"候选原生影子与Rust不一致");
        }
        require(!Edit::diff(doc,staged).isEmpty()&&fingerprint(staged)==validation["final_hash"],"候选实际差异待核对");
        // All material visible in the isolated before/after preview is bound
        // by later actual full-byte hashing off the UI thread.
        QJsonObject descriptors;QSet<QString> referenced;
        for(auto v:clips){const auto id=v.toObject()["assetId"].toString();if(!id.isEmpty())referenced.insert(id);}
        qint64 bytes=0;constexpr qint64 maxBytes=2LL*1024*1024*1024;
        for(const auto &id:referenced){
            const auto index=indexOfId(sourceAssets,id);require(index>=0,"候选素材无法核对");
            const auto asset=sourceAssets.at(index).toObject();const auto path=asset["path"].toString();
            const QFileInfo file(path);const auto sig=analysisFileSignature(path);
            require(file.isReadable()&&!sig.isEmpty()&&file.size()>=0&&file.size()<=maxBytes-bytes&&
                (!asset["contentSignature"].isString()||asset["contentSignature"].toString().isEmpty()||asset["contentSignature"]==sig),"素材已变或过大");
            bytes+=file.size();descriptors[id]=QJsonObject{{"path",path},{"signature",sig}};
        }
        QJsonArray changes;const auto after=staged["clips"].toArray();
        for(const auto &target:targets){
            const auto id=target.toString();const auto bi=indexOfId(clips,id),ai=indexOfId(after,id);
            const auto b=clips.at(bi).toObject(),a=ai<0?QJsonObject{}:after.at(ai).toObject();
            if(b==a)continue;
            QStringList labels;
            for(const auto&op:opLabels.value(id))labels.append(op=="trim"?"裁剪片段":op=="remove"?"删除片段":op=="volume"?"调整音量":op=="fade"?"淡入淡出":"修改字幕");
            QJsonObject change{{"clipId",id},{"track",b["track"]},{"operation",opLabels.value(id).join("+")},{"label",labels.join(" · ")}};
            // Presentation only: the original frozen project owns the name
            // and lane ordinal. Never treat a label as a command reference.
            const auto assetIndex=indexOfId(sourceAssets,b["assetId"].toString());
            QString displayName;
            if(assetIndex>=0){
                const auto source=sourceAssets.at(assetIndex).toObject();
                displayName=source["name"].toString().trimmed();
                if(displayName.isEmpty())displayName=QFileInfo(source["path"].toString()).fileName();
                if(displayName.contains('/')||displayName.contains('\\'))displayName=displayName.section(QRegularExpression("[/\\\\]"),-1);
            }else if(b["track"]=="subtitle"){
                displayName=b["text"].toString().simplified().left(96);
            }
            if(!displayName.isEmpty())change["displayName"]=displayName.left(512);
            const auto laneKey=[](const QJsonObject&row){
                return row["track"].toString()+"/"+row["videoLane"].toString()+"/"+row["audioLane"].toString()+"/"+row["textLane"].toString();
            };
            const auto lane=laneKey(b);
            const auto start=b["startMs"].toInteger(-1);
            int ordinal=1,ties=0;
            for(const auto &v:clips){const auto row=v.toObject();if(laneKey(row)!=lane)continue;
                const auto at=row["startMs"].toInteger(-1);
                if(at<start)++ordinal;else if(at==start)++ties;
            }
            if(start>=0&&ties==1)change["trackOrdinal"]=ordinal;

            for(auto key:{"StartMs","DurationMs","InMs","Text","Volume","FadeInMs","FadeOutMs"}){
                auto field=QString(key);field[0]=field.at(0).toLower();
                change[QString("before")+key]=b.contains(field)?b.value(field):QJsonValue::Null;
                change[QString("after")+key]=a.contains(field)?a.value(field):QJsonValue::Null;
            }
            changes.append(change);
        }
        require(!changes.isEmpty(),"候选没有实际差异");
        return {{"ok",true},{"document",staged},{"nativeCommands",native},{"planHash",validation["plan_hash"]},
            {"candidateDigest",fingerprint(candidate)},{"previewHash",fingerprint(staged)},{"sourceDescriptors",descriptors},
            {"changes",changes},{"durationBeforeMs",Edit::filmEnd(doc)},{"durationAfterMs",Edit::filmEnd(staged)}};
    }catch(const std::exception&e){return fail(QString::fromUtf8(e.what()));}
}

QJsonObject Studio::typedBasis(const QJsonObject &j) const {
    const auto key=j["typedIntentKey"].toString();
    if(key.isEmpty())return {};
    const auto b=db.get("typedIntentBases",key);
    if(b["version"]!=1||b["projectId"]!=j["projectId"]||b["prompt"]!=j["prompt"]||
        key!=j["messageId"].toString()||j["scope"]!=j["projectId"]||j["manager"].toBool()||j["batch"].toBool())return {};
    return b;
}
QJsonObject Studio::typedAcceptedRequest(const QJsonObject &job, const QJsonObject &basis,
                                            const QJsonObject &intent, const QJsonObject &action) {
    // No timer creation, logs or per-user telemetry in normal operation.
    std::optional<QElapsedTimer> clock;
    if (TypedIntentSession::benchmarkTimingEnabled()) { clock.emplace(); clock->start(); }
    auto measured=[&](QJsonObject result,bool cached){
        if (clock) TypedIntentSession::noteTiming(cached,clock->nsecsElapsed());
        return result;
    };
    const auto id=job["id"].toString();
    if (!TypedIntentSession::eligible(job,basis,intent)) {
        typedPlanSessions.remove(id);
        if (!TypedIntentSession::enabled()) typedPlanSessions.clear();
        return measured(TypedIntent::request(basis,intent,action),false);
    }
    auto compiled=typedPlanSessions.value(id);
    if (!compiled || !compiled->matches(job,basis,intent)) {
        // One cache at a time. Eviction is harmless: a later exact validated
        // plan is reconstructed from durable basis/receipts, never from a
        // provider response or a previously claimed success.
        compiled.reset();
        typedPlanSessions.clear();
        compiled=TypedIntentSession::Compiled::create(job,basis,intent);
        if (compiled) typedPlanSessions.insert(id,compiled);
    } else TypedIntentSession::noteReuse();
    if (compiled) {
        const auto reply=compiled->request(action);
        if (!reply.isEmpty()) return measured(reply,true);
    }
    // Failure/unavailable of an optional cache is not a plan repair or
    // fallback to generative operations. The old complete v1 verifier is
    // the only fallback and still sees exact actual state/receipt evidence.
    typedPlanSessions.remove(id);
    TypedIntentSession::noteUnavailable();
    return measured(TypedIntent::request(basis,intent,action),false);
}
QJsonObject Studio::typedJournal(const QJsonObject &j) const {
    QJsonArray verified,legacy;
    const auto job=j["id"].toString(),pid=j["projectId"].toString();
    for(auto v:j["commands"].toArray()){
        const auto sid=v.toObject()["stepId"].toString();
        const auto step=job+"/"+sid;
        const auto proof=db.get("typedIntentReceipts",step);
        const bool marked=db.applied(step)&&db.applied("delta/"+pid+"/"+step);
        if(!proof.isEmpty()&&marked)verified.append(proof);
        else if(!proof.isEmpty()||db.applied(step)||db.applied("delta/"+pid+"/"+step))legacy.append(sid);
    }
    return {{"verified",verified},{"legacy_applied",legacy},{"artifact",QJsonValue::Null}};
}
QJsonObject Studio::typedPlannerContract(const QJsonObject &j)const{
    const auto b=typedBasis(j);const auto spec=TypedIntent::initialIntent(b);
    // Both bound and unbound request initiation present the same schema.
    // Do not leak whether local authority has already been established.
    if(b["state"]=="proposal"||b["state"]=="proposal_unbound"){
        const auto binding=b["state"]=="proposal"?spec["binding"]:b["binding"];
        const auto snapshot=b["state"]=="proposal"?b["guard"].toObject().value("snapshot_hash"):b["snapshotHash"];
        if(!binding.isObject()||snapshot.toString().size()!=64)return {};
        QJsonObject contract{{"version",1},{"mode","propose"},
            {"binding",binding},{"snapshotHash",snapshot},
            {"operations",QJsonArray{
                QJsonObject{{"op","trim"},{"fields",QJsonArray{"clip_id","in_ms","duration_ms"}},{"timeDomain","source offset ms; timeline duration ms; currently 1x"}},
                QJsonObject{{"op","remove"},{"fields",QJsonArray{"clip_id"}},{"note","whole clip; no ripple"}},
                QJsonObject{{"op","volume"},{"fields",QJsonArray{"clip_id","gain"}},{"note","linear gain 0..4"}},
                QJsonObject{{"op","fade"},{"fields",QJsonArray{"clip_id","fade_in_ms","fade_out_ms"}},{"note","visual fade; ms; original sound unchanged"}},
                QJsonObject{{"op","caption_text"},{"fields",QJsonArray{"clip_id","text"}},{"note","existing literal caption; preserve exact timing and other fields"}}
            }},
            {"responseContract",QStringLiteral("commands empty; intentSpec v1 with exact binding, kind edit, clarify or query, objective original user text, target_ids, commands, postconditions, export_ticket_id null, clarification null or string; intentEvidence array per operation clip_id,op,user_text copied exact relevant user span. No completion or scope claims.")}};
        const auto ownerMode=b["ownerRouteMode"].toString();
        if(ownerMode=="query_only"||ownerMode=="clarify_only"){
            contract["ownerRouteMode"]=ownerMode;
            contract["operations"]=QJsonArray{};
            contract["responseContract"]="commands empty; intentSpec v1 exact binding and objective original user text; kind query or clarify only; target_ids, commands, postconditions and intentEvidence empty; export_ticket_id null; clarification null or string. No writing, preview or completion claims.";
        }
        if(ownerMode=="semantic_only"){
            contract["ownerRouteMode"]=ownerMode;
            contract["operations"]=QJsonArray{QJsonObject{{"op","caption_text"},{"fields",QJsonArray{"clip_id","text"}},{"note","candidate only: full exact owner-supplied literal after explicit delimiter, existing row only; preserve all other fields"}}};
        }
        const auto prior=b["priorTarget"].toString();
        if(!prior.isEmpty())contract["verifiedReferenceTargetId"]=prior;
        return contract;
    }
    // Exact legacy pilot's answer contract is intentionally not used by the
    // independent mode above. Preserve this separately gated older route.
    const auto checked=TypedIntent::request(b,spec,{{"kind","validate"}});
    if(!checked["ok"].toBool())return {};
    return {{"version",1},{"intentSpec",spec},{"nativeCommands",TypedIntent::nativeCommands(checked["result"].toObject())}};
}
bool Studio::prepareTypedPlan(QJsonObject job) {
    const auto id=job["id"].toString();
    if(!job.contains("typedIntentKey"))return false;
    const auto basis=typedBasis(job);
    if(!TypedIntent::enabled()||basis.isEmpty()){
        failJob(id,"此剪辑方案需重新发起。");return true;
    }
    if(!PriorReference::basisCurrent(db,basis)){
        completeDialogue(job,QStringLiteral("上轮修改记录已变化，请重新指定片段。"),true);return true;
    }
    if(!job["guides"].toArray().isEmpty()||!job["handling"].toArray().isEmpty()){
        failJob(id,"请重新发起具体指令。");return true;
    }
    if(basis["state"]=="finite_no_write"){
        job["typedReadOnlyAnswer"]=true;job["adviceOnly"]=true;job["requiresTimelineEdit"]=false;
        job["wantsExport"]=false;job["autoName"]=false;job["sourceStudy"]=false;
        completeDialogue(job,basis["reason"].toString("本轮未修改草稿。"),false);return true;
    }
    const bool unbound=basis["state"]=="proposal_unbound";
    const bool proposal=basis["state"]=="proposal"||unbound;
    if(basis["state"]!="bound"&&!proposal){
        if(basis["ownerRouteMode"].isString()){completeDialogue(job,basis["reason"].toString("请确认目标片段。"),true);return true;}
        failJob(id,basis["reason"].toString("请确认目标片段。"));return true;
    }
    if(proposal&&(!TypedIntent::structuredEnabled()||connectionConfig(job["connectionId"].toString())["kind"]!="api")){
        failJob(id,"请重新发起具体指令。");return true;
    }
    const auto doc=db.get("documents",job["projectId"].toString());
    if(unbound){
        // No write authority, no source analysis, no fallback to generic
        // guessed writes. The same project snapshot must still be current.
        if(basis["snapshotHash"]!=TypedIntent::fingerprint(doc)||
           basis["projectId"]!=doc["id"]||basis["revision"]!=doc["revision"]){
            failJob(id,"草稿已变，请发新指令。");return true;
        }
        if(typedPlannerContract(job).isEmpty()){failJob(id,"无法核对素材方案。");return true;}
        return false;
    }
    if(!typedSourcesCurrent(basis,doc)){failJob(id,"原片需核实，请重新关联。");return true;}
    const auto spec=TypedIntent::initialIntent(basis);
    const auto j=typedJournal(job);
    const auto next=TypedIntent::request(basis,spec,{{"kind","next"},{"actual",doc},{"journal",j},{"cancelled",false}});
    if(!next["ok"].toBool()){
        failJob(id,TypedIntent::reason(next));return true;
    }
    const auto state=next["result"].toObject()["kind"].toString();
    if(state!="apply"&&state!="already_satisfied"){
        failJob(id,"剪辑回执待核对。");return true;
    }
    const auto contract=typedPlannerContract(job);
    if(contract.isEmpty()){failJob(id,"剪辑方案核验未通过。");return true;}
    // Already-satisfied fact can be proven locally without model tokens.
    if(proposal&&state=="already_satisfied"){
        auto exact=basis;exact["state"]="bound";db.put("typedIntentBases",job["typedIntentKey"].toString(),exact);
        job["typedProviderProposal"]=false;
        const auto checked=TypedIntent::request(exact,spec,{{"kind","validate"}});
        acceptTypedPlan(job,{{"commands",TypedIntent::nativeCommands(checked["result"].toObject())},{"intentSpec",spec}},false);
        return true;
    }
    if(proposal)return false;
    // No remote request for an already-satisfied objective or local mode.
    const auto connection=connectionConfig(job["connectionId"].toString());
    if(state=="already_satisfied"||connection["kind"]!="api"||basis["finiteAuthorityVersion"]==1){
        job["typedProviderProposal"]=false;
        acceptTypedPlan(job,{{"commands",contract["nativeCommands"]},{"intentSpec",spec}},false);
        return true;
    }
    return false; // use the existing provider launch exactly once
}
void Studio::acceptTypedPlan(QJsonObject job,const QJsonObject &reply,bool guiding){
    const auto id=job["id"].toString();
    try{
        require(TypedIntent::enabled(),"当前未启用方案核验");
        auto basis=typedBasis(job);
        require(PriorReference::basisCurrent(db,basis),"上轮修改记录已变化，请重新指定片段。");
        const bool unbound=basis["state"]=="proposal_unbound";
        const bool proposal=basis["state"]=="proposal"||unbound;
        require(!basis.isEmpty()&&(basis["state"]=="bound"||proposal)&&!guiding&&job["stage"]=="plan"&&
            job["guides"].toArray().isEmpty()&&job["handling"].toArray().isEmpty(),"请重新发起具体指令");
        require(reply.value("commands").isArray()&&reply["managerLookups"].toArray().isEmpty(),"模型未给出可核验方案");
        if(unbound){
            require(TypedIntent::structuredEnabled()&&job["typedProviderProposal"].toBool()&&
                reply.value("typedRawCommands").isArray()&&reply["typedRawCommands"].toArray().isEmpty()&&
                reply["commands"].toArray().isEmpty()&&reply.value("intentSpec").isObject()&&reply.value("intentEvidence").isArray(),
                "模型提案必须是结构化方案");
            const auto candidate=reply["intentSpec"].toObject();const auto actual=db.get("documents",job["projectId"].toString());
            require(candidate["binding"]==basis["binding"]&&candidate["objective"]==basis["prompt"]&&
                basis["snapshotHash"]==TypedIntent::fingerprint(actual),"草稿已变，请发新指令。");
            // No candidate-supplied scope or authorization. If the host has
            // not independently established permissions, no write can occur.
            static const QSet<QString> keys{"schema_version","binding","kind","objective","target_ids","commands","postconditions","export_ticket_id","clarification"};
            QSet<QString> seen;for(auto it=candidate.begin();it!=candidate.end();++it)seen.insert(it.key());
            require(seen==keys&&candidate["schema_version"]==1&&candidate["target_ids"].isArray()&&
                candidate["commands"].isArray()&&candidate["postconditions"].isArray()&&candidate["export_ticket_id"].isNull(),
                "模型提案格式不一致");
            const auto ownerMode=basis["ownerRouteMode"].toString();
            if(ownerMode=="query_only"||ownerMode=="clarify_only")
                require(candidate["kind"]=="query"||candidate["kind"]=="clarify","当前只允许咨询或澄清，未修改");
            if(candidate["kind"]=="query"){
                const auto answer=reply["reply"].toString().trimmed().left(2000);
                require(!answer.isEmpty()&&
                    !EditOutcome::any(answer,{"已经删除","已删除","已修改草稿","已导出","剪辑已完成","已保存修改"})&&candidate["clarification"].isNull()&&
                    candidate["commands"].toArray().isEmpty()&&candidate["target_ids"].toArray().isEmpty()&&
                    candidate["postconditions"].toArray().isEmpty()&&reply["intentEvidence"].toArray().isEmpty(),"当前请求未获只读答复权限");
                const auto owner=basis["prompt"].toString();
                const bool clearReadOnly=ownerMode=="query_only"||(ownerMode.isEmpty()&&canCompleteReadOnlyAnswer(owner));
                if(ownerMode=="clarify_only"||ownerMode=="semantic_only"){
                    completeDialogue(job,basis["reason"].toString("请确认实际剪辑目标。"),true);return;
                }
                job["typedProposalOnly"]=true;job["typedReadOnlyAnswer"]=clearReadOnly;job["adviceOnly"]=true;
                job["requiresTimelineEdit"]=false;job["wantsExport"]=false;job["reply"]=answer+QStringLiteral("\n草稿未修改。");
                if(!clearReadOnly){
                    // A model may answer a question or explain a blocked
                    // task, but text alone never completes an owner edit.
                    job["outcomeNotVerified"]=true;job["outcomePartial"]=false;
                    basis.remove("document");basis.remove("selected");basis.remove("priorTarget");basis["state"]="proposal_only";
                    db.put("typedIntentBases",job["typedIntentKey"].toString(),basis);
                    updateJob(job);failJob(id,job["reply"].toString());return;
                }
                completeDialogue(job,job["reply"].toString(),false);return;
            }
            if(candidate["kind"]=="clarify"){
                const auto question=candidate["clarification"].toString().simplified().left(80);
                require(!question.isEmpty()&&candidate["commands"].toArray().isEmpty()&&candidate["target_ids"].toArray().isEmpty()&&
                    candidate["postconditions"].toArray().isEmpty()&&reply["intentEvidence"].toArray().isEmpty(),"澄清提案包含操作");
                job["typedProposalOnly"]=true;job["outcomeNotVerified"]=true;job["outcomePartial"]=false;
                completeDialogue(job,question,true);return;
            }
            require(candidate["kind"]=="edit"&&candidate["clarification"].isNull()&&
                !candidate["commands"].toArray().isEmpty(),"模型未给出剪辑候选");
            const auto hints=parseHints(basis["prompt"].toString(),actual,candidate,reply["intentEvidence"].toArray());
            require(bool(hints),"模型候选缺少有效原句、对象或参数");
            auto rebound=TypedIntent::freeze(basis["prompt"].toString(),basis["document"].toObject(),
                job["messageId"].toString(),basis["selected"].toArray(),basis["playheadMs"].toInteger(),
                basis["priorTarget"].toString(),true,candidate,reply["intentEvidence"].toArray());
            if(basis.value("requiresTypedPriorProof").toBool()){
                rebound["requiresTypedPriorProof"]=true;rebound["typedPriorProof"]=basis.value("typedPriorProof");
            }
            if(rebound["state"]=="proposal"){
                if(ownerMode=="semantic_only")require(rebound["ownerRouteSemanticRecovered"].toBool(),"模型理解尚未获得实际授权");
                require(rebound["guard"].toObject()["snapshot_hash"]==basis["snapshotHash"],"候选与初始草稿不一致");
                db.put("typedIntentBases",job["typedIntentKey"].toString(),rebound);
                job["typedEvidenceRebound"]=true;
                updateJob(job);acceptTypedPlan(job,reply,false);return;
            }
            // A separate preview authority may stage a bounded candidate
            // even when automatic language grounding is insufficient. It
            // cannot edit the original until a real user confirmation.
            if(!ownerMode.isEmpty()){completeDialogue(job,basis["reason"].toString("当前范围待确认。"),true);return;}
            if(offerTypedProposalPreview(job,basis,candidate,reply["intentEvidence"].toArray()))return;
            job["typedProposalOnly"]=true;job["outcomeNotVerified"]=true;job["outcomePartial"]=false;
            // The read-only candidate is recorded as proposed, not applied.
            // Keep it private and bounded; never expose arbitrary result as
            // a completion receipt or trigger another API call.
            const auto packed=QJsonDocument(candidate).toJson(QJsonDocument::Compact);
            if(packed.size()<=64*1024)basis["unverifiedCandidate"]=candidate;
            basis.remove("document");basis.remove("selected");basis.remove("priorTarget");basis["state"]="proposal_only";
            db.put("typedIntentBases",job["typedIntentKey"].toString(),basis);
            updateJob(job);failJob(id,basis["reason"].toString("剪辑方案范围待确认，未修改。"));return;
        }
        const auto initial=TypedIntent::initialIntent(basis);
        const auto baseline=TypedIntent::request(basis,initial,{{"kind","validate"}});
        require(baseline["ok"].toBool(),TypedIntent::reason(baseline));
        const auto expected=TypedIntent::nativeCommands(baseline["result"].toObject());
        if(proposal){
            require(TypedIntent::structuredEnabled()&&job["typedProviderProposal"].toBool()&&
                reply.value("typedRawCommands").isArray()&&reply["typedRawCommands"].toArray().isEmpty()&&
                reply["commands"].toArray().isEmpty()&&reply.value("intentSpec").isObject()&&reply.value("intentEvidence").isArray(),
                "模型提案必须是结构化方案");
        }else{
            if(job["typedProviderProposal"].toBool()){
                require(reply.value("typedRawCommands").isArray()&&
                    TypedIntent::matchesCommands(expected,reply["typedRawCommands"].toArray()),"原始模型操作超出要求");
            }
            require(TypedIntent::matchesCommands(expected,reply["commands"].toArray()),"模型操作超出指定要求");
            require(!reply.contains("intentSpec")||reply["intentSpec"].isObject(),"有类型方案格式无效");
        }
        const auto candidate=reply.value("intentSpec").toObject(initial);
        if(proposal){
            require(candidate["binding"]==initial["binding"]&&candidate["objective"]==basis["prompt"],"模型提案与当前请求不一致");
            if(candidate["kind"]=="query"){
                const auto answer=reply["reply"].toString().trimmed().left(2000);
                require(!answer.isEmpty()&&candidate["clarification"].isNull()&&
                    candidate["commands"].toArray().isEmpty()&&candidate["target_ids"].toArray().isEmpty()&&
                    candidate["postconditions"].toArray().isEmpty()&&reply["intentEvidence"].toArray().isEmpty()&&
                    !EditOutcome::any(answer,{"已经删除","已删除","已修改草稿","已导出","剪辑已完成","已保存修改"}),"只读答复格式不一致");
                job["typedProposalOnly"]=true;job["typedReadOnlyAnswer"]=true;job["adviceOnly"]=true;
                job["requiresTimelineEdit"]=false;job["wantsExport"]=false;job["reply"]=answer+QStringLiteral("\n草稿未修改。");
                // This branch already has an independently bound edit
                // contract. Text cannot discharge its known write goal.
                if(initial["commands"].toArray().isEmpty()&&canCompleteReadOnlyAnswer(basis["prompt"].toString())){
                    completeDialogue(job,job["reply"].toString(),false);return;
                }
                job["typedReadOnlyAnswer"]=false;
                job["outcomeNotVerified"]=true;job["outcomePartial"]=false;
                db.put("typedIntentBases",job["typedIntentKey"].toString(),QJsonObject{{"version",1},{"state","proposal_only"},
                    {"projectId",basis["projectId"]},{"turnId",basis["turnId"]},{"prompt",basis["prompt"]}});
                updateJob(job);failJob(id,answer+QStringLiteral("\n草稿未修改。"));return;
            }
            if(candidate["kind"]=="clarify"){
                require(candidate["commands"].toArray().isEmpty()&&candidate["target_ids"].toArray().isEmpty()&&
                    reply["intentEvidence"].toArray().isEmpty(),"澄清提案包含操作");
                const auto clarification=TypedIntent::request(basis,candidate,{{"kind","validate"}});
                require(clarification["ok"].toBool()&&clarification["result"].toObject()["disposition"]=="needs_clarification","澄清方案格式不一致");
                auto question=candidate["clarification"].toString().simplified().left(80);
                completeDialogue(job,question.isEmpty()?QStringLiteral("请明确要调整的范围。"):question,true);return;
            }
            const auto evidence=reply["intentEvidence"].toArray(),ops=candidate["commands"].toArray();
            require(evidence.size()==ops.size()&&!ops.isEmpty(),"模型提案缺少原句依据");
            for(qsizetype i=0;i<ops.size();++i){
                const auto e=evidence.at(i).toObject(),op=ops.at(i).toObject();
                require(e.keys().size()==3&&e["clip_id"]==op["clip_id"]&&e["op"]==op["op"]&&e["user_text"].isString(),
                    "模型提案依据格式不一致");
                const auto span=e["user_text"].toString();
                require(span.size()>=2&&basis["prompt"].toString().contains(span),"模型提案原句依据不存在");
                if(basis["finiteAuthorityVersion"]==1)
                    require(spanCertifies(basis["prompt"].toString(),span),"候选引用非当前正向动作");

                const auto kind=op["op"].toString();
                const auto families=EditOutcome::expected(span,true);
                auto finite=parsePrompt(span);
                if(basis["finiteAuthorityVersion"]==1){
                    QString postRead;
                    finite=parseCertified(span,basis["document"].toObject(),basis["guard"].toObject()["selected_ids"].toArray(),postRead);
                }
                const bool exactFinite=finite.matched&&finite.problem.isEmpty()&&std::any_of(finite.actions.begin(),finite.actions.end(),
                    [&](const Action&a){return kind=="trim"?QStringList{"head","tail","keep","keep_tail","keep_head_half","keep_tail_half","trim_edges","subrange"}.contains(a.op):kind==a.op;});
                const bool relevant=exactFinite&&kind!="caption_text"?true:kind=="trim"?(families.contains("trim")||EditOutcome::any(span,{"剪","裁","修剪","只留","保留","截取"})):
                    kind=="remove"?(families.contains("remove")||EditOutcome::any(span,{"删除","移除","删掉"})):
                    kind=="volume"?(families.contains("sound")||EditOutcome::any(span,{"音量","静音","无声","原声","原音","声音"})):
                    kind=="fade"?EditOutcome::any(span,{"淡入","淡出"}):
                    kind=="caption_text"?([&]{
                        if(span.contains(op["text"].toString())&&EditOutcome::any(span,{"字幕","写成","改成","改为","替换","文字"}))return true;
                        // Partial numeric correction derives final text from
                        // the frozen existing caption, never from model prose.
                        // Full candidate commands still must equal native plan.
                        auto parsed=parsePrompt(span);
                        if(basis["finiteAuthorityVersion"]==1){
                            QString postRead;parsed=parseCertified(span,basis["document"].toObject(),basis["guard"].toObject()["selected_ids"].toArray(),postRead);
                        }
                        if(!parsed.matched||!parsed.problem.isEmpty())return false;
                        const auto row=ScopeEvidence::referenceRow(basis["document"].toObject(),op["clip_id"].toString());
                        if(row.isEmpty())return false;
                        int proven=0;
                        for(const auto &action:parsed.actions)
                            if(action.op=="caption_text"&&partialCaption(action)&&literalCaption(action,row)==op["text"].toString())++proven;
                        return proven==1;
                    }()):false;
                require(relevant,"模型提案原句与操作不一致");
            }
        }
        const auto result=TypedIntent::request(basis,candidate,{{"kind","validate"}});
        require(result["ok"].toBool(),TypedIntent::reason(result));
        const auto validation=result["result"].toObject();
        require(TypedIntent::nativeCommands(validation)==expected,"有类型方案与原要求不一致");
        // Even if a model asserts a different objective, only the trusted
        // owner's original condition and permitted native effects are valid.
        require(validation["disposition"]==baseline["result"].toObject()["disposition"],"任务结果类型不一致");
        const auto actual=db.get("documents",job["projectId"].toString());
        require(typedSourcesCurrent(basis,actual),"原片需核实，请重新关联");
        auto next=TypedIntent::request(basis,candidate,{{"kind","next"},{"actual",actual},
            {"journal",typedJournal(job)},{"cancelled",false}});
        require(next["ok"].toBool(),TypedIntent::reason(next));
        const auto kind=next["result"].toObject().value("kind");
        require(kind=="apply"||kind=="already_satisfied","剪辑回执待核对");
        // Existing native preparer and pure Rust simulation must agree. No
        // legacy auto-gap fill, soundtrack, subtitles, naming, or export.
        auto prepared=EditPlan::prepare(actual,expected,QString(),false,job["playheadMs"].toInteger(),false,false);
        require(prepared==expected,"原生方案与授权范围不一致");
        QJsonArray steps;
        for(auto v:validation["steps"].toArray()){
            const auto row=v.toObject();auto cmd=row["native_command"].toObject();
            cmd["stepId"]=row["step_id"];steps.append(cmd);
        }
        basis["acceptedIntent"]=candidate;
        if(proposal){basis["state"]="bound";job["typedStructuredProposal"]=true;}
        db.put("typedIntentBases",job["typedIntentKey"].toString(),basis);
        job["typedIntentAccepted"]=true;
        job["commands"]=steps;job["index"]=0;job["stage"]="execute";job["phase"]="准备核验写入";
        job["progress"]=.42;job["requiresTimelineEdit"]=kind!="already_satisfied";
        job["adviceOnly"]=false;job["verifiedEditing"]=false;job["editGuardVersion"]=1;
        job["wantsExport"]=false;job["autoName"]=false;job["sourceStudy"]=false;
        job.remove("editReview");
        // Acceptance only establishes the plan; execution has not yet
        // durably verified its effect or the current no-op postconditions.
        job["reply"]=QString();
        job["typedAlreadySatisfied"]=false;
        updateJob(job);queueAdvance(id,45);
    }catch(const std::exception&e){failJob(id,QString::fromUtf8(e.what()));}
}
void Studio::advanceTypedPlan(QJsonObject job) {
    const auto jid=job["id"].toString(),pid=job["projectId"].toString();
    try{
        const auto basis=typedBasis(job);const auto intent=basis["acceptedIntent"].toObject();
        require(TypedIntent::enabled()&&!basis.isEmpty()&&job["typedIntentAccepted"].toBool()&&!intent.isEmpty(),
                "剪辑方案待重新核对");
        require(job["guides"].toArray().isEmpty()&&job["handling"].toArray().isEmpty(),"已停止，请发新指令");
        const auto currentDoc=db.get("documents",pid);
        require(PriorReference::basisCurrent(db,basis),"上轮修改记录已变化，请重新指定片段。");
        require(typedSourcesCurrent(basis,currentDoc),"原片需核实，请重新关联");
        const auto journal=typedJournal(job);
        const auto next=typedAcceptedRequest(job,basis,intent,{{"kind","next"},{"actual",currentDoc},{"journal",journal},{"cancelled",false}});
        require(next["ok"].toBool(),TypedIntent::reason(next));
        const auto status=next["result"].toObject();const auto kind=status["kind"].toString();
        if(kind=="verified"||kind=="already_satisfied"){
            job["index"]=job["commands"].toArray().size();job["savedTimelineEdit"]=kind=="verified";
            job["typedAlreadySatisfied"]=kind=="already_satisfied";
            // All receipts were independently verified against the current doc.
            // Finish cannot derive a title/another write for this terminal job.
            job["reply"]=kind=="already_satisfied"?QStringLiteral("当前已符合要求，未改动。"):QStringLiteral("指定修改已保存。");
            if(basis["finiteAuthorityVersion"]==1&&basis["finitePostRead"]=="duration"){
                const auto ids=intent["target_ids"].toArray();
                const auto row=ids.size()==1?ScopeEvidence::referenceRow(currentDoc,ids.first().toString()):QJsonObject{};
                require(row["durationMs"].isDouble(),"修改后的时长待核实");
                job["reply"]=job["reply"].toString()+QStringLiteral(" 当前片段时长 %1 秒。").arg(row["durationMs"].toInteger()/1000.0,0,'g',12);
            }
            finishJob(job);return;
        }
        require(kind=="apply","剪辑回执待核对");
        const auto n=status["index"].toInt(-1);const auto cmds=job["commands"].toArray();
        require(n>=0&&n<cmds.size(),"剪辑步骤待核对");
        auto cmd=cmds[n].toObject();const auto sid=cmd.take("stepId").toString();
        const auto type=cmd["type"].toString();
        const auto validation=typedAcceptedRequest(job,basis,intent,{{"kind","validate"}});
        require(validation["ok"].toBool(),TypedIntent::reason(validation));
        const auto expectedSteps=validation["result"].toObject()["steps"].toArray();
        require(n<expectedSteps.size()&&sid==expectedSteps[n].toObject()["step_id"].toString()&&
            cmd==expectedSteps[n].toObject()["native_command"].toObject(),"剪辑步骤与原方案不一致");
        // Native independent simulation immediately before the real edit
        // transaction. This is not the planner's assertion of success.
        auto after=currentDoc;auto label=Edit::applyTimelineAction(after,type,cmd);
        if(label.isEmpty())Edit::apply(after,type,cmd);else Edit::updateFrameRate(after);
        require(!Edit::diff(currentDoc,after).isEmpty(),"草稿未发生实际修改");
        after["revision"]=currentDoc["revision"].toInteger()+1;after["updatedAt"]=nowISO();
        const auto proof=typedAcceptedRequest(job,basis,intent,{{"kind","verify_step"},{"before",currentDoc},{"after",after},{"journal",journal},{"index",n}});
        require(proof["ok"].toBool(),TypedIntent::reason(proof));
        const auto receipt=proof["result"].toObject();
        job["index"]=n;job["phase"]="核验并保存剪辑";
        job["activityStepId"]=sid;job["stepStartRevision"]=currentDoc["revision"];
        updateJob(job);
        require(edit(pid,type,cmd,"AI",jid,jid+"/"+sid,receipt),"草稿未保存");
        // edit() persists document/history/applied/receipt in one transaction.
        // If a crash happens before this cursor update, the next actual turn
        // rebuilds the prefix from receipts, not this transient index.
        job=db.get("jobs",jid);job["index"]=n+1;job["savedTimelineEdit"]=true;
        job.remove("activityStepId");job["progress"]=.42+.45*(n+1)/qMax<qsizetype>(1,cmds.size());
        updateJob(job);queueAdvance(jid,150);
    }catch(const std::exception&e){failJob(jid,QString::fromUtf8(e.what()));}
}
