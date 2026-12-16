#pragma once
#include <QJsonObject>
#include <QJsonArray>
#include <QTextBoundaryFinder>

namespace ReferenceCaptions {
// A measured line is a reading-length preference, not a fixed source resolution.
inline QJsonArray lines(const QString &text,const QJsonObject &style,const QJsonObject &doc) {
    const int typical = style["referenceStudy"].toObject()["medianCaptionChars"].toInt();
    const auto look = style["captionStyle"].toObject();
    const double width=qMax(1.,doc["width"].toDouble(1080));
    const double edge=qMin(width,qMax(1.,doc["height"].toDouble(1920)));
    const double px=qMax(1.,look["fontSizeRatio"].toDouble(look["fontSize"].toDouble(48)/edge)*edge);
    const double x=look["captionX"].toDouble(.5);
    const int capacity=qBound(4,int((qMin(x,1-x)*2-.13)*width/px),36);
    const int limit=typical>0?qBound(4,typical+2,capacity):22;
    QJsonArray parts;
    QTextBoundaryFinder boundaries(QTextBoundaryFinder::Grapheme,text);
    int start=0;
    while(start<text.size()){
        boundaries.setPosition(start);
        int stop=start,space=-1;
        for(int n=0;n<limit;++n){
            const auto next=boundaries.toNextBoundary();
            if(next<0)break;
            stop=int(next);
            const auto ch=text[stop-1];
            if(ch.isSpace())space=stop;
            if(stop-start>=4&&QStringLiteral("。！？；，、,.!?\n").contains(ch))break;
        }
        if(stop<=start)break;
        if(stop<text.size()&&space>start+limit/2&&text.at(stop).isLetter()&&text.at(stop-1).isLetter())stop=space;
        while(stop<text.size()&&QStringLiteral("。！？；，、,.!?…”」").contains(text[stop]))++stop;
        const auto piece=text.mid(start,stop-start);
        if(!piece.trimmed().isEmpty()){
            if(!parts.isEmpty()&&piece.trimmed().size()<=2&&parts.last().toString().size()+piece.size()<=capacity&&
               !QStringLiteral("。！？；!?").contains(parts.last().toString().back()))
                parts[parts.size()-1]=parts.last().toString()+piece;
            else parts.append(piece);
        }else if(!parts.isEmpty())parts[parts.size()-1]=parts.last().toString()+piece;
        start=stop;
    }
    return parts;
}

// Snap only untimed, user-supplied caption copy to nearby editorial cuts.
// Never move transcription or narration timecodes.
inline QList<qint64> boundaries(const QJsonArray &lines,qint64 start,qint64 duration,const QList<qint64> &cuts){
    qint64 total=0;
    for(const auto &line:lines)total+=qMax(1,int(line.toString().size()));
    QList<qint64> times{start};
    if(!total||duration<700*lines.size())return {};
    const auto freeMs=duration-500*lines.size();
    qint64 elapsed=0;
    for(int i=0;i+1<lines.size();++i){
        elapsed+=qMax(1,int(lines[i].toString().size()));
        const auto lo=times.last()+500;
        const auto hi=start+duration-500*(lines.size()-i-1);
        auto target=qBound<qint64>(lo,start+duration*elapsed/total,hi);
        if(freeMs<duration/3)target=qBound<qint64>(lo,start+500*(i+1)+freeMs*elapsed/total,hi);
        auto chosen=target;
        qint64 best=451;
        for(auto cut:cuts){
            const auto distance=qAbs(cut-target);
            if(cut>=lo&&cut<=hi&&distance<best){best=distance;chosen=cut;}
        }
        times<<chosen;
    }
    times<<start+duration;
    return times;
}
}
