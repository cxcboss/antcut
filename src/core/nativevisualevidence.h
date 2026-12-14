#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <QList>

// Versioned native frame measurement, independent of speech-study mode.
// A provider can enrich descriptions but cannot supply this native proof.
// The caller establishes actual source identity and range authorization;
// this predicate checks the worker's bounded measurement and cache shape.
namespace NativeVisualEvidence {
inline constexpr int version=1;
inline bool knownTone(const QString &tone) {
    static const QStringList known{"暗色","浅色","灰色","暖黄色","暖红色","绿色","蓝色"};
    return known.contains(tone);
}
inline bool workerSource(const QString &source) {
    return source==QStringLiteral("Apple Vision · 本地抽帧")||
        source.startsWith(QStringLiteral("AVFoundation + "))||
        source.startsWith(QStringLiteral("FFmpeg + "));
}
inline bool current(const QJsonObject &data,const QJsonArray &ranges) {
    if(data.value("nativeVisualEvidenceVersion")!=version||
       data.value("nativeVisualRanges")!=ranges||ranges.isEmpty()||
       !workerSource(data.value("source").toString()))return false;
    const auto frames=data.value("segments").toArray();
    if(frames.isEmpty())return false;
    QList<bool> coverage(ranges.size(),false);
    for(auto v:frames){
        const auto f=v.toObject();
        const auto start=f.value("startMs").toInteger(-1),end=f.value("endMs").toInteger(-1),
            sample=f.value("sampleMs").toInteger(-1);
        if(start<0||end<=start||sample<start||sample>=end||
           !knownTone(f.value("tone").toString()))return false;
        bool bounded=false;
        for(qsizetype i=0;i<ranges.size();++i){
            const auto range=ranges.at(i).toObject();
            const auto a=range.value("startMs").toInteger(-1),b=range.value("endMs").toInteger(-1);
            if(a>=0&&b>a&&a<=start&&end<=b){coverage[i]=true;bounded=true;}
        }
        if(!bounded)return false;
    }
    for(bool found:coverage)if(!found)return false;
    return true;
}
}
