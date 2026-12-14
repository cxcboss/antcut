#include "media/captiontiming.h"
#include "common.h"
#include <QCoreApplication>
#include <QDataStream>
#include <QFile>
#include <QTemporaryDir>
#include <QJsonObject>
#include <cstdio>
#include <limits>

namespace {
void wave(const QString &path, bool quiet) {
    QFile f(path);
    require(f.open(QIODevice::WriteOnly), "wave");
    QDataStream data(&f);
    data.setByteOrder(QDataStream::LittleEndian);
    constexpr quint32 bytes = 8000 * 16 * 2;
    data.writeRawData("RIFF", 4);
    data << quint32(36 + bytes);
    data.writeRawData("WAVEfmt ", 8);
    data << quint32(16) << quint16(1) << quint16(1) << quint32(16000) << quint32(32000)
         << quint16(2) << quint16(16);
    data.writeRawData("data", 4);
    data << bytes;
    for (int i = 0; i < 8000 * 16; ++i) {
        const int ms = i / 16;
        const bool silent = quiet && (ms < 400 || (ms >= 3000 && ms < 3600) || ms >= 7600);
        data << qint16(silent ? 0 : i % 20 < 10 ? 10000 : -10000);
    }
}
QJsonObject token(const QString &text, int from, int to) {
    return {{"text",text},{"offsets",QJsonObject{{"from",from},{"to",to}}},{"p",.9}};
}
QByteArray result(const QString &text, const QJsonArray &tokens) {
    return QJsonDocument(QJsonObject{{"transcription",QJsonArray{QJsonObject{
        {"offsets",QJsonObject{{"from",0},{"to",8000}}},{"text",text},{"tokens",tokens}}}}}).toJson(QJsonDocument::Compact);
}
QString merged(const QJsonArray &cues) {
    QString s;
    for (const auto &c : cues) s += c.toObject()["text"].toString();
    return s;
}
void write(const QString &p, const QByteArray &bytes) {
    QFile f(p);
    require(f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(bytes) == bytes.size(), "json");
}
}

