#include "bingeometry.h"
#include "edits.h"
#include <QJsonDocument>
#include <QFileInfo>
#include <QHash>
#include <stdexcept>
#include <memory>
#ifdef ANTCUT_TYPED_INTENT_PILOT
#include "antcut_intent_v1.h"
#endif
namespace Edit {
bool binGeometryAvailable(){
#ifdef ANTCUT_TYPED_INTENT_PILOT
    return true;
#else
    return false;
#endif
}
bool proveBinGeometry(const QJsonObject &before,const QJsonArray &segments,const QJsonObject &geometry,const QJsonObject &actual){
#ifndef ANTCUT_TYPED_INTENT_PILOT
    Q_UNUSED(before);Q_UNUSED(segments);Q_UNUSED(geometry);Q_UNUSED(actual);
    return false;
#else
    QJsonArray clipIds;
    for(const auto &v:actual.value("clips").toArray())clipIds.append(v.toObject().value("id"));
    const auto bytes=QJsonDocument(QJsonObject{{"before",before},{"segments",segments},{"geometry",geometry},{"ids",clipIds},{"actual",actual}}).toJson(QJsonDocument::Compact);
    std::unique_ptr<AntCutIntentReplyV1,decltype(&antcut_intent_reply_free_v1)> proof(
        antcut_bin_geometry_prove_v1(reinterpret_cast<const uint8_t*>(bytes.constData()),size_t(bytes.size())),antcut_intent_reply_free_v1);
    size_t size=0;const auto ptr=proof?antcut_intent_reply_bytes_v1(proof.get(),&size):nullptr;
    if(!ptr||size>1024)return false;
    const auto reply=QJsonDocument::fromJson(QByteArray(reinterpret_cast<const char*>(ptr),qsizetype(size))).object();
    if(!reply.value("ok").toBool())return false;
    const auto hashes=reply.value("result").toObject();
    // Both semantic fingerprints must also agree with the public legacy hash path.
    auto fingerprint=[](const QJsonObject &d){
        const auto bytes=QJsonDocument(d).toJson(QJsonDocument::Compact);
        std::unique_ptr<AntCutIntentReplyV1,decltype(&antcut_intent_reply_free_v1)> p(
            antcut_intent_request_v1(reinterpret_cast<const uint8_t*>(bytes.constData()),size_t(bytes.size()),true),antcut_intent_reply_free_v1);
        size_t n=0;const auto b=p?antcut_intent_reply_bytes_v1(p.get(),&n):nullptr;
        return b&&n<=1024?QJsonDocument::fromJson(QByteArray(reinterpret_cast<const char*>(b),qsizetype(n))).object().value("result").toString():QString{};
    };
    return hashes.value("beforeHash").toString().size()==64&&hashes.value("afterHash").toString().size()==64&&hashes.value("beforeHash")==fingerprint(before)&&hashes.value("afterHash")==fingerprint(actual);
#endif
}
QJsonObject prepareBinGeometry(const QJsonObject &before,const QJsonArray &segments,const QJsonObject &geometry){
    auto require=[](bool ok){if(!ok)throw std::runtime_error("未能验证当前素材画布要求");};
#ifndef ANTCUT_TYPED_INTENT_PILOT
    Q_UNUSED(before);Q_UNUSED(segments);Q_UNUSED(geometry);
    require(false);return {};
#else
    require(before.value("clips").isArray() && before.value("clips").toArray().isEmpty());
    require(geometry.value("fit").isBool() && geometry.value("fit").toBool());
    const auto width=geometry.value("width").toInteger(-1),height=geometry.value("height").toInteger(-1);
    require(width>=2 && width<=8192 && height>=2 && height<=8192 && width%2==0 && height%2==0);
    require(geometry.size()==(geometry.contains("fps")?4:3));
    if(geometry.contains("fps")) {
        const auto fps=geometry.value("fps").toInteger(-1);
        require(fps>=1 && fps<=120);
    }
    require(!segments.isEmpty() && segments.size()<=120 && before.value("assets").isArray());
    const auto assets=before.value("assets").toArray();
    require(assets.size()<=10000);
    QHash<QString,QJsonObject> byId;
    for(const auto &v:assets) {
        const auto a=v.toObject();
        const auto id=a.value("id").toString();
        require(!id.isEmpty() && !byId.contains(id));
        byId.insert(id,a);
    }
    for(const auto &v:segments) {
        const auto s=v.toObject();
        const auto id=s.value("assetId").toString();
        require(s.size()==3 && id==id.trimmed() && s.value("inMs").toInteger(-1)>=0 && s.value("durationMs").toInteger(-1)>0);
        const auto a=byId.value(id);
        require(!a.isEmpty() && Edit::isImportedAsset(a) && QFileInfo(a.value("path").toString()).isFile());
    }
    // Native legacy editing operations run only against a disposable copy.
    // Resize after assembling to preserve the legacy source-following FPS when not specified.
    auto out=before;
    apply(out,"assembleVideo",{{"segments",segments}});
    QJsonObject resize{{"width",geometry.value("width")},{"height",geometry.value("height")}};
    if(geometry.contains("fps")) resize["fps"]=geometry.value("fps");
    apply(out,"resize",resize);
    for(const auto &v:out.value("clips").toArray()){
        const auto id=v.toObject().value("id").toString();
        apply(out,"framePicture",{{"clipId",id},{"mode","fit"}});
    }
    require(proveBinGeometry(before,segments,geometry,out));
    return out;
#endif
}
}
