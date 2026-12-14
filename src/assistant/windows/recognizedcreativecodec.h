#pragma once
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSet>
#include <QRegularExpression>
#include <cmath>

// Source-only isolated worker response codec; never dispatched by itself.
namespace RecognizedCreativeCodec {
inline bool keys(const QJsonObject&o,const QSet<QString>&required,const QSet<QString>&optional={}){
    for(auto k:required)if(!o.contains(k))return false;
    for(auto i=o.begin();i!=o.end();++i)if(!required.contains(i.key())&&!optional.contains(i.key()))return false;
    return true;
}
inline qint64 integer(const QJsonValue&v,qint64 cap){
    if(!v.isDouble())return -1;
    const auto d=v.toDouble();return std::isfinite(d)&&std::floor(d)==d&&d>=0&&d<=double(cap)?qint64(d):-1;
}
inline bool opaque(const QJsonValue&v){
    return v.isString()&&v.toString().size()<=128&&QRegularExpression("^[A-Za-z0-9_-]+$").match(v.toString()).hasMatch();
}
inline bool nonce(const QJsonValue&v){return v.isString()&&QRegularExpression("^d[0-9a-f]{32}$").match(v.toString()).hasMatch();}
inline bool uses(const QJsonValue&v,bool required){
    if(!v.isArray()||v.toArray().size()>16||(required&&v.toArray().isEmpty()))return false;
    QSet<QString> seen;
    for(auto item:v.toArray()){
        const auto row=item.toObject();const auto kind=row.value("kind").toString();const auto ordinal=integer(row.value("ordinal"),4095);
        const auto ref=kind+":"+QString::number(ordinal);
        if(!keys(row,{"kind","ordinal"})||(kind!="frame"&&kind!="speech")||ordinal<0||seen.contains(ref))return false;
        seen.insert(ref);
    }
    return true;
}
inline bool requestBrief(const QJsonObject&brief,const QJsonObject&hard){
    const auto bound=[](const QJsonObject&o,const QString&lo,const QString&hi,int max,int min,bool approximate=false){
        const auto a=integer(o.value(lo),max),b=integer(o.value(hi),max);
        return keys(o,{lo,hi},approximate?QSet<QString>{"approximate"}:QSet<QString>{})&&a>=min&&b>=a&&
          (!o.contains("approximate")||o.value("approximate").isBool());};
    const auto txt=[](const QJsonValue&v){return v.isString()&&!v.toString().trimmed().isEmpty()&&v.toString().size()<=1024;};
    if(!keys(brief,{"version","goal","slots","before"})||integer(brief.value("version"),1)!=1||!txt(brief.value("goal"))||
       !brief.value("slots").isArray()||brief.value("slots").toArray().size()>8||
       !brief.value("before").isArray()||brief.value("before").toArray().size()>56||
       !keys(hard,{"noExport"},{"totalDuration","shotCount","shotDuration","sourceDuration","coverage","perSourceCount","importedSourceCount","headTrim",
         "orderPolicy","noAdditions","requiredSources","sourceOrder","relativeSources"})||hard.value("noExport")!=true)return false;
    QSet<QString> ids,pairs;
    for(auto v:brief.value("slots").toArray()){
        const auto row=v.toObject();const auto id=row.value("slot").toString();
        if(!keys(row,{"slot","predicate","duration"})||!opaque(row.value("slot"))||ids.contains(id)||!txt(row.value("predicate"))||
           !bound(row.value("duration").toObject(),"min","max",30000,250))return false;
        ids.insert(id);
    }
    for(auto v:brief.value("before").toArray()){
        const auto row=v.toObject();const auto a=row.value("before").toString(),b=row.value("after").toString(),pair=a+":"+b;
        if(!keys(row,{"before","after"})||a==b||!ids.contains(a)||!ids.contains(b)||pairs.contains(pair))return false;
        pairs.insert(pair);
    }
    for(auto k:{"totalDuration","shotDuration","sourceDuration"})if(hard.contains(k)&&
        !bound(hard.value(k).toObject(),"minMs","maxMs",QString(k)=="totalDuration"?120000:30000,250,true))return false;
    for(auto k:{"shotCount","perSourceCount"})if(hard.contains(k)&&!bound(hard.value(k).toObject(),"min","max",8,1))return false;
    if(hard.contains("headTrim")&&integer(hard.value("headTrim"),30000)<250)return false;
    if(hard.contains("importedSourceCount")&&integer(hard.value("importedSourceCount"),8)<1)return false;
    if(hard.contains("coverage")&&hard.value("coverage")!="each"&&hard.value("coverage")!="oneEach")return false;
    if(hard.contains("orderPolicy")&&hard.value("orderPolicy")!="imported"&&hard.value("orderPolicy")!="collection")return false;
    if(hard.contains("noAdditions")){
        const QSet<QString> allowed{"forbidNewMusic","forbidNewVoice","forbidNewCaption","forbidNewTransition","forbidNewEffect","forbidNewSticker"};
        if(!hard.value("noAdditions").isArray())return false;QSet<QString> seen;
        for(auto v:hard.value("noAdditions").toArray()){const auto x=v.toString();if(!allowed.contains(x)||seen.contains(x))return false;seen.insert(x);}
    }
    return true;
}
inline bool sourceBindings(const QJsonObject&hard,const QSet<QString>&aliases){
    if(hard.contains("importedSourceCount")&&integer(hard.value("importedSourceCount"),8)!=aliases.size())return false;
    for(auto k:{"requiredSources","sourceOrder","relativeSources"})if(hard.contains(k)){
        if(!hard.value(k).isArray()||hard.value(k).toArray().isEmpty())return false;
        QSet<QString> seen;
        for(auto v:hard.value(k).toArray()){const auto x=v.toString();if(!aliases.contains(x)||seen.contains(x))return false;seen.insert(x);}
        if(QString(k)!="relativeSources"&&seen!=aliases)return false;
    }
    return hard.contains("coverage")==hard.contains("requiredSources")&&hard.contains("orderPolicy")==hard.contains("sourceOrder");
}
// Caller MUST first use the existing duplicate-key/size/depth checked
// suPlanObject parser on raw bytes, never plain QJsonDocument parsing.
inline QJsonObject validate(const QJsonObject&root,const QString&expectedNonce,bool review){
    if(!nonce(expectedNonce)||integer(root.value("version"),1)!=1)return {};
    if(review){
        const QSet<QString> states{"supported","uncertain","contradicted"};
        if(!keys(root,{"version","review","goal","clips"})||root.value("review")!=expectedNonce||
           !states.contains(root.value("goal").toString())||!root.value("clips").isArray())return {};
        const auto rows=root.value("clips").toArray();if(rows.isEmpty()||rows.size()>8)return {};
        QSet<QString> seen;
        for(auto v:rows){
            const auto row=v.toObject();const auto clip=row.value("clip").toString(),state=row.value("verdict").toString();
            if(!keys(row,{"clip","verdict","evidenceUses"})||!opaque(row.value("clip"))||seen.contains(clip)||
               !states.contains(state)||!uses(row.value("evidenceUses"),state!="uncertain"))return {};
            seen.insert(clip);
        }
    }else{
        if(!keys(root,{"version","dispatch","segments"})||root.value("dispatch")!=expectedNonce||!root.value("segments").isArray())return {};
        const auto rows=root.value("segments").toArray();if(rows.isEmpty()||rows.size()>8)return {};
        qint64 total=0;
        for(auto v:rows){
            const auto row=v.toObject();const auto a=integer(row.value("inMs"),604800000),n=integer(row.value("durationMs"),30000);
            if(!keys(row,{"sourceAlias","inMs","durationMs","evidenceUses"},{"slot"})||!opaque(row.value("sourceAlias"))||
                (row.contains("slot")&&!opaque(row.value("slot")))||a<0||n<250||a>604800000-n||
                total>120000-n||!uses(row.value("evidenceUses"),true))return {};
            total+=n;
        }
    }
    return root;
}
}
