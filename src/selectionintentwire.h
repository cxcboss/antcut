#pragma once
#include <QJsonArray>
#include <QJsonObject>
#include <QHash>
#include <QStringList>
#include <QSet>
#include <QRegularExpression>
#include <cmath>
#include <initializer_list>

// Closed wire for explicit chosen sources only. No names, receipts, media
// observations, native commands, auth or project identity. This type never
// grants write/source observation authority. The named-span W51 contract is
// deliberately different and must not be silently populated with fake spans.
namespace SelectionIntentWire {
inline constexpr int maxSources=8,maxSlots=24,maxUnknowns=48,maxText=4096,maxBytes=32768;
inline bool keys(const QJsonObject&o,std::initializer_list<const char*> list){
    if(o.size()!=qsizetype(list.size()))return false;
    for(auto k:list)if(!o.contains(k))return false;
    return true;
}
inline bool number(const QJsonValue&v,qint64 lo,qint64 hi){
    return v.isDouble()&&std::isfinite(v.toDouble())&&std::floor(v.toDouble())==v.toDouble()&&v.toDouble()>=double(lo)&&v.toDouble()<=double(hi);
}
inline bool alias(const QJsonValue&v,QChar prefix){
    static const QRegularExpression re(QStringLiteral("^[TSR][0-9A-F]{32}$"));
    const auto s=v.toString();return v.isString()&&s.startsWith(prefix)&&re.match(s).hasMatch();
}
struct Shape {
    QString turn; QHash<QString,QString> kinds,sourceByRef;QHash<QString,qint64> durations;
    explicit operator bool()const{return !turn.isEmpty()&&!kinds.isEmpty()&&!sourceByRef.isEmpty();}
};
inline Shape inspect(const QJsonObject&p){
    if(!keys(p,{"version","mode","turn","writeAuthority","sourceEvidence","intentText","sources","slots"})||
       !number(p.value("version"),1,1)||p.value("mode")!="selection_only"||p.value("writeAuthority")!=false||
       !p.value("writeAuthority").isBool()||p.value("sourceEvidence")!="not_qualified"||!alias(p.value("turn"),u'T')||
       !p.value("intentText").isString()||p.value("intentText").toString().trimmed().isEmpty()||
       p.value("intentText").toString().size()>maxText||!p.value("sources").isArray()||!p.value("slots").isArray())return {};
    Shape s; s.turn=p.value("turn").toString();
    auto sources=p.value("sources").toArray(),slotRows=p.value("slots").toArray();
    if(sources.isEmpty()||sources.size()>maxSources||slotRows.isEmpty()||slotRows.size()>maxSlots)return {};
    for(auto v:sources){
        if(!v.isObject())return {};
        const auto row=v.toObject();const auto id=row.value("source").toString(),kind=row.value("kind").toString();
        if(!keys(row,{"source","kind","durationMs"})||!alias(row.value("source"),u'S')||
           s.kinds.contains(id)||!QStringList{"video","audio","subtitle"}.contains(kind)||
           !(number(row.value("durationMs"),1,86400000)||(kind=="subtitle"&&row.value("durationMs").isNull())))return {};
        s.kinds[id]=kind;s.durations[id]=row.value("durationMs").toInteger(0);
    }
    QHash<QString,int> slotsBySource;
    for(auto v:slotRows){
        if(!v.isObject())return {};
        auto row=v.toObject();auto ref=row.value("ref").toString(),source=row.value("source").toString();
        if(!keys(row,{"ref","source"})||!alias(row.value("ref"),u'R')||
           !s.kinds.contains(source)||s.sourceByRef.contains(ref)||++slotsBySource[source]>3)return {};
        s.sourceByRef[ref]=source;
    }
    if(slotsBySource.size()!=s.kinds.size())return {};
    for(auto n:slotsBySource)if(n!=3)return {};
    return s;
}
inline bool candidate(const Shape&s,const QJsonObject&p){
    if(!s||!keys(p,{"version","turn","kind","occurrences","unknowns"})||
       !number(p.value("version"),1,1)||p.value("turn")!=s.turn||
       !QStringList{"proposed","clarify","unsupported"}.contains(p.value("kind").toString())||
       !p.value("occurrences").isArray()||!p.value("unknowns").isArray())return false;
    auto rows=p.value("occurrences").toArray(),unknowns=p.value("unknowns").toArray();
    if(rows.size()>maxSlots||unknowns.size()>maxUnknowns)return false;
    QSet<QString> seen,missing,declared;QHash<QString,QString> edges;
    for(auto v:rows){
        if(!v.isObject())return false;
        auto r=v.toObject();auto ref=r.value("ref").toString(),source=r.value("source").toString(),role=r.value("role").toString();
        if(!keys(r,{"ref","source","role","sourceStartMs","sourceEndMs","timelineMs","eventRef"})||
           !s.sourceByRef.contains(ref)||seen.contains(ref)||s.sourceByRef.value(ref)!=source)return false;
        seen.insert(ref);auto k=s.kinds.value(source);
        if(!(r.value("role").isNull()||(k=="video"&&role=="video")||(k=="subtitle"&&role=="subtitle")||
             (k=="audio"&&QStringList{"voice","effect","music","source_audio"}.contains(role))))return false;
        if(r.value("role").isNull())missing.insert(ref+":role");
        auto a=r.value("sourceStartMs"),b=r.value("sourceEndMs"),at=r.value("timelineMs"),event=r.value("eventRef");
        if(a.isNull()&&b.isNull())missing.insert(ref+":sourceRange");
        else if(!number(a,0,s.durations.value(source)-1)||!number(b,a.toInteger()+1,s.durations.value(source)))return false;
        if(at.isNull())missing.insert(ref+":timeline");
        else if(!number(at,0,86400000))return false;
        if(!event.isNull()){
            auto target=event.toString();
            if(!event.isString()||target==ref||!s.sourceByRef.contains(target)||!at.isNull())return false;
            edges.insert(ref,target);missing.insert(ref+":eventTime");
        }
    }
    for(auto it=edges.begin();it!=edges.end();++it){
        if(!seen.contains(it.value()))return false;
        QSet<QString> chain;auto at=it.key();
        while(edges.contains(at)){if(chain.contains(at))return false;chain.insert(at);at=edges.value(at);}
    }
    // Unlike named literal occurrences, unused potential slots are not
    // omissions. An explicit top-level unknown explains an empty/unsupported
    // proposal without inventing a native source or an arbitrary question.
    for(auto v:unknowns){
        if(!v.isObject())return false;
        auto r=v.toObject();auto ref=r.value("ref").toString(),field=r.value("field").toString();
        if(!keys(r,{"ref","field"}))return false;
        if(r.value("ref").isNull()){
            if((field!="selection"&&field!="goal"&&field!="unsupported")||
               p.value("kind")=="proposed"||(field=="unsupported"&&p.value("kind")!="unsupported")||
               declared.contains("@:"+field))return false;
            declared.insert("@:"+field);continue;
        }
        auto key=ref+":"+field;
        if(!missing.contains(key)||declared.contains(key))return false;
        declared.insert(key);
    }
    for(auto k:missing)if(!declared.contains(k))return false;
    if(p.value("kind")=="proposed")return !rows.isEmpty()&&missing.isEmpty()&&unknowns.isEmpty();
    return !unknowns.isEmpty();
}
}
