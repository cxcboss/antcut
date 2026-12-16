#pragma once
#include "filmrequest.h"
#include <QJsonArray>
#include <QJsonObject>

namespace FilmBoard {
// Resolve each option independently. A request for a new duration must not
// erase the last supplied script or silently enable narration again.
struct Brief {
    QString instruction, copy, title;
    bool draft=false, voice=true, captions=true, noTitle=false;
    int duration=0;
    QString verbatim() const { return draft ? QString{} : copy; }
};

inline QString controlsOnly(const QString &instruction,QString *lastTitle=nullptr) {
    static const QRegularExpression title(QStringLiteral(R"re((?:标题|片头)(?:为|写上|写|用|是|叫|文字|改成|改为|设为)?\s*[：:]?\s*[“「《"]([^”」》"\n]{1,30})[”」》"])re"));
    auto controls=instruction;
    auto titles=title.globalMatch(instruction);
    while(titles.hasNext()) {
        const auto m=titles.next();
        if(lastTitle)*lastTitle=m.captured(1);
        controls.replace(m.capturedStart(1),m.capturedLength(1),QString(m.capturedLength(1),' '));
    }
    return controls;
}

inline Brief briefFor(const QJsonObject &job) {
    Brief b;
    const auto options=job.value("filmOptions").toObject();
    b.voice=options.value("voice").toBool(true);
    b.captions=options.value("captions").toBool(true);
    b.duration=qBound(0,options.value("seconds").toInt(),7200)*1000;
    const auto consume=[&](const QString &text) {
        const auto [instruction,copy]=splitScript(text);
        if(!b.instruction.isEmpty())b.instruction+="\n";
        QString literal;
        const auto controls=controlsOnly(instruction,&literal);
        if(!literal.isEmpty()){b.title=literal;b.noTitle=false;}
        b.instruction+=controls;
        if(!copy.isEmpty()) {
            b.copy=copy;
            b.draft=editableDraft(controls);
        } else if(controls.contains(QRegularExpression("逐字朗读|照原文|原文照读|一字不改"))) b.draft=false;
        else if(controls.contains(QRegularExpression("允许改写|可以精简文案|可以改写文案"))) b.draft=true;

        static const QRegularExpression choices(QStringLiteral(
            "(不要|不加|无需|不用|取消|去掉|不做|禁止|别加|不需要|关闭|只加|仅加|只要|恢复|重新加|加上|添加|增加|需要|开启|改为|改成|保留|加)"
            "(?:再|做|生成|加|添加|任何|同步|一个|一段|上|配|的|自动){0,3}(旁白|配音|解说|字幕|标题|片头|包装|动效)|只保留原声|仅字幕|纯配音"));
        static const QRegularExpression negative("^(?:不|无|取消|去掉|禁止|别|关闭)");
        static const QRegularExpression reset("时长(?:改为|改成|用)?(?:自动|不限|自定)|不限时长|取消时长限制");
        auto it=choices.globalMatch(controls);
        while(it.hasNext()) {
            const auto m=it.next();
            const auto key=m.captured(2),verb=m.captured(1);
            const bool on=!negative.match(verb).hasMatch();
            const bool only=verb.startsWith("只")||verb.startsWith("仅");
            if(m.captured()=="只保留原声"){b.voice=false;b.noTitle=true;}
            else if(m.captured()=="仅字幕"){b.captions=true;b.voice=false;}
            else if(m.captured()=="纯配音"){b.voice=true;b.captions=false;}
            else if(key=="字幕"){b.captions=on;if(only){b.voice=false;b.noTitle=true;}}
            else if(key=="旁白"||key=="配音"||key=="解说"){b.voice=on;if(only){b.captions=false;b.noTitle=true;}}
            else b.noTitle=!on;
        }
        if(reset.match(controls).hasMatch())b.duration=0;
        if(const int ms=instructionDuration(controls,0);ms>0)b.duration=ms;
    };
    consume(job.value("prompt").toString());
    for(const auto &v:job.value("filmGuides").toArray())consume(v.toString());
    return b;
}
}
