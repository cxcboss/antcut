#pragma once
#include "selectedreviewacquisition.h"
#include <QColorSpace>

// Closed selected-only semantic observation contract. No provider dispatch,
// Store write, authority inference, render proof, or product registration.
namespace SelectedReviewObservation {
namespace A=SelectedReviewAcquisition;
namespace P=A::P;
namespace E=MultimodalEvidence;
namespace K=RecognizedCreativeContract;
namespace C=SourceUnderstandingCatalog;
inline constexpr auto flag="ANTCUT_SELECTED_REVIEW_OBSERVATION_ENABLE";
inline constexpr qsizetype maxResponse=262144,maxWire=12*1024*1024;
struct Permit {
    QString project,job,owner,step,bindingHash,nativeReceiptHash,recordHash,postProof,scopeHash,routeHash,modelHash,authorizationHash;
    QString purpose;quint64 epoch=0;int additionalFrames=0;
    bool explicitlyAuthorized=false;
};
inline QJsonObject permitIdentity(const Permit&p){return {{"version",1},{"project",p.project},{"job",p.job},{"owner",p.owner},{"step",p.step},
    {"bindingHash",p.bindingHash},{"nativeReceiptHash",p.nativeReceiptHash},{"recordHash",p.recordHash},{"postProof",p.postProof},{"scopeHash",p.scopeHash},{"routeHash",p.routeHash},{"modelHash",p.modelHash},
    {"authorizationHash",p.authorizationHash},{"purpose",p.purpose},{"epoch",qint64(p.epoch)},{"additionalFrames",p.additionalFrames}};}
inline QString scopeHash(const A::Selection&s){
    QJsonArray rows;
    for(const auto&g:s.groups){QJsonArray cells;for(const auto&c:g.cells)cells.append(P::cellJson(c));
        rows.append(QJsonObject{{"clip",g.clip},{"asset",g.asset},{"sourceDigest",g.digest},{"profileHash",g.profileHash},
            {"startMs",g.begin},{"endMs",g.end},{"clockNumerator",g.timeNumerator},{"clockDenominator",g.timeDenominator},{"cells",cells}});}
    return C::hash({{"version",1},{"actualBindingHash",s.bindingHash},{"groups",rows}});
}
using PermitCurrent=std::function<bool(const QJsonObject&)>;
using TransportCurrent=std::function<bool(const QJsonObject&)>;
inline bool permitShape(const Permit&p,const A::Selection&s){
    return !p.project.isEmpty()&&!p.job.isEmpty()&&!p.owner.isEmpty()&&!p.step.isEmpty()&&p.explicitlyAuthorized&&p.purpose=="selected_review_observation"&&p.project==s.project&&p.job==s.job&&p.owner==s.owner&&p.step==s.step&&
        p.bindingHash==s.bindingHash&&p.nativeReceiptHash==s.nativeReceiptHash&&p.recordHash==s.recordHash&&p.postProof==s.postProof&&p.scopeHash==scopeHash(s)&&p.epoch==s.epoch&&p.epoch>0&&p.epoch<=P::maxTicks&&
        P::digest(p.bindingHash)&&P::digest(p.nativeReceiptHash)&&P::digest(p.recordHash)&&P::digest(p.postProof)&&P::digest(p.scopeHash)&&P::digest(p.authorizationHash)&&P::digest(p.routeHash)&&P::digest(p.modelHash)&&
        p.additionalFrames>0&&p.additionalFrames<=A::E::maxNewFrames;
}
inline QJsonObject timestamp(qint64 pts,qint64 n,qint64 d){return {{"status","exact"},{"pts",pts},{"timeBaseNumerator",n},{"timeBaseDenominator",d}};}
inline QJsonObject normalizedClock(const A::Group&g,const P::Point&p){
    if(!A::profileClock(g,p)||p.pts>P::maxTicks||p.numerator>1000000000||p.denominator>1000000000||g.timeNumerator>1000000000||g.timeDenominator>1000000000||
       p.sampleMs<p.cell.begin||p.sampleMs>=p.cell.end||p.sampleMs<g.begin||p.sampleMs>=g.end)return {};
    constexpr auto cap=std::numeric_limits<qint64>::max();
    if(p.pts>cap/p.numerator/1000)return {};
    const auto scaled=p.pts*p.numerator*1000;
    if(scaled/p.denominator!=p.sampleMs||p.cell.begin>cap/p.denominator||p.cell.end>cap/p.denominator||
       scaled<p.cell.begin*p.denominator||scaled>=p.cell.end*p.denominator)return {};
    const auto ticks=p.pts*p.numerator*g.timeDenominator/(p.denominator*g.timeNumerator);
    if(ticks>P::maxTicks)return {};
    const auto t=timestamp(ticks,g.timeNumerator,g.timeDenominator);
    return SourceUnderstandingSlice::frameTimeCurrent({{"sampleMs",p.sampleMs},{"timestamp",t}})?t:QJsonObject{};
}
// Rewrite only the bounded JPEG marker envelope. Copy coding-table, frame,
// scan, entropy byte-stuffing and restart bytes exactly. APP0..APP15 and COM
// payloads (including JFIF thumbnails, EXIF, ICC and Photoshop) are stripped,
// not interpreted. No re-encoding or pixel substitution. Structural SOI/EOI
// must be single and exact; embedded marker bytes inside stripped metadata
// are not structural images and cannot reach transport.
inline QByteArray jpegRewrite(const QByteArray&b,bool stripMetadata,bool *declaredIcc=nullptr){
    if(declaredIcc)*declaredIcc=false;
    if(b.size()<4||b.size()>P::maxJpeg||!b.startsWith(QByteArray::fromHex("ffd8"))||!b.endsWith(QByteArray::fromHex("ffd9")))return {};
    QByteArray out=b.left(2);out.reserve(b.size());
    qsizetype i=2;bool inScan=false,hasFrame=false,hasScan=false;
    while(i<b.size()){
        if(inScan){
            const auto next=b.indexOf(char(0xff),i);
            if(next<0)return {};
            out.append(b.constData()+i,next-i);i=next;
        }
        const auto marker=i;
        if(uchar(b[i++])!=0xff)return {};
        while(i<b.size()&&uchar(b[i])==0xff)++i;
        if(i>=b.size())return {};const auto m=uchar(b[i++]);
        if(inScan&&(m==0x00||(m>=0xd0&&m<=0xd7))){
            if(m==0x00&&i-marker!=2)return {}; // exact stuffed entropy byte
            out.append(b.constData()+marker,i-marker);continue;
        }
        if(m==0xd9){
            if(!hasFrame||!hasScan||i!=b.size()||i-marker!=2)return {};
            out.append(b.constData()+marker,i-marker);return out;
        }
        inScan=false;
        if(m==0xd8||m==0x00||(m>=0xd0&&m<=0xd7)||i+2>b.size())return {};
        const qsizetype len=(uchar(b[i])<<8)|uchar(b[i+1]);
        if(len<2||len>b.size()-i)return {};
        const bool metadata=(m>=0xe0&&m<=0xef)||m==0xfe;
        if(metadata){
            if(!stripMetadata)return {};
            if(declaredIcc&&m==0xe2&&len>=14&&b.mid(i+2,12)==QByteArray("ICC_PROFILE\0",12))*declaredIcc=true;
            i+=len;continue;
        }
        // Only non-hierarchical baseline/extended/progressive coding markers.
        if(m!=0xc0&&m!=0xc1&&m!=0xc2&&m!=0xc4&&m!=0xdb&&m!=0xdd&&m!=0xda)return {};
        if(m==0xc0||m==0xc1||m==0xc2){if(hasFrame||hasScan)return {};hasFrame=true;}
        if(m==0xda){if(!hasFrame)return {};hasScan=true;inScan=true;}
        i+=len;out.append(b.constData()+marker,i-marker);
    }
    return {}; // no exact structural EOI
}
inline bool cleanJpeg(const QByteArray&b){return !b.isEmpty()&&jpegRewrite(b,false)==b;}
struct DecodedIdentity {QSize dimensions;QString rgbHash;};
inline std::optional<DecodedIdentity> decodedIdentity(const QByteArray&bytes,bool managedDisplay=false,bool requireIcc=false){
    if(bytes.isEmpty()||bytes.size()>P::maxJpeg)return {};
    QBuffer buf;buf.setData(bytes);if(!buf.open(QIODevice::ReadOnly))return {};
    QImageReader reader(&buf,"JPEG");reader.setAutoTransform(managedDisplay);const auto header=reader.size();
    if(header.width()<1||header.height()<1||header.width()>448||header.height()>448)return {};
    auto image=reader.read();if(image.isNull())return {};
    if(managedDisplay){
        // The captured canonical RGB is un-managed (existing adapter). In
        // addition, verify orientation and color-managed sRGB presentation;
        // stripped ICC/EXIF must not change what the provider would see.
        if(requireIcc&&!image.colorSpace().isValid())return {};
        if(image.colorSpace().isValid()){
            const QColorSpace srgb(QColorSpace::SRgb);image.convertToColorSpace(srgb);
            if(image.isNull()||image.colorSpace()!=srgb)return {};
        }
    }else if(image.size()!=header)return {};
    image=image.convertToFormat(QImage::Format_RGB888);const auto size=image.size();
    if(image.isNull()||size.width()<1||size.height()<1||size.width()>448||size.height()>448)return {};
    QCryptographicHash h(QCryptographicHash::Sha256);h.addData(QByteArray::number(size.width())+"x"+QByteArray::number(size.height())+"|RGB888|");
    for(int y=0;y<size.height();++y)h.addData(QByteArrayView(reinterpret_cast<const char*>(image.constScanLine(y)),size.width()*3));
    return DecodedIdentity{size,QString::fromLatin1(h.result().toHex())};
}
struct TransportImage {QByteArray bytes;QString jpegHash;};
inline std::optional<TransportImage> sanitizeCapture(const P::Point&p){
    if(!p.exact||p.jpeg.isEmpty()||p.jpeg.size()>P::maxJpeg||!P::digest(p.jpegHash)||!P::digest(p.pixelHash)||P::sha(p.jpeg)!=p.jpegHash)return {};
    bool declaredIcc=false;const auto stripped=jpegRewrite(p.jpeg,true,&declaredIcc);
    // Retain the strict transport validator. Two independent decodes of the
    // original and stripped representations must match the actual captured
    // canonical RGB digest and geometry exactly; ICC changes are not waived.
    if(!cleanJpeg(stripped))return {};
    const auto original=decodedIdentity(p.jpeg),transport=decodedIdentity(stripped);
    if(!original||!transport||original->dimensions!=p.dimensions||transport->dimensions!=p.dimensions||
       original->rgbHash!=p.pixelHash||transport->rgbHash!=p.pixelHash)return {};
    const auto rawDisplay=decodedIdentity(p.jpeg,true,declaredIcc),transportDisplay=decodedIdentity(stripped,true);
    if(!rawDisplay||!transportDisplay||rawDisplay->dimensions!=p.dimensions||transportDisplay->dimensions!=p.dimensions||
       rawDisplay->rgbHash!=p.pixelHash||transportDisplay->rgbHash!=p.pixelHash)return {};
    return TransportImage{stripped,P::sha(stripped)};
}
struct PointRecord {QString clip;QJsonObject privateReceipt,point;};
class Frozen final {
    struct Sample {QString alias,clip,asset,digest,profileHash,transportJpegHash;P::Point capture;QJsonObject normalized;qint64 begin,end;};
    Permit permit_;
    QList<Sample> samples_;
    QStringList markers_;
    QJsonObject publicPayload_,transportProof_;
    QString requestHash_;
    PermitCurrent current_;
    TransportCurrent transportCurrent_;
    QList<PointRecord> records_;
    bool attempted_=false,sent_=false,retired_=false;
    mutable bool revoked_=false;
    bool current()const{
        if(revoked_)return false;
        try{if(qEnvironmentVariableIntValue(flag)==1&&current_&&current_(permitIdentity(permit_)))return true;}catch(...){}
        revoked_=true;return false;
    }
    bool returned()const{
        if(!current())return false;
        try{if(transportCurrent_&&transportCurrent_(transportProof_)&&current())return true;}catch(...){}
        revoked_=true;return false;
    }
    static bool sameCell(const P::Cell&a,const P::Cell&b){return a.begin==b.begin&&a.end==b.end&&a.target==b.target;}
public:
    Frozen()=default;Frozen(const Frozen&)=delete;Frozen&operator=(const Frozen&)=delete;
    // current authenticates actual explicit additional owner consent/route,
    // held bytes and receipt; captureCurrent independently verifies raw
    // capture provenance. These callbacks are obligations, not proof here.
    bool prepare(const A::Selection&s,const Permit&p,const QList<A::Capture>&captures,const QString&nonce,
                 QStringList privateMarkers,PermitCurrent current,
                 const std::function<bool(const A::Capture&)>&captureCurrent){
        if(attempted_)return false;attempted_=true;
        if(!samples_.isEmpty()||!publicPayload_.isEmpty()||sent_||retired_||!s.valid||s.overBudget||
           !K::nonce(nonce)||s.groups.isEmpty()||s.groups.size()>2||!current||!captureCurrent)return false;
        for(const auto&g:s.groups)if(g.cells.isEmpty()||g.cells.size()>8)return false;
        if(!permitShape(p,s))return false;
        permit_=p;current_=std::move(current);if(!this->current())return false;
        privateMarkers.append({p.project,p.job,p.owner,p.step,p.bindingHash,p.nativeReceiptHash,p.routeHash,p.modelHash,p.authorizationHash,s.recordHash,s.postProof,p.scopeHash});
        qsizetype count=0;QSet<QString> clips;
        for(const auto&g:s.groups){
            if(g.clip.isEmpty()||g.asset.isEmpty()||clips.contains(g.clip)||!P::digest(g.digest)||!P::digest(g.profileHash)||g.cells.isEmpty()||g.cells.size()>8)return false;
            if(g.begin<0||g.end<=g.begin||g.end> P::maxClock||g.end-g.begin<250||g.end-g.begin>30000)return false;
            qint64 prior=g.begin;for(const auto&cell:g.cells){if(cell.begin<prior||cell.end>g.end||cell.begin>=cell.end||cell.target<cell.begin||cell.target>=cell.end)return false;prior=cell.end;}
            clips.insert(g.clip);privateMarkers.append({g.clip,g.asset,g.digest,g.profileHash});count+=g.cells.size();
        }
        if(count>p.additionalFrames||count>A::E::maxNewFrames||captures.size()!=count)return false;
        QList<Sample> built;QJsonArray wire;qsizetype index=0;
        for(const auto&g:s.groups)for(const auto&cell:g.cells){
            const auto&c=captures.at(index++);const auto&point=c.point;
            if(c.clip!=g.clip||c.asset!=g.asset||c.sourceDigest!=g.digest||!sameCell(cell,point.cell))return false;
            try{if(!captureCurrent(c))return false;}catch(...){return false;}
            if(!point.exact){if(!point.jpeg.isEmpty()||!point.jpegHash.isEmpty()||!point.pixelHash.isEmpty())return false;continue;}
            const auto t=normalizedClock(g,point);
            const auto transport=sanitizeCapture(point);
            if(t.isEmpty()||!transport)return false;
            const auto id=nonce+"_f"+QString::number(built.size());
            // No native identifier or private commitment in the projection.
            if(K::privateText(id,privateMarkers))return false;
            privateMarkers.append({point.jpegHash,point.pixelHash,transport->jpegHash});
            wire.append(QJsonObject{{"frameId",id},{"sampleMs",point.sampleMs},{"timestamp",timestamp(point.pts,point.numerator,point.denominator)},
                {"jpegBase64",QString::fromLatin1(transport->bytes.toBase64())}});
            built.append({id,g.clip,g.asset,g.digest,g.profileHash,transport->jpegHash,point,t,g.begin,g.end});
        }
        if(built.isEmpty()||!this->current())return false;
        const QJsonObject payload{{"version",1},{"coverage","sample_points_only"},{"frames",wire}};
        const auto raw=QJsonDocument(payload).toJson(QJsonDocument::Compact);if(raw.size()>maxWire)return false;
        samples_=std::move(built);markers_=std::move(privateMarkers);publicPayload_=payload;requestHash_=P::sha(raw);return true;
    }
    QJsonObject takePayload(){
        if(sent_||retired_||publicPayload_.isEmpty())return {};
        if(!current()){retired_=true;samples_.clear();publicPayload_={};return {};}
        sent_=true;auto out=std::move(publicPayload_);publicPayload_={};return out;
    }
    // The host must bind the actual authenticated transport receipt to the
    // exact request and raw provider body on the authorized route/model.
    // Calling this with fabricated raw data is NOT qualified observation.
    bool seal(const QByteArray&raw,const QString&transportReceiptHash,TransportCurrent verifier){
        if(!sent_||retired_)return false;retired_=true;
        struct ClearSamples {QList<Sample>&rows;~ClearSamples(){rows.clear();}} cleanup{samples_};
        if(raw.isEmpty()||raw.size()>maxResponse||!P::digest(transportReceiptHash)||!verifier||!current())return false;
        const auto body=P::strictRaw(raw);
        if(!P::keys(body,{"frames"})||!body.value("frames").isArray()||body.value("frames").toArray().size()!=samples_.size())return false;
        const auto permit=permitIdentity(permit_);
        const QJsonObject transport{{"version",1},{"permitHash",C::hash(permit)},{"requestHash",requestHash_},
            {"responseHash",P::sha(raw)},{"transportReceiptHash",transportReceiptHash},{"routeHash",permit_.routeHash},{"modelHash",permit_.modelHash}};
        transportCurrent_=std::move(verifier);transportProof_=transport;if(!returned())return false;
        QHash<QString,QJsonObject> byId;
        for(auto v:body.value("frames").toArray()){
            const auto row=v.toObject();const auto id=row.value("frameId").toString();
            if(!P::keys(row,{"frameId","scene","events","visibleText"})||!row.value("frameId").isString()||byId.contains(id))return false;
            auto contents=row;contents.remove("frameId");if(K::privateText(contents,markers_))return false;
            byId[id]=row;
        }
        QList<PointRecord> sealed;
        for(qsizetype i=0;i<samples_.size();++i){
            const auto &s=samples_.at(i);if(!byId.contains(s.alias))return false;
            const auto returnedRow=byId.value(s.alias);const auto &p=s.capture;
            // Reuse the existing canonical observation parser/normalizer on
            // one actual sample so cross-source times cannot collide.
            const QJsonObject segment{{"startMs",p.cell.begin},{"endMs",p.cell.end},{"sampleMs",p.sampleMs},
                {"visualProvider","selected_observation"},{"visualObservation",returnedRow},
                {"visualSampleIdentity",QJsonObject{{"jpegSha256",s.transportJpegHash},{"timestamp",s.normalized}}}};
            const auto fusion=E::build({{"visualEvidenceVersion",1},{"segments",QJsonArray{segment}}},
                QJsonArray{QJsonObject{{"startMs",p.cell.begin},{"endMs",p.cell.end}}},0);
            if(fusion.value("status")!="observations_only"||fusion.value("frames").toArray().size()!=1)return false;
            auto frame=fusion.value("frames").toArray().first().toObject();frame["id"]=qint64(i);
            if(!K::frameShape(frame,i,{{s.begin,s.end}},{{"videoTimeBaseNumerator",s.normalized.value("timeBaseNumerator")},{"videoTimeBaseDenominator",s.normalized.value("timeBaseDenominator")}}))return false;
            // Empty observations are valid provider uncertainty, not a
            // semantic point and never fill a missing selected cell.
            if(frame.value("scene").toString().trimmed().isEmpty()&&frame.value("events").toArray().isEmpty()&&frame.value("visibleText").toArray().isEmpty())continue;
            const QJsonObject receipt{{"version",1},{"kind","selected_visual_observation"},{"permitHash",C::hash(permit)},
                {"bindingHash",permit_.bindingHash},{"nativeReceiptHash",permit_.nativeReceiptHash},{"recordHash",permit_.recordHash},{"postProof",permit_.postProof},{"scopeHash",permit_.scopeHash},{"transportHash",C::hash(transport)},
                {"clip",s.clip},{"asset",s.asset},{"sourceDigest",s.digest},{"profileHash",s.profileHash},{"selectedRange",QJsonObject{{"startMs",s.begin},{"endMs",s.end}}},{"cell",P::cellJson(p.cell)},
                {"sampleMs",p.sampleMs},{"rawTimestamp",timestamp(p.pts,p.numerator,p.denominator)},{"normalizedTimestamp",s.normalized},
                {"rawJpegHash",p.jpegHash},{"transportJpegHash",s.transportJpegHash},{"representation","jpeg_metadata_stripped_rgb_exact_v1"},{"pixelHash",p.pixelHash},{"returnedContentHash",C::hash(returnedRow)},{"normalizedFrameHash",C::hash(frame)},
                {"coverage","sample_point_only"},{"continuousActionVerified",false},{"creativeGoalVerified",false}};
            const QJsonObject point{{"version",1},{"kind","source_sample"},{"sourceDigest",s.digest},{"sampleMs",p.sampleMs},
                {"timestamp",s.normalized},{"pixelDigest",p.pixelHash},{"observationReceipt",C::hash(receipt)},{"frame",frame}};
            sealed.append({s.clip,receipt,point});
        }
        if(!returned())return false;
        records_=std::move(sealed);samples_.clear();return true;
    }
    QList<PointRecord> currentRecords()const{return !records_.isEmpty()&&returned()?records_:QList<PointRecord>{};}
    bool verifiedPoint(const QString&clip,const QJsonObject&point)const{
        if(records_.isEmpty()||!returned())return false;
        for(const auto&r:records_)if(r.clip==clip&&r.point==point&&point.value("observationReceipt")==C::hash(r.privateReceipt))return true;
        return false;
    }
};
}
