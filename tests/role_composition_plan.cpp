#include "rolecompositionplan.h"
#include <QCoreApplication>
#include <iostream>
#include <stdexcept>
namespace R=RoleCompositionPlan;
void need(bool ok,const char*what){if(!ok)throw std::runtime_error(what);}
QString d(char c){return QString(64,QChar(c));}
QJsonObject row(const QString&id,const QString&kind,int len,char hash){
 return {{"id",id},{"kind",kind},{"durationMs",len},{"contentId",d(hash)},{"imported",true}};
}
int main(int argc,char**argv){
 QCoreApplication app(argc,argv);
 try{
    // Independent structural schedules; no actual media or producer claims.
    const QJsonArray assets{row("garden","video",14000,'a'),row("bird","video",9000,'b'),row("rain","video",18000,'c'),
        row("narrator","audio",11000,'d'),row("ambience","audio",16000,'e'),row("translation","subtitle",0,'f'),
        row("unused","audio",17000,'1'),row("credits","subtitle",0,'2')};
    const QJsonObject doc{{"id","project"},{"revision",3},{"width",1080},{"height",1920},{"fps",30},
        {"clips",QJsonArray{}},{"assets",assets}};
    QJsonObject travelSources;
    const auto add=[&](int pos,char receipt){const auto a=assets.at(pos).toObject();
        travelSources[a.value("id").toString()]=R::sourceRow(a,a.value("kind").toString(),d(receipt));};
    for(int i=0;i<6;++i)add(i,char('3'+i));
    const auto picture=[](QString id,int at,int in,int n){return QJsonObject{{"assetId",id},
        {"timelineStartMs",at},{"sourceInMs",in},{"durationMs",n}};};
    const auto audio=[](QString id,QString role,QString track,int at,int in,int n,double gain){return QJsonObject{
        {"assetId",id},{"purpose",role},{"track",track},{"timelineStartMs",at},{"sourceInMs",in},{"durationMs",n},{"gain",gain}};};
    const auto caption=[](QString id,int offset,int first,int end,int count){return QJsonObject{{"assetId",id},
        {"timelineOffsetMs",offset},{"firstCueMs",first},{"maxCueEndMs",end},{"cueCount",count},{"preserveAll",true}};};
    const QJsonObject base{{"version",2},{"project","project"},{"owner","turn"},{"job","job"},{"epoch","4"},{"revision",3},
        {"beforeHash",ScopeEvidence::snapshotHash(doc)},{"ownerHash",d('a')},{"queue",d('b')},{"queueGeneration",7},{"routeHash",d('c')},
        {"sources",travelSources},
        {"pictures",QJsonArray{picture("bird",0,550,2500),picture("garden",2500,1200,4000),picture("rain",6500,3500,4200)}},
        {"audio",QJsonArray{audio("narrator","voice","voice",900,1000,7100,.72),audio("ambience","effect","audio",1700,2400,8200,.18)}},
        {"captions",QJsonArray{caption("translation",350,275,9600,4)}},
        {"canvas",QJsonObject{{"width",1440},{"height",1080},{"fps",25},{"resizeDimensions",true},{"fixFPS",true}}},
        {"totalMs",10700},{"protections",QJsonObject{{"preserveSourceAudio",true},{"noGenerated",true},{"noMusic",true},{"noExport",true}}}};
    need(bool(R::validate(doc,base)),"genuine independent structural multi-role schedule");
    const auto reject=[&](QJsonObject b,const char*label){need(!R::validate(doc,b),label);};
    const auto alter=[&](const char*k,int n,const char*f,const QJsonValue&v){auto b=base;auto q=b.value(k).toArray();
        auto x=q.at(n).toObject();x[f]=v;q[n]=x;b[k]=q;return b;};
    const auto top=[&](const char*k,const QJsonValue&v){auto b=base;b[k]=v;return b;};
    reject(top("version",1),"v1 must not silently enter v2");
    reject(top("project","other"),"wrong project");
    reject(top("revision",4),"stale revision");
    reject(top("epoch","04"),"noncanonical epoch");
    reject(top("ownerHash","unknown"),"no owner hash");
    reject(top("queueGeneration",-1),"invalid queue generation");
    reject(top("totalMs",10701),"wrong output total");
    reject(alter("pictures",1,"timelineStartMs",2499),"overlap/gap");
    reject(alter("pictures",0,"sourceInMs",8500),"out of source");
    reject(alter("pictures",0,"durationMs",2500.5),"fractional ms");
    reject(alter("pictures",0,"assetId","narrator"),"wrong media role");
    reject(alter("pictures",0,"assetId","unused"),"outside granted source");
    reject(alter("audio",0,"purpose","music"),"forbidden music");
    reject(alter("audio",0,"purpose","unknown"),"unknown role");
    reject(alter("audio",0,"track","audio"),"multiply role needs independently correct track");
    reject(alter("audio",1,"timelineStartMs",4000),"audio outside timeline");
    reject(alter("audio",1,"sourceInMs",12000),"audio outside original");
    reject(alter("audio",0,"gain",2.01),"gain bound");
    reject(alter("captions",0,"preserveAll",false),"authored cue change unauthorized");
    reject(alter("captions",0,"timelineOffsetMs",1200),"authored cue end outside output");
    reject(alter("captions",0,"firstCueMs",9700),"invalid cue source time");
    reject(alter("captions",0,"cueCount",1001),"unbounded cues");
    auto b=base;auto can=b.value("canvas").toObject();can["resizeDimensions"]=false;can["fixFPS"]=false;b["canvas"]=can;reject(b,"unauthorized format change");
    can["width"]=1080;can["height"]=1920;can["fps"]=30;b["canvas"]=can;need(bool(R::validate(doc,b)),"exact current unchanged format");
    can["resizeDimensions"]=true;can["width"]=1440;can["height"]=1080;b["canvas"]=can;need(bool(R::validate(doc,b)),"size only leaves FPS policy independent");
    can["fps"]=24;b["canvas"]=can;reject(b,"size only cannot set FPS");can["fps"]=30;
    can["width"]=1081;b["canvas"]=can;reject(b,"odd width");
    b=base;auto sources=travelSources;sources["unused"]=R::sourceRow(assets.at(6).toObject(),"audio",d('7'));b["sources"]=sources;
    reject(b,"unrelated grant cannot broaden source projection");
    sources=travelSources;auto x=sources.value("bird").toObject();x["contentId"]=d('9');sources["bird"]=x;b["sources"]=sources;reject(b,"source stored identity mismatch");
    b=base;auto protect=b.value("protections").toObject();protect["noExport"]=false;b["protections"]=protect;reject(b,"no automatic export");
    b=base;auto aud=b.value("audio").toArray();aud.append(audio("ambience","effect","audio",2500,1000,1000,.5));b["audio"]=aud;reject(b,"same-lane overlap cannot ripple");
    b=base;auto texts=b.value("captions").toArray();texts.append(caption("translation",200,250,500,1));b["captions"]=texts;reject(b,"duplicate caption role");
    auto stale=doc;stale["clips"]=QJsonArray{QJsonObject{{"id","existing"}}};need(!R::validate(stale,base),"never replace existing user draft");
    auto changed=doc;changed["width"]=1082;need(!R::validate(changed,base),"stale full document");
    std::cout<<"role composition structural plan checks passed; no physical source or native commit claimed\n";
    return 0;
 }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
