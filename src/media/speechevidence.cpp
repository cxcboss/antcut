#include "speechevidence.h"
#include <QJsonDocument>
#include <QCryptographicHash>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <limits>

namespace SpeechEvidence {
namespace {
constexpr qsizetype maxJson = 16 * 1024 * 1024, maxBytes = 4096, maxTokens = 512;
constexpr qint64 maxWindowMs=60000, frameMs=20;
const QRegularExpression &criticalPattern() {
    // Risk markers, not a semantic numeric parser. Matching never rewrites
    // text or equates an uncertain unit/value with a different number.
    static const QRegularExpression p(QStringLiteral(
      R"([\p{Nd}]+|百分之[零〇一二两兩三四五六七八九十百千万萬亿億壹贰貳叁參肆伍陆陸柒捌玖拾佰仟]+|[零〇一二两兩三四五六七八九十百千万萬亿億壹贰貳叁參肆伍陆陸柒捌玖拾佰仟]+(?=(?:元|块|塊|角|分|克|公斤|千克|斤|件|个|個|份|秒|分钟|分鐘|小时|小時|天|月|日|年|点|點|时|時|米|度|号|號|段|次))|(?:星期|周|週|礼拜|禮拜)[一二三四五六日天]|(?:售价|售價|原价|原價|价格|價格|型号|型號|货号|貨號|编号|編號|库存|庫存|数量|數量|规格|規格|这款|這款|产品|產品|商品)|\b(?:monday|tuesday|wednesday|thursday|friday|saturday|sunday|zero|one|two|three|four|five|six|seven|eight|nine|ten|eleven|twelve|thirteen|fourteen|fifteen|twenty|hundred|thousand)\b)"),
      QRegularExpression::CaseInsensitiveOption);
    return p;
}
bool soundLabel(QString text) {
    static const QRegularExpression p(QStringLiteral(
        R"(^\s*(?:\[\s*|\(\s*|（\s*|【\s*)?(?:beep|music|applause|instrumental|background music|silence|音乐|音樂|掌声|掌聲|纯音乐|純音樂|背景音乐|背景音樂|静音|靜音|哔声|嗶聲)\s*(?:\]|\)|）|】)?[.!。！]?\s*$)"),
        QRegularExpression::CaseInsensitiveOption);
    return p.match(text).hasMatch();
}
bool annotationOnly(const QString &text) {
    static const QRegularExpression annotation(QStringLiteral(R"(^\s*(?:(?:\[[^\]]*\]|\([^)]*\)|（[^）]*）|【[^】]*】)\s*)+$)"));
    return annotation.match(text).hasMatch();
}
bool rawBytes(const QJsonValue &value,bool latin1,QByteArray &out) {
    if(!value.isString())return false;
    const auto s=value.toString();out=latin1?s.toLatin1():s.toUtf8();
    return !latin1||QString::fromLatin1(out)==s;
}
bool strictUtf8(const QByteArray &b,QString &text) {
    QStringDecoder decoder(QStringDecoder::Utf8);
    text=decoder(b);
    return !decoder.hasError()&&text.toUtf8()==b;
}
qint64 spanOverlap(qint64 a,qint64 b,const QJsonObject &span) {
    return qMax<qint64>(0,qMin(b,span["endMs"].toInteger())-qMax(a,span["startMs"].toInteger()));
}
QString comparable(const QString &s) {
    // Preserve explicit % and numeric decimal punctuation. Do not convert
    // spelled numbers or guess equivalent model identifiers.
    static const QRegularExpression space(QStringLiteral(R"([\p{Z}\s]+)"));
    QString out=s.normalized(QString::NormalizationForm_KC).toCaseFolded().remove(space);
    QString cleaned;cleaned.reserve(out.size());
    for(qsizetype i=0;i<out.size();++i) {
        const auto c=out[i];
        if(c.isLetterOrNumber()||c=='%'||
           ((c=='.'||c==','||c==':'||c=='-')&&i>0&&i+1<out.size()&&out[i-1].isNumber()&&out[i+1].isNumber()))
            cleaned+=c;
    }
    return cleaned;
}
QString lexical(const QString &s) {
    static const QRegularExpression separators(QStringLiteral(R"([\p{P}\p{Z}\s]+)"));
    return s.toCaseFolded().remove(separators);
}
struct ByteSpan {qsizetype a,b;};
QList<ByteSpan> byteSpans(const QString &text,const QRegularExpression &regex) {
    QList<ByteSpan> spans;
    auto matches=regex.globalMatch(text);
    while(matches.hasNext()) {
        const auto m=matches.next();
        if(m.capturedLength()<=0)continue;
        const auto a=text.left(m.capturedStart()).toUtf8().size();
        spans.append({a,a+m.captured().toUtf8().size()});
    }
    return spans;
}
bool intersects(qsizetype a,qsizetype b,const QList<ByteSpan>&spans) {
    return std::any_of(spans.begin(),spans.end(),[&](const ByteSpan&s){return s.a<b&&s.b>a;});
}
void addConfidence(QJsonObject &out,const QJsonObject &segment,const QByteArray &original,const QString &text,bool latin1) {
    const auto tokens=segment["tokens"].toArray();
    if(tokens.isEmpty()||tokens.size()>maxTokens||original.size()>maxBytes)return;
    struct Token {qsizetype a,b;double p;};
    QList<Token> valid;QByteArray joined;
    for(const auto &v:tokens) {
        const auto token=v.toObject();QByteArray b;
        if(!rawBytes(token["text"],latin1,b))return;
        if(b.startsWith("[_")&&b.endsWith(']'))continue;
        const auto a=joined.size();joined+=b;
        if(joined.size()>original.size())return;
        const auto p=token["p"].toDouble(-1);
        if(!std::isfinite(p)||p<0||p>1)return;
        valid.append({a,joined.size(),p});
    }
    if(joined!=original||valid.isEmpty())return;
    static const QRegularExpression letters(QStringLiteral(R"([\p{L}\p{N}])"));
    const auto spoken=byteSpans(text,letters),facts=byteSpans(text,criticalPattern());
    int n=0;double sum=0,minFact=1;bool foundFact=false;
    for(const auto &token:valid) {
        if(intersects(token.a,token.b,spoken)){sum+=token.p;++n;}
        if(intersects(token.a,token.b,facts)){minFact=qMin(minFact,token.p);foundFact=true;}
    }
    if(n) {
        out["meanTokenProbability"]=sum/n;
        if(sum/n<.58)markUncertain(out,"low_mean_confidence");
    }
    if(foundFact) {
        out["criticalTokenProbabilityMin"]=minFact;
        if(minFact<.55)markUncertain(out,"low_critical_confidence");
    }
}
void appendCandidate(QJsonArray &out,const QJsonObject &cue,const QString &reason) {
    if(out.size()>=maxReviewRows)return;
    const auto text=cue["text"].toString();
    if(text.isEmpty())return;
    // Never use a review candidate as a transcript. Keep explicit provenance,
    // bound text without silently claiming any truncated excerpt is complete.
    const auto left=text.left(350);
    QJsonObject candidate{{"startMs",cue["startMs"]},{"endMs",cue["endMs"]},
        {"text",left},{"reason",reason},{"origin","local_asr_comparison"},{"pendingReview",true},{"uncertain",true}};
    if(left.size()!=text.size())candidate["truncated"]=true;
    for(const auto &v:out) {
        const auto old=v.toObject();
        if(old["startMs"]==candidate["startMs"]&&old["endMs"]==candidate["endMs"]&&old["text"]==candidate["text"])return;
    }
    out.append(candidate);
}
}

namespace {
QString textHash(const QString &text) {
    return QString::fromLatin1(QCryptographicHash::hash(text.toUtf8(),QCryptographicHash::Sha256).toHex());
}
}
QJsonObject textWriteReceipt(const QJsonArray &nativeDelta) {
    QJsonObject receipt;
    for (const auto &v : nativeDelta) {
        const auto part=v.toObject();
        if(part.value("space")!="clips")continue;
        const auto id=part.value("id").toString();
        if(id.isEmpty())continue;
        QJsonValue next;
        if(part.value("field")=="text"&&part.value("before")!=part.value("after")) {
            next=part.value("after");
        } else if(!part.contains("field")&&!part.contains("before")&&part.value("after").isObject()) {
            const auto added=part.value("after").toObject();
            if(added.value("track")=="subtitle"||added.value("track")=="voice")next=added.value("text");
        }
        if(next.isString()&&!next.toString().trimmed().isEmpty())receipt.insert(id,textHash(next.toString()));
    }
    return receipt;
}
QJsonObject activeTextIndex(const QJsonArray &activeClips) {
    QJsonObject index; QSet<QString> seen;
    for(const auto &v:activeClips) {
        const auto c=v.toObject(); const auto id=c.value("id").toString();
        if(id.isEmpty())continue;
        if(seen.contains(id)) {index.remove(id);continue;}
        seen.insert(id);
        if(c.value("disabled").toBool()||(c.value("track")!="subtitle"&&c.value("track")!="voice"))continue;
        const auto text=c.value("text").toString();
        if(!text.trimmed().isEmpty())index.insert(id,QJsonObject{{"track",c.value("track")},{"text",text},{"hash",textHash(text)}});
    }
    return index;
}
QJsonArray committedTextOutputs(const QJsonObject &receipt,const QJsonObject &command,
                                const QJsonObject &activeTextById) {
    const auto type=command.value("type").toString();
    if(type!="subtitle"&&type!="narrate")return {};
    const auto exactId=command.value("clipId").toString();
    QJsonArray outputs;QSet<QString> seenText;
    for(auto it=receipt.constBegin();it!=receipt.constEnd();++it) {
        if(!exactId.isEmpty()&&it.key()!=exactId)continue;
        const auto c=activeTextById.value(it.key()).toObject();
        if(c.isEmpty()||(c.value("track")!="subtitle"&&(type!="narrate"||c.value("track")!="voice")))continue;
        const auto text=c.value("text").toString();
        if(text.trimmed().isEmpty()||it.value()!=c.value("hash")||seenText.contains(text))continue;
        seenText.insert(text);outputs.append(QJsonObject{{"type",type},{"text",text}});
    }
    return outputs;
}
bool factSensitive(const QString &text){return criticalPattern().match(text).hasMatch();}
bool current(const QJsonObject &audio) {
    return audio["factEvidenceVersion"].toInt()==version || audio["status"]=="silence" || audio["status"]=="no_audio_track";
}
bool needsReview(const QJsonObject &audio) {
    if(!audio["unverifiedAudioRanges"].toArray().isEmpty())return true;
    const auto speech=audio["speech"].toArray();
    return std::any_of(speech.begin(),speech.end(),[](const auto &v){
        const auto c=v.toObject();return c["factSensitive"].toBool()&&c["uncertain"].toBool();
    });
}
namespace {
struct FactKey {QString kind,value;};
QList<FactKey> outputFacts(const QString &text) {
    // This identifies units/context for review only, never substitutes or
    // guesses a numerical value. Do not count generic editing instructions.
    const auto value=text.normalized(QString::NormalizationForm_KC).toCaseFolded();
    const auto n=QStringLiteral("[0-9零〇一二两兩三四五六七八九十百千万萬亿億]+(?:[.,点點][0-9零〇一二两兩三四五六七八九十]+)?");
    static const QList<QPair<QString,QRegularExpression>> patterns=[n] {
        return QList<QPair<QString,QRegularExpression>>{
          {"money",QRegularExpression("(?:[¥$￥]\\s*"+n+"|"+n+"\\s*(?:元|块|塊|角|dollars?\\b|usd\\b|rmb\\b|cny\\b))")},
          {"percentage",QRegularExpression("(?:百分之"+n+"|"+n+"\\s*%)")},
          {"weight",QRegularExpression(n+"\\s*(?:千克|公斤|克|斤|kg\\b|g\\b|grams?\\b|kilograms?\\b)")},
          {"quantity",QRegularExpression(n+"\\s*(?:件|份|个|個|copies\\b|items?\\b|pieces?\\b)")},
          {"date",QRegularExpression("(?:"+n+"\\s*(?:月|日|年)|(?:星期|周|週|礼拜|禮拜)[一二三四五六日天]|\\b(?:monday|tuesday|wednesday|thursday|friday|saturday|sunday)\\b)")},
          {"clock",QRegularExpression("(?:"+n+"\\s*(?:点|點|am\\b|pm\\b)|\\b[0-9]{1,2}:[0-9]{2}\\b)")},
          {"duration",QRegularExpression(n+"\\s*(?:小时|小時|分钟|分鐘|秒|hours?\\b|minutes?\\b|seconds?\\b)")},
          {"identifier",QRegularExpression("(?:(?<![a-z0-9])[a-z]{1,4}[- ]?[0-9]{2,8}(?![a-z0-9])|(?:订单(?:号)?|訂單(?:號)?|货号|貨號|编号|編號|型号|型號|order number|sku)\\s*[:：]?[ \\t]*(?:是|为|為)?[ \\t]*[a-z0-9零〇一二两兩三四五六七八九十阿啊-]{1,24})")}
        };
    }();
    QList<FactKey> facts;
    for(const auto &rule:patterns) {
        auto found=rule.second.globalMatch(value);
        while(found.hasNext()&&facts.size()<128) {
            const auto m=found.next();const auto key=comparable(m.captured());
            if(!key.isEmpty())facts.append({rule.first,key});
        }
    }
    return facts;
}
QList<FactKey> explicitFacts(const QString &userText) {
    // An incidental occurrence, or a requested negative/correction, is not
    // enough to call a value user-confirmed. Only clear positive clauses.
    static const QRegularExpression boundaries(QStringLiteral(R"([。！？；;\n,，])"));
    static const QRegularExpression positive(QStringLiteral(R"((?:实际|實際|正确|正確|确认|確認|给定|給定|指定|明确|明確|保留|写成|寫成|写为|寫為|写入|寫入|填写|填寫|使用|以此为准|以此為準|\b(?:correct|actual|use|keep|write|specified|provided|exact)\b))"),QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression negative(QStringLiteral(R"((?:不要|不准|禁止|别写|別寫|错误|錯誤|删掉|刪掉|去掉|不是|不等于|不等於|错误值|錯誤值|\b(?:wrong|incorrect|not|remove)\b))"),QRegularExpression::CaseInsensitiveOption);
    QList<FactKey> keys;
    for(const auto &clause:userText.left(16000).split(boundaries,Qt::SkipEmptyParts)) {
        if(!positive.match(clause).hasMatch()||negative.match(clause).hasMatch())continue;
        keys+=outputFacts(clause);
    }
    return keys;
}
}
int outputReviewCount(const QJsonArray &audioRecords,const QJsonArray &completedCommands,const QString &userText) {
    QSet<QString> unresolvedKinds;
    for(const auto &v:audioRecords) {
        const auto audio=v.toObject();
        for(const auto &entry:audio["speech"].toArray()) {
            const auto cue=entry.toObject();
            if(!cue["uncertain"].toBool()||!cue["factSensitive"].toBool())continue;
            for(const auto &fact:outputFacts(cue["text"].toString().left(4096)))unresolvedKinds.insert(fact.kind);
        }
        for(const auto &entry:audio["reviewCandidates"].toArray()) {
            const auto alt=entry.toObject();
            if(alt["reason"]!="model_disagreement"&&alt["reason"]!="uncovered_audio_candidate")continue;
            for(const auto &fact:outputFacts(alt["text"].toString().left(4096)))unresolvedKinds.insert(fact.kind);
        }
    }
    if(unresolvedKinds.isEmpty())return 0;
    const auto explicitKeys=explicitFacts(userText);
    int risk=0;
    for(const auto &v:completedCommands) {
        const auto command=v.toObject();const auto type=command["type"].toString();
        // readClip reads existing editable text, often user-authored. Any
        // newly generated text in this round came from subtitle/narrate.
        if(type!="subtitle"&&type!="narrate")continue;
        const auto generated=outputFacts(command["text"].toString().left(4096));
        if(std::any_of(generated.begin(),generated.end(),[&](const FactKey&key){
            if(!unresolvedKinds.contains(key.kind))return false;
            return std::none_of(explicitKeys.begin(),explicitKeys.end(),[&](const FactKey&given){return key.kind==given.kind&&key.value==given.value;});
        }))++risk;
    }
    return risk;
}
bool isNonSpeechAnnotation(const QString &text) {
    return soundLabel(text)||annotationOnly(text);
}
void markUncertain(QJsonObject &cue,const QString &reason) {
    cue["uncertain"]=true;
    auto reasons=cue["reviewReasons"].toArray();
    if(!reasons.contains(reason))reasons.append(reason);
    cue["reviewReasons"]=reasons;
}
std::optional<QJsonArray> readWhisper(const QByteArray &raw,qint64 start,qint64 end) {
    if(raw.isEmpty()||raw.size()>maxJson||start<0||end<=start||end-start>maxWindowMs)return std::nullopt;
    QJsonParseError error;
    auto document=QJsonDocument::fromJson(raw,&error);bool latin1=false;
    if(error.error==QJsonParseError::IllegalUTF8String) {
        // Reversible mapping for old BPE byte fragments. Never insert U+FFFD
        // into authoritative segment text or derive text from an invalid token.
        document=QJsonDocument::fromJson(QString::fromLatin1(raw).toUtf8(),&error);latin1=true;
    }
    const auto record=document.object();
    if(error.error!=QJsonParseError::NoError||!record["transcription"].isArray())return std::nullopt;
    const auto length=end-start;
    static const QRegularExpression spoken(QStringLiteral(R"([\p{L}\p{N}])"));
    QList<QJsonObject> sorted;
    for(const auto &v:record["transcription"].toArray()) {
        const auto segment=v.toObject(),times=segment["offsets"].toObject();
        auto from=times["from"].toInteger(-1),to=times["to"].toInteger(-1);
        QByteArray rawText;QString text;
        if(from<0||to<from||!rawBytes(segment["text"],latin1,rawText)||!strictUtf8(rawText,text))return std::nullopt;
        const auto content=text.trimmed();
        const auto boundedTo=qMin(length,to);
        if(from>=boundedTo||!spoken.match(content).hasMatch())continue;
        if(annotationOnly(content)&&!soundLabel(content))continue;
        QJsonObject cue{{"startMs",start+from},{"endMs",start+boundedTo},{"text",content},
            {"origin","local_asr"},{"factSensitive",factSensitive(content)},{"verificationStatus","single_model"}};
        if(soundLabel(content)){cue["soundLabel"]=true;markUncertain(cue,"ambiguous_sound_label");}
        if(to>length){cue["timeClamped"]=true;if(to-length>500)markUncertain(cue,"timing_clamped");}
        if(content.contains(QChar::ReplacementCharacter))markUncertain(cue,"replacement_character");
        addConfidence(cue,segment,rawText,text,latin1);
        if(cue["factSensitive"].toBool()&&!cue.contains("criticalTokenProbabilityMin"))
            markUncertain(cue,"critical_confidence_unavailable");
        sorted.append(cue);
    }
    std::stable_sort(sorted.begin(),sorted.end(),[](const auto&a,const auto&b){return a["startMs"].toInteger()<b["startMs"].toInteger();});
    qint64 last=start;QJsonArray cues;
    for(auto &cue:sorted) {
        if(cue["startMs"].toInteger()<last)markUncertain(cue,"overlapping_decoder_segments");
        last=qMax(last,cue["endMs"].toInteger());cues.append(cue);
    }
    return cues;
}

QJsonArray activityWithoutTranscript(const QByteArray &pcm,qint64 start,qint64 end,const QJsonArray &speech) {
    QJsonArray out;
    if(start<0||end<=start||end-start>maxWindowMs||pcm.size()<640)return out;
    constexpr int samplesPerFrame=320;
    const qint64 sampleCount=qMin<qint64>(pcm.size()/2,(end-start)*16);
    QList<double> power;power.reserve((sampleCount+samplesPerFrame-1)/samplesPerFrame);
    const auto *p=pcm.constData();
    for(qint64 x=0;x<sampleCount;x+=samplesPerFrame) {
        const auto n=qMin<qint64>(samplesPerFrame,sampleCount-x);qint64 sum=0;
        for(qint64 j=0;j<n;++j){const auto v=qFromLittleEndian<qint16>(p);p+=2;sum+=qint64(v)*v;}
        power.append(double(sum)/n);
    }
    if(power.size()<10)return out;
    auto ordered=power;const auto p10=ordered.size()/10,p85=ordered.size()*85/100;
    std::nth_element(ordered.begin(),ordered.begin()+p10,ordered.end());const auto floor=ordered[p10];
    std::nth_element(ordered.begin(),ordered.begin()+p85,ordered.end());const auto active=ordered[p85];
    constexpr double minimum=4275; // -54 dBFS rounded squared PCM
    if(active<=minimum)return out;
    const auto threshold=qMax(minimum,floor*4);
    const auto length=sampleCount/16;
    QList<QPair<qint64,qint64>> covered;
    for(const auto &v:speech) {
        const auto c=v.toObject();
        const auto a=qMax(start,c["startMs"].toInteger()),b=qMin(end,c["endMs"].toInteger());
        if(b>a&&!c["soundLabel"].toBool())covered.append({a-start,b-start});
    }
    std::sort(covered.begin(),covered.end());
    QList<QPair<qint64,qint64>> unionCovered;
    for(const auto &p:covered) {
        if(!unionCovered.isEmpty()&&p.first<=unionCovered.last().second)unionCovered.last().second=qMax(unionCovered.last().second,p.second);
        else unionCovered.append(p);
    }
    // If energy cannot distinguish speech from a music bed, mark only the
    // uncovered audible interval. No lexical inference or VAD claim.
    if(active<threshold*16) {
        qint64 last=0;
        auto add=[&](qint64 a,qint64 b){
            if(b-a<1200||out.size()>=maxActivityRows)return;
            const auto first=qMin<qsizetype>(power.size(),(a+frameMs-1)/frameMs),last=qMin<qsizetype>(power.size(),b/frameMs);
            qsizetype audible=0;
            for(auto i=first;i<last;++i)if(power[i]>minimum)++audible;
            if(last>first&&audible*5>=last-first)out.append(QJsonObject{
                {"startMs",start+a},{"endMs",start+b},{"reason","audible_unverified"},{"speechConfirmed",false}});
        };
        for(const auto &a:unionCovered){add(last,a.first);last=qMax(last,a.second);}
        add(last,length);return out;
    }
    QList<QPair<qint64,qint64>> quiet;qsizetype first=-1;
    for(qsizetype i=0;i<=power.size();++i) {
        if(i<power.size()&&power[i]<=threshold){if(first<0)first=i;}
        else if(first>=0){const auto b=qMin(length,i*frameMs);if(b-first*frameMs>=360)quiet.append({first*frameMs,b});first=-1;}
    }
    auto activity=[&](qint64 a,qint64 b) {
        if(b-a<1200||out.size()>=maxActivityRows)return;
        qint64 overlap=0;
        for(const auto &c:unionCovered)overlap+=qMax<qint64>(0,qMin(b,c.second)-qMax(a,c.first));
        if(overlap*5>=b-a)return; // require >=80% of this actual activity untranscribed
        out.append(QJsonObject{{"startMs",start+qMax<qint64>(0,a-100)},{"endMs",start+qMin(length,b+100)},
            {"reason","audible_unverified"},{"speechConfirmed",false}});
    };
    qint64 last=0;
    for(const auto &p:quiet){activity(last,p.first);last=p.second;}
    activity(last,length);
    return out;
}
bool shouldCompare(const QJsonArray &speech,const QJsonArray &gaps,qint64 length,int usedLongWindows,qint64 usedLongMs) {
    if((speech.isEmpty()&&gaps.isEmpty())||length<=0||length>maxWindowMs)return false;
    if(length<=6000)return true;
    if(usedLongWindows>=maxComparisonWindows||usedLongMs<0||usedLongMs>maxComparisonMs-length)return false;
    return !gaps.isEmpty()||std::any_of(speech.begin(),speech.end(),[](const auto &v){
        const auto c=v.toObject();return c["factSensitive"].toBool()||c["uncertain"].toBool();
    });
}
void compare(QJsonObject &cue,const std::optional<QJsonArray>&comparison,QJsonArray &reviewCandidates) {
    if(cue["soundLabel"].toBool())return;
    const auto sensitivity=cue["factSensitive"].toBool();
    if(!comparison) {
        cue["verificationStatus"]="single_model";
        if(sensitivity)markUncertain(cue,"fact_not_cross_checked");
        return;
    }
    const auto a=cue["startMs"].toInteger(),b=cue["endMs"].toInteger();
    const auto text=cue["text"].toString();
    QStringList texts;QList<QJsonObject> matches;QList<QPair<qint64,qint64>> coverage;
    for(const auto &v:*comparison) {
        const auto c=v.toObject();
        const auto amount=spanOverlap(a,b,c);
        const auto minimum=qMin<qint64>(200,qMax<qint64>(1,qMin(b-a,c["endMs"].toInteger()-c["startMs"].toInteger())/4));
        if(c["soundLabel"].toBool()||amount<minimum)continue;
        matches.append(c);texts<<c["text"].toString();
        coverage.append({qMax(a,c["startMs"].toInteger()),qMin(b,c["endMs"].toInteger())});
    }
    std::sort(coverage.begin(),coverage.end());
    qint64 covered=0,last=a;
    for(const auto &span:coverage){const auto first=qMax(last,span.first);if(span.second>first)covered+=span.second-first;last=qMax(last,span.second);}
    bool agrees=false;
    if(sensitivity) {
        const auto first=comparable(text),second=comparable(texts.join(' '));
        agrees=!first.isEmpty()&&first==second&&covered*5>=(b-a)*3;
    } else {
        const auto first=lexical(text),second=lexical(texts.join(' '));
        agrees=!first.isEmpty()&&(first==second||(qMin(first.size(),second.size())>=4&&(first.contains(second)||second.contains(first))));
    }
    // Read optional evidence without materializing JSON null. Missing
    // uncertainty stays missing; explicit bool values are never altered.
    cue["verificationStatus"]=agrees&&!cue.value("uncertain").toBool()?"models_agree_not_verified":"needs_review";
    if(!agrees) {
        markUncertain(cue,matches.isEmpty()?"comparison_missing":"model_disagreement");
        for(const auto &c:matches)appendCandidate(reviewCandidates,c,"model_disagreement");
    }
}
void addUncoveredCandidates(const QJsonArray &gaps,const QJsonArray &comparison,QJsonArray &reviewCandidates) {
    for(const auto &g:gaps) {
        const auto gap=g.toObject();const auto a=gap["startMs"].toInteger(),b=gap["endMs"].toInteger();
        for(const auto &v:comparison) {
            const auto cue=v.toObject();
            if(cue["soundLabel"].toBool())continue;
            const auto overlap=spanOverlap(a,b,cue);
            // A candidate is review-only even when the alternate decoder has
            // plausible words; never append it to primary speech.
            if(overlap>=800&&overlap*2>=cue["endMs"].toInteger()-cue["startMs"].toInteger())
                appendCandidate(reviewCandidates,cue,"uncovered_audio_candidate");
        }
    }
}
}
