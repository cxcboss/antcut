#pragma once
#include "rolecompositionplan.h"
#include "core/sourceunderstandingtimedtext.h"
#include <QFileInfo>
#include <QCryptographicHash>
#include <functional>

// Pure native shadow seam, not a route, grant issuer, or commit. Callers
// must independently issue the owner certificate, hold all selected files
// in the cancellable worker, prove current capture/catalog receipts and lease,
// and persist through a single durable CAS/receipt transaction. V1 unchanged.
namespace RoleCompositionPrep {
namespace P=RoleCompositionPlan;
namespace T=AuthoredTimedText;
struct Hooks {
    std::function<bool(const QJsonObject&grant,const QJsonObject&doc)> ownerCurrent;
    // Must be a trusted current quoted receipt and physical full-byte proof.
    // At the final transaction this must be a bounded held-file stamp/row
    // recheck, not fresh blocking I/O or a provider-supplied self-assertion.
    std::function<bool(const QJsonObject&asset,const QJsonObject&proof)> sourceCurrent;
    // Actual original held SRT bytes, no synthesized text/ASR replacement.
    std::function<QByteArray(const QJsonObject&asset)> heldTextBytes;
};
struct Prepared {
    QJsonObject shadow,authoredAssociations;
    QString error;
    explicit operator bool()const{return error.isEmpty()&&!shadow.isEmpty();}
};
inline QJsonObject baseRow(QString id,QString asset,QString role,qint64 start,qint64 in,qint64 duration,double gain){
    return {{"id",id},{"assetId",asset},{"track",role},{"startMs",start},{"inMs",in},{"durationMs",duration},{"volume",gain}};
}
inline QJsonObject captionRow(qint64 start,const T::Cue&c){
    auto r=baseRow({},{},"subtitle",start,0,c.interval.end-c.interval.start,1);
    r["color"]="#ffffff";r["outlineEnabled"]=true;r["outlineColor"]="#000000";r["outlineWidth"]=3;
    r["outlineJoin"]="round";r["backplate"]=false;r["text"]=c.literal;return r;
}
inline Prepared prepare(const QJsonObject&doc,const QJsonObject&grant,const Hooks&hook){
    const auto fail=[](const QString&s)->Prepared{return {{},{},s};};
    const auto schedule=P::validate(doc,grant);
    if(!schedule)return fail(schedule.error);
    if(!hook.ownerCurrent||!hook.sourceCurrent||!hook.heldTextBytes||!hook.ownerCurrent(grant,doc))
        return fail("owner_not_current");
    const auto sources=grant.value("sources").toObject();
    QHash<QString,QJsonObject> rows;
    for(const auto&v:doc.value("assets").toArray()){
        const auto a=v.toObject();rows.insert(a.value("id").toString(),a);
    }
    // Every role and its proof must be current; don't qualify/read unused assets.
    const auto sourceCurrent=[&](const QString&id){
        if(!sources.contains(id)||!rows.contains(id))return false;
        const auto a=rows.value(id),proof=sources.value(id).toObject();
        const QFileInfo f(a.value("path").toString());
        return f.isAbsolute()&&f.isFile()&&!f.isSymLink()&&hook.sourceCurrent(a,proof);
    };
    const auto current=[&](){
        if(!hook.ownerCurrent(grant,doc))return false;
        for(auto i=sources.constBegin();i!=sources.constEnd();++i)if(!sourceCurrent(i.key()))return false;
        return hook.ownerCurrent(grant,doc);
    };
    if(!current())return fail("source_not_current");
    const auto pictures=grant.value("pictures").toArray(),sounds=grant.value("audio").toArray(),
        captions=grant.value("captions").toArray();
    const auto canvas=grant.value("canvas").toObject();
    QJsonArray expected,nativeSegments;
    QList<QJsonObject> audioCommands;
    QList<T::Cue> nativeCues;
    QList<QJsonObject> cueProvenance;
    QList<qint64> cueTimelineStarts;
    QSet<QString> pictureAssets;
    for(auto v:pictures){
        const auto p=v.toObject();const auto id=p.value("assetId").toString();
        const auto in=p.value("sourceInMs").toInteger(),n=p.value("durationMs").toInteger(),at=p.value("timelineStartMs").toInteger();
        nativeSegments.append(QJsonObject{{"assetId",id},{"inMs",in},{"durationMs",n}});
        expected.append(baseRow({},id,"video",at,in,n,1));pictureAssets.insert(id);
    }
    for(auto v:sounds){
        const auto a=v.toObject();const auto id=a.value("assetId").toString(),track=a.value("track").toString();
        const auto in=a.value("sourceInMs").toInteger(),n=a.value("durationMs").toInteger(),at=a.value("timelineStartMs").toInteger();
        const auto gain=a.value("gain").toDouble();
        audioCommands.append(QJsonObject{{"assetId",id},{"track",track},{"startMs",at},{"inMs",in},{"durationMs",n},{"volume",gain}});
        expected.append(baseRow({},id,track,at,in,n,gain));
    }
    bool epochOk=false;const auto epoch=grant.value("epoch").toString().toULongLong(&epochOk);
    if(!epochOk)return fail("owner_epoch");
    for(auto v:captions){
        const auto text=v.toObject();const auto id=text.value("assetId").toString();
        const auto row=rows.value(id);const auto proof=sources.value(id).toObject();
        const auto offset=text.value("timelineOffsetMs").toInteger(),end=text.value("maxCueEndMs").toInteger();
        if(QFileInfo(row.value("path").toString()).suffix().compare("srt",Qt::CaseInsensitive)!=0||!current())
            return fail("caption_source");
        const auto bytes=hook.heldTextBytes(row);const auto sha=QByteArray::fromHex(proof.value("contentId").toString().toLatin1());
        if(bytes.isEmpty()||bytes.size()>T::maxFileBytes||sha.size()!=32||
           QCryptographicHash::hash(bytes,QCryptographicHash::Sha256)!=sha||!sourceCurrent(id))return fail("caption_bytes");
        const T::Binding binding{grant.value("project").toString(),id,proof.value("rowHash").toString(),epoch,sha};
        const auto parsed=T::parse(bytes,binding,[&](const auto&b){return b==binding&&current()?T::Currentness::Current:T::Currentness::Stale;});
        if(parsed.status!=T::Status::Ok||!parsed.receipt||parsed.receipt->maxCueEndMs()!=end||
           parsed.receipt->cueCount()!=text.value("cueCount").toInteger())return fail("caption_receipt");
        const auto q=T::query(*parsed.receipt,binding,{{0,end},{0,end},{}},
            [&](const auto&b,const auto&r){return b==binding&&r.allowed.start==0&&r.allowed.end==end&&r.requested.start==0&&
                r.requested.end==end&&r.lexical.isEmpty()&&current()?T::Status::Ok:T::Status::Stale;});
        if(q.status!=T::Status::Ok||q.cues.size()!=parsed.receipt->cueCount()||q.overlapPresent)return fail("caption_scope");
        qint64 first=end;
        for(const auto&c:q.cues){
            if(c.literal.isEmpty()||c.literal!=c.literal.trimmed()||
               !P::interval(c.interval.start,c.interval.end-c.interval.start,end))return fail("caption_literal");
            first=qMin(first,c.interval.start);const auto at=offset+c.interval.start;
            nativeCues.append(c);cueTimelineStarts.append(at);expected.append(captionRow(at,c));
            cueProvenance.append(QJsonObject{{"assetId",id},{"rowHash",proof.value("rowHash")},{"contentId",proof.value("contentId")},
                {"receipt",proof.value("receipt")},{"ordinal",qint64(c.ordinal)},{"authoredIndex",qint64(c.authoredIndex)},
                {"sourceStartMs",c.interval.start},{"sourceEndMs",c.interval.end},{"timelineOffsetMs",offset},{"timelineStartMs",at}});
        }
        if(first!=text.value("firstCueMs").toInteger())return fail("caption_first");
    }
    QJsonObject shadow=doc,wantedDoc=doc;
    const auto resize=canvas.value("resizeDimensions").toBool(),fixFPS=canvas.value("fixFPS").toBool();
    try{
        if(resize||fixFPS){
            QJsonObject params;
            if(resize){params["width"]=canvas.value("width");params["height"]=canvas.value("height");
                wantedDoc["width"]=canvas.value("width");wantedDoc["height"]=canvas.value("height");}
            const bool follows=wantedDoc.value("fpsAutomatic").toBool(!wantedDoc.value("formatManual").toBool());
            params["fpsAutomatic"]=!fixFPS&&follows;wantedDoc["fpsAutomatic"]=!fixFPS&&follows;
            if(fixFPS){params["fps"]=canvas.value("fps");wantedDoc["fps"]=canvas.value("fps");}
            wantedDoc["formatManual"]=true;
            Edit::apply(shadow,"resize",params);
        }
        Edit::apply(shadow,"assembleVideo",{{"segments",nativeSegments}});
        for(const auto&a:audioCommands)Edit::apply(shadow,"addClip",a);
        for(qsizetype i=0;i<nativeCues.size();++i){
            const auto&c=nativeCues.at(i);
            Edit::apply(shadow,"subtitle",{{"text",c.literal},{"startMs",cueTimelineStarts.at(i)},{"durationMs",c.interval.end-c.interval.start}});
        }
    }catch(...){return fail("native_rejected");}
    // Independently model only native automatic source-rate policy. A dimension
    // change cannot silently force a rate or disable the user's existing policy.
    if(wantedDoc.value("fpsAutomatic").toBool(!wantedDoc.value("formatManual").toBool())){
        int first=0,selected=0;
        for(auto v:doc.value("assets").toArray()){
            const auto a=v.toObject();if(a.value("kind")!="video")continue;
            const auto rate=a.value("fps").toDouble();if(!std::isfinite(rate)||rate<1)continue;
            const auto fps=qRound(qMin(120.,rate));if(!first)first=fps;
            if(pictureAssets.contains(a.value("id").toString()))selected=qMax(selected,fps);
        }
        if(first||selected)wantedDoc["fps"]=selected?selected:first;
    }
    const auto actual=shadow.value("clips").toArray();
    if(actual.size()!=expected.size())return fail("native_row_count");
    QSet<QString> newIds;QJsonObject associations;
    for(qsizetype i=0;i<actual.size();++i){
        const auto a=actual.at(i).toObject();auto want=expected.at(i).toObject();const auto id=a.value("id").toString();
        if(id.isEmpty()||newIds.contains(id)||rows.contains(id))return fail("native_row_identity");
        newIds.insert(id);want["id"]=id;
        if(a!=want)return fail("native_row_difference");
        const auto cueIndex=i-pictures.size()-sounds.size();
        if(cueIndex>=0)associations[id]=cueProvenance.at(cueIndex);
    }
    wantedDoc["clips"]=actual;
    if(shadow!=wantedDoc||Edit::filmEnd(shadow)!=grant.value("totalMs").toInteger()||
       !Edit::videoGaps(shadow).isEmpty()||!current())return fail("native_document_difference");
    return {shadow,associations,{}};
}
}
