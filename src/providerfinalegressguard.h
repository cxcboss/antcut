#pragma once
#include "providerrequest.h"

// Experimental final host-side egress assertion, independent of request
// minimization and native write authorization. Never serialize marker values
// or exception text to remote models. The native envelope is already built
// by an explicit purpose projection; this does not mint new scope or sanitize
// an unauthorized request into permission. Production promotion requires
// every legacy route to migrate to the boundary, plus both helper checks.
namespace ProviderFinalEgressGuard {
enum class Failure {None,MalformedEnvelope,ForbiddenField,PrivateValue,StableIdentity,Budget};
struct Result {Failure failure=Failure::MalformedEnvelope;bool allowed()const{return failure==Failure::None;}};
inline bool enabled(){return qEnvironmentVariableIntValue("ANTCUT_PROVIDER_EGRESS_GUARD_ENABLE")==1;}
inline const QRegularExpression& stableIdentity(){
 static const QRegularExpression v(QStringLiteral(R"((?:[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}|(?<![0-9a-f])[0-9a-f]{64}(?![0-9a-f])))"),QRegularExpression::CaseInsensitiveOption);
 return v;
}
inline const QSet<QString>& forbiddenFields(){
 static const QSet<QString> values{"path","sourcepath","proxypath","localpath","filepath","folderpath",
    "contentid","sourcedigest","sha256","sourcesha256","assetrowhash","profilefingerprint","rawref","snapshothash",
    "ownerhash","sourcehash","receiptid","producerreceiptid","connectionid","apikey","authorization","accesstoken","password","clientsecret",
    "history","conversation","memories","privatecontext","credentials","messages"};
 return values;
}
struct Markers {
 QSet<QString> exact, embedded;
 bool bounded=true;
 void add(const QString&value){
  if(value.isEmpty()||value.size()>8192)return;
  const auto low=value.toCaseFolded();exact.insert(low);
  // UUIDs and full digests are independently recognized for all strings,
  // including foreign objects. Paths and credentials have their own scanner.
  // Limit the exceptional legacy string-ID set to keep large projects linear.
  if(low.size()>=8&&!stableIdentity().match(low).hasMatch()&&!ProviderRequest::privateText(low)){
   embedded.insert(low);if(embedded.size()>1024)bounded=false;
  }
  if(exact.size()>100000)bounded=false;
 }
};
inline void rowMarkers(Markers&out,const QJsonObject&row){
 for(auto key:{"id","assetId","clipId","projectId","videoLane","pairId","paragraphVoiceId","voicePreset","captionStyleId",
               "path","sourcePath","proxyPath","contentId","sourceDigest","sha256","rowHash","snapshotHash","ownerHash"})
  if(row.value(key).isString())out.add(row.value(key).toString());
}
inline Markers nativeMarkers(const QJsonObject&document,const QJsonObject&job){
 Markers out;rowMarkers(out,document);rowMarkers(out,job);
 for(auto k:{"messageId","scope","jobId","turnId","ownerId","sourcePath"})
  if(job.value(k).isString())out.add(job.value(k).toString());
 for(auto k:{"assets","clips","videoLanes","markers","exportSegments"}){
  const auto a=document.value(k).toArray();if(a.size()>100000){out.bounded=false;break;}
  for(auto row:a)if(row.isObject())rowMarkers(out,row.toObject());
 }
 return out;
}
inline bool identityKey(QString key){
 return key=="id"||key=="editref"||key=="source"||key=="sourcealias"||key=="alias"||
        key.endsWith("id")||key.endsWith("ref")||key.endsWith("lane");
}
inline Failure inspectString(const QString&value,const Markers&m,bool identity){
 if(ProviderRequest::privateText(value))return Failure::PrivateValue;
 if(stableIdentity().match(value).hasMatch())return Failure::StableIdentity;
 const auto low=value.toCaseFolded();
 if(identity&&m.exact.contains(low))return Failure::StableIdentity;
 for(const auto&marker:m.embedded)if(low.contains(marker))return Failure::StableIdentity;
 return Failure::None;
}
inline Failure scan(const QJsonValue&v,const Markers&m,qsizetype&budget,int depth=0,const QString&key={}){
 if(depth>32||--budget<0)return Failure::Budget;
 if(v.isString())return inspectString(v.toString(),m,identityKey(key));
 if(v.isArray()){for(const auto x:v.toArray()){const auto f=scan(x,m,budget,depth+1,key);if(f!=Failure::None)return f;}return Failure::None;}
 if(!v.isObject())return Failure::None;
 const auto o=v.toObject();
 for(auto it=o.constBegin();it!=o.constEnd();++it){
  const auto folded=it.key().toCaseFolded();
  if(forbiddenFields().contains(folded))return Failure::ForbiddenField;
  const auto field=inspectString(it.key(),m,true);if(field!=Failure::None)return field;
  const auto f=scan(it.value(),m,budget,depth+1,folded);if(f!=Failure::None)return f;
 }
 return Failure::None;
}
inline Result validate(const QJsonObject&envelope,const QJsonObject&document,const QJsonObject&job){
 if(envelope.size()!=3||envelope.value("version")!=1||!envelope.value("payloadJson").isString()||!envelope.value("sha256").isString())return {};
 const auto bytes=envelope.value("payloadJson").toString().toUtf8();
 if(bytes.isEmpty()||bytes.size()>32*1024*1024||QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex())!=envelope.value("sha256").toString())return {};
 QJsonParseError parse;const auto payload=QJsonDocument::fromJson(bytes,&parse);
 if(parse.error!=QJsonParseError::NoError||!payload.isObject()||payload.toJson(QJsonDocument::Compact)!=bytes)return {};
 const auto m=nativeMarkers(document,job);if(!m.bounded)return {Failure::Budget};
 qsizetype nodes=250000;return {scan(payload.object(),m,nodes)};
}
} // namespace ProviderFinalEgressGuard
