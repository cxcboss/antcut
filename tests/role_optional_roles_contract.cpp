#include "rolecompositionuniverse.h"
#include <QCoreApplication>
#include <iostream>
#include <stdexcept>
// Pure synthetic structural fixture only; no real receipt, write or network.
namespace S=RoleCompositionSkeleton;
namespace U=SourceUnderstandingMultiRoleDiscovery::RoleUniverse;
namespace R=RoleCompositionPlan;
namespace {
void check(bool x,const char*msg){if(!x)throw std::runtime_error(msg);}
QString dg(QChar ch){return QString(64,ch);}
QJsonObject row(QString id,QString kind,QChar ch,int ms,const QString&mark={}){
    QJsonObject r{{"id",id},{"kind",kind},{"imported",true},{"durationMs",ms},{"contentId",dg(ch)}};
    if(!mark.isEmpty())r["libraryAudioKind"]=mark;return r;
}
QJsonObject sound(QString id,QString purpose,int at,int n,double gain){
    return {{"assetId",id},{"purpose",purpose},{"track",purpose=="voice"?QStringLiteral("voice"):QStringLiteral("audio")},
        {"timelineStartMs",at},{"sourceInMs",0},{"durationMs",n},{"gain",gain}};
}
const QString nonce="d0123456789abcdef0123456789abcdef";
}
int main(int argc,char**argv){QCoreApplication app(argc,argv);try{
    const auto video=row("videoOpaquePrivateA","video",u'a',6000),
        voice=row("voiceOpaquePrivateB","audio",u'b',4000,"voice"),
        music=row("musicOpaquePrivateC","audio",u'c',5000,"music"),
        caption=row("srtOpaquePrivateD","subtitle",u'd',2000);
    const QJsonObject doc{{"id","projectPrivate"},{"revision",7},{"width",160},{"height",90},{"fps",25},{"clips",QJsonArray{}},
        {"assets",QJsonArray{video,voice,music,caption}}};
    const QJsonArray ranges{QJsonObject{{"startMs",0},{"endMs",6000}}};
    const auto sample=QJsonObject{{"sampleMs",1000},{"kind","visual_sample"},{"semantic",QJsonObject{
        {"scene","quiet river"},{"events",QJsonArray{"water flowing"}},{"visibleText",QJsonArray{}},
        {"timestamp",QJsonObject{{"status","exact"},{"pts",1000},{"timeBaseNumerator",1},{"timeBaseDenominator",1000}}}}}};
    const QString v="videoOpaquePrivateA",a="voiceOpaquePrivateB",m="musicOpaquePrivateC",c="srtOpaquePrivateD";
    const auto voiceRow=sound(a,"voice",1000,4000,.75),musicRow=sound(m,"music",0,5000,.25);
    const QJsonObject captionRow{{"assetId",c},{"timelineOffsetMs",500},{"preserveAll",true}};
    QJsonObject auth{{"version",S::optionalRoleAuthorityVersion},{"project","projectPrivate"},{"owner","ownerPrivate"},{"job","jobPrivate"},
      {"epoch","8"},{"revision",7},{"beforeHash",ScopeEvidence::snapshotHash(doc)},{"ownerHash",dg(u'1')},{"queue",dg(u'2')},
      {"queueGeneration",3},{"routeHash",dg(u'3')},{"total",QJsonObject{{"mode","fixed"},{"ms",5000}}},
      {"audio",QJsonArray{voiceRow,musicRow}},{"captions",QJsonArray{captionRow}},
      {"slots",QJsonArray{QJsonObject{{"assets",QJsonArray{v}}}}},{"videos",QJsonObject{{v,ranges}}},
      {"canvas",QJsonObject{{"width",160},{"height",90},{"fps",25},{"resizeDimensions",false},{"fixFPS",false}}},
      {"protections",QJsonObject{{"preserveSourceAudio",true},{"noGenerated",true},{"noMusic",false},{"noExport",true}}}};
    auto protect=auth.value("protections").toObject();
    const auto proof=[&](const QJsonObject&r,QChar ch){return R::sourceRow(r,r.value("kind").toString(),dg(ch));};
    QJsonObject sourceSet{{v,QJsonObject{{"proof",proof(video,u'4')},{"ranges",ranges},{"observations",QJsonArray{sample}}}},
      {a,QJsonObject{{"proof",proof(voice,u'5')},{"sourceDurationMs",4000}}},
      {m,QJsonObject{{"proof",proof(music,u'6')},{"sourceDurationMs",5000}}},
      {c,QJsonObject{{"proof",proof(caption,u'7')},{"cueCount",2},{"firstCueMs",0},{"maxCueEndMs",2000}}}};
    const auto qualified=[&](const QJsonObject&sources){return QJsonObject{{"seal",dg(u'8')},{"sources",sources}};};
    const auto q=qualified(sourceSet);
    qunsetenv("ANTCUT_ROLE_COMPOSITION_OPTIONAL_ROLES_ENABLE");
    check(!U::inspect(auth,doc).valid()&&!S::Frozen::freeze(auth,q,doc,nonce,true).frozen(),"default off");
    qputenv("ANTCUT_ROLE_COMPOSITION_OPTIONAL_ROLES_ENABLE","1");
    const auto shape=U::inspect(auth,doc);
    check(shape.valid()&&shape.optional&&shape.voice==a&&shape.music==m&&shape.caption==c&&shape.total==5000,"triple optional roles");
    const auto response=QJsonObject{{"version",S::version},{"dispatch",nonce},{"segments",QJsonArray{
      QJsonObject{{"slot",nonce+"_s0"},{"source",nonce+"_v0"},{"observation",nonce+"_v0_o0"},{"sourceInMs",0},{"durationMs",5000},{"timelineStartMs",0}}}}};
    const auto positive=[&](const QJsonObject&owner,const QJsonObject&facts){
        check(U::inspect(owner,doc).valid(),"native owner shape");auto f=S::Frozen::freeze(owner,facts,doc,nonce,true);
        check(f.frozen(),"native independent skeleton shape");const auto wire=f.providerProjection();
        check(wire.value("version")==S::version&&wire.value("writeAuthority")==false&&!wire.contains("audio")&&!wire.contains("captions")&&
          wire.value("videos").toArray().size()==1&&!S::wire(wire).contains("OpaquePrivate"),"visual projection only");
        const auto out=f.consume(S::wire(response),owner,facts,doc);
        check(bool(out)&&out.draft.value("audio")==owner.value("audio")&&out.draft.value("captions")==owner.value("captions")&&
          out.draft.value("protections")==owner.value("protections")&&out.draft.value("canvas")==owner.value("canvas")&&
          out.draft.value("version")==R::version&&f.bindingCurrent(out.binding,out.draft,owner,facts,doc),"exact native array lowering");
        check(!f.consume(S::wire(response),owner,facts,doc),"one-shot");
    };
    positive(auth,q);
    auto musicOnly=auth;musicOnly["audio"]=QJsonArray{musicRow};musicOnly["captions"]=QJsonArray{};
    auto subset=sourceSet;subset.remove(a);subset.remove(c);positive(musicOnly,qualified(subset));
    auto voiceOnly=auth;voiceOnly["audio"]=QJsonArray{voiceRow};voiceOnly["captions"]=QJsonArray{};
    protect["noMusic"]=true;voiceOnly["protections"]=protect;subset=sourceSet;subset.remove(m);subset.remove(c);
    positive(voiceOnly,qualified(subset));
    auto captionOnly=voiceOnly;captionOnly["audio"]=QJsonArray{};captionOnly["captions"]=QJsonArray{captionRow};
    subset=sourceSet;subset.remove(m);subset.remove(a);positive(captionOnly,qualified(subset));
    const auto reject=[&](const QJsonObject&owner,const char*why){
        check(!U::inspect(owner,doc).valid()&&!S::Frozen::freeze(owner,q,doc,nonce,true).frozen(),why);
    };
    auto bad=auth;bad["protections"]=protect;reject(bad,"music forbidden");
    bad=musicOnly;bad["total"]=QJsonObject{{"mode","voice_end"}};reject(bad,"no invented voice clock");
    bad=auth;bad["audio"]=QJsonArray{voiceRow,voiceRow};reject(bad,"duplicate voice");
    bad=auth;bad["audio"]=QJsonArray{sound(m,"voice",0,5000,.5)};reject(bad,"marked role conflict");
    bad=auth;bad["audio"]=QJsonArray{voiceRow,sound(m,"music",0,4500,.25)};reject(bad,"unapproved native clock trim");
    bad=auth;bad["audio"]=QJsonArray{voiceRow,sound(m,"music",0,5000,3)};reject(bad,"bad gain");
    bad=auth;bad["audio"]=QJsonArray{};bad["captions"]=QJsonArray{};reject(bad,"visual-only owned elsewhere");
    auto missing=sourceSet;missing.remove(m);check(!S::Frozen::freeze(auth,qualified(missing),doc,nonce,true).frozen(),"missing role receipt");
    check(!S::Frozen::freeze(musicOnly,q,doc,nonce,true).frozen(),"foreign extra receipt");
    auto wrong=sourceSet;auto facts=wrong.value(c).toObject();facts["maxCueEndMs"]=4900;wrong[c]=facts;
    check(!S::Frozen::freeze(auth,qualified(wrong),doc,nonce,true).frozen(),"authored clock exceeds total");
    auto f=S::Frozen::freeze(auth,q,doc,nonce,true);auto malicious=response;malicious["audio"]=QJsonArray{voiceRow};
    check(f.frozen()&&!f.consume(S::wire(malicious),auth,q,doc)&&!f.frozen(),"candidate cannot invent/change roles");
    // Rebuild the row/authority/proof hashes after intentional synthetic
    // metadata mutation; a stale receipt mismatch must not mask this gate.
    for(const auto&target:QStringList{v,a,m,c})for(const auto&field:QStringList{"audioLibrary","motion","generated","stemModel","generatedSound"}){
        auto invalidDoc=doc;auto assets=doc.value("assets").toArray();
        auto invalidFacts=sourceSet;auto badAuthority=auth;
        bool hit=false;for(qsizetype i=0;i<assets.size();++i){
            auto row=assets.at(i).toObject();if(row.value("id")!=target)continue;
            row[field]=true;assets[i]=row;hit=true;
            auto facts=invalidFacts.value(target).toObject();const auto prior=facts.value("proof").toObject();
            facts["proof"]=R::sourceRow(row,row.value("kind").toString(),prior.value("receipt").toString());invalidFacts[target]=facts;
        }
        check(hit,"negative row exists");invalidDoc["assets"]=assets;
        badAuthority["beforeHash"]=ScopeEvidence::snapshotHash(invalidDoc);
        check(!U::inspect(badAuthority,invalidDoc).valid()&&
            !S::Frozen::freeze(badAuthority,qualified(invalidFacts),invalidDoc,nonce,true).frozen(),
            "contradictory imported=true role or video row denied");
    }
    std::cout<<"ROLE_OPTIONAL_ROLES_STRUCTURAL_ONLY PASS\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}}