int main(int argc,char **argv) {
    QCoreApplication a(argc, argv);
    QTemporaryDir t;
    require(t.isValid(), "temp");
    const QString wavePath=t.filePath("voice.wav"), continuous=t.filePath("continuous.wav"), json=t.filePath("speech.json");
    wave(wavePath, true);
    wave(continuous, false);
    const QString first="原价三十九元，", second="实际售价二十三元。", text=first+second;
    const auto ts=QJsonArray{token(first,400,2950),token(second,3650,7600)};
    auto valid=result(text, ts);
    write(json,valid);
    const auto r=CaptionTiming::read(json,wavePath,8000);
    require(r.error.isEmpty() && r.cues.size()==2 && r.unresolvedLong==0 && merged(r.cues)==text, "split facts and Unicode exactly");
    require(r.cues[0].toObject()["fromMs"]==300 && r.cues[0].toObject()["toMs"]==3100 &&
            r.cues[1].toObject()["fromMs"]==3500 && r.cues[1].toObject()["toMs"]==7700, "physical quiet boundaries and padding");
    const auto fallback=[&](const QByteArray &raw, const QString &wav=QString()) {
        write(json,raw); const auto out=CaptionTiming::read(json,wav.isEmpty()?wavePath:wav,8000);
        require(out.error.isEmpty() && out.cues.size()==1 && out.unresolvedLong==1 && merged(out.cues)==text, "unchanged fallback on uncertain evidence");
    };
    const auto withSpace=QJsonArray{token(first,400,2950),token(" ",3000,3100),token(second,3650,7600)};
    write(json,result(first+" "+second,withSpace));
    const auto spaced=CaptionTiming::read(json,wavePath,8000);
    require(spaced.cues==r.cues,"a whitespace token must not create a false second punctuation anchor");
    fallback(valid,continuous);
    fallback(result(text,QJsonArray{token(first,400,100),token(second,3650,7600)}));
    fallback(result(text,QJsonArray{token(first,400,2950),token("实际二十八元。",3650,7600)}));
    fallback(result(text,QJsonArray{token(first,400,1500),token(second,1550,7600)})); // no gap near anchor
    fallback(result(text,QJsonArray{}));
    fallback(result(text,QJsonArray{token(first,400,2950),token(second,3650,8600)}));
    fallback(valid,t.filePath("missing.wav"));
    // Current signed release writes partial BPE UTF-8 bytes as separate string entries.
    // Preserve the exact bytes and prove reconstructed speech equals the independent segment.
    const auto prefix=QStringLiteral("原价三十九元");
    const auto placeholder=QJsonArray{token(prefix,400,2800),token("FRAG1",2800,2900),token("FRAG2",2900,2950),token(second,3650,7600)};
    auto broken=result(text,placeholder);
    broken.replace("FRAG1",QByteArray("\xef",1));
    broken.replace("FRAG2",QByteArray("\xbc\x8c",2));
    write(json,broken);
    const auto repaired=CaptionTiming::read(json,wavePath,8000);
    require(repaired.error.isEmpty()&&repaired.cues==r.cues,"reconstruct split UTF-8 only with exact valid segment equality");
    // Explicit wrong token bytes, valid original source sentence:
    broken=result(text,placeholder);
    broken.replace("FRAG1",QByteArray("\xef",1));
    broken.replace("FRAG2",QByteArray("\xbc\x8d",2));
    fallback(broken);
    auto illegal=valid;
    // Break the authoritative sentence, independent of token strings.
    illegal.replace(QByteArray("原价三十九元，实际售价二十三元。"),QByteArray("\xe5",1));
    write(json,illegal);
    require(!CaptionTiming::read(json,wavePath,8000).error.isEmpty(),"invalid authoritative text rejected");
    write(json,QByteArray("{\"transcription\":["));
    require(!CaptionTiming::read(json,wavePath,8000).error.isEmpty(),"truncated JSON rejected");
    // Do not split a decimal or thousand separator even when timestamps and silence accidentally align.
    for (const QString separator : {QStringLiteral("."),QStringLiteral(",")}) {
        const QString l="价格仍然是人民币123"+separator, next="50元整，请及时核对。";
        write(json,result(l+next,QJsonArray{token(l,400,2950),token(next,3650,7600)}));
        const auto numeric=CaptionTiming::read(json,wavePath,8000);
        require(numeric.cues.size()==1&&merged(numeric.cues)==l+next,"never cut a decimal/thousands token");
    }
    // A final 10ms fragment may be the price displayed outside any video frame.
    // Only join an already accepted adjacent continuation from the same source.
    QJsonArray shortTail{
        QJsonObject{{"offsets",QJsonObject{{"from",0},{"to",7990}}},{"text",first+"实际售价"},
            {"tokens",QJsonArray{token(first,400,2950),token("实际售价",3650,7450)}}},
        QJsonObject{{"offsets",QJsonObject{{"from",7990},{"to",8050}}},{"text","二十三元。"},
            {"tokens",QJsonArray{token("二十三元。",7990,8050)}}}
    };
    write(json,QJsonDocument(QJsonObject{{"transcription",shortTail}}).toJson());
    const auto tail=CaptionTiming::read(json,wavePath,8000);
    require(tail.cues.size()==2 && merged(tail.cues)==text &&
        tail.cues.last().toObject()["toMs"]==7700 &&
        tail.cues.last().toObject()["fromMs"]==3500,
        "tiny clipped adjacent price remains visible, exact wording, bounded timing");
    // Complete prior utterances must not be joined merely because the next cue is short.
    auto changed=shortTail[0].toObject();changed["text"]=first+"实际售价。";shortTail[0]=changed;
    write(json,QJsonDocument(QJsonObject{{"transcription",shortTail}}).toJson());
    const auto distinct=CaptionTiming::read(json,wavePath,8000);
    require(distinct.cues.size()==2 && distinct.unresolvedLong>0,"independent short speech has no guessed location");
    QJsonArray oversizedTokens;
    for (int i=0;i<513;++i) oversizedTokens.append(token("a",0,0));
    fallback(result(text,oversizedTokens));
    require(CaptionTiming::reviewCount(QJsonArray{QJsonObject{{"text",QString(QChar::ReplacementCharacter)},
        {"fromMs",100},{"toMs",2000}}})==1,"legacy text remains editable, replacement marker prompts review");
    const auto extreme=QJsonDocument(QJsonObject{{"transcription",QJsonArray{
        QJsonObject{{"offsets",QJsonObject{{"from",0},{"to",std::numeric_limits<qint64>::max()}}},{"text",text},
            {"tokens",QJsonArray{
                QJsonObject{{"text",first},{"offsets",QJsonObject{{"from",0},{"to",std::numeric_limits<qint64>::max()-1}}}},
                QJsonObject{{"text",second},{"offsets",QJsonObject{{"from",std::numeric_limits<qint64>::max()-1},{"to",std::numeric_limits<qint64>::max()}}}}
            }}}
    }}}).toJson();
    fallback(extreme);
    QJsonArray fragments;
    for (int i=0;i<600;++i) fragments.append(QJsonObject{
        {"offsets",QJsonObject{{"from",i},{"to",i+1}}},{"text","中"},
        {"tokens",QJsonArray{token("中",i,i+1)}}});
    write(json,QJsonDocument(QJsonObject{{"transcription",fragments}}).toJson());
    const auto chain=CaptionTiming::read(json,wavePath,8000);
    require(chain.error.isEmpty()&&chain.cues.size()==2 && merged(chain.cues)==QString(600,QChar(0x4e2d)) &&
        chain.cues[0].toObject()["toMs"]==512 && chain.cues[1].toObject()["fromMs"]==512 &&
        chain.unresolvedLong==2,"bounded fragment chain fallback preserves text/order");

    // Cancellation never returns a subset of a recognized transcript.
    write(json,valid);
    require(CaptionTiming::read(json,wavePath,8000,[]{return true;}).cues.isEmpty(),"cancel");
    // Separate high-width mixed scripts and escaped punctuation remain exact.
    const QString e1="Quote \"A203\" 到货。",e2="Order 742 ready today.";
    write(json,result(e1+e2,QJsonArray{token(e1,400,2950),token(e2,3650,7600)}));
    const auto mixed=CaptionTiming::read(json,wavePath,8000);
    require(mixed.cues.size()==2&&merged(mixed.cues)==e1+e2,"mixed language and escape preservation");
    write(json,QByteArray(16*1024*1024+1,'x'));
    require(!CaptionTiming::read(json,wavePath,8000).error.isEmpty(),"size limit");
    std::puts("caption timing: 22 conservative evidence scenarios passed");
}
