#include "occurrenceeditprep.h"
#include <iostream>
#include <stdexcept>
namespace P=OccurrenceEditPrep;namespace O=TimelineOccurrenceScope;namespace T=TimelineUnderstandingProjection;
static void check(bool ok,const char*m){if(!ok)throw std::runtime_error(m);}
static QString digest(char c){return QString(64,QChar(c));}
static QJsonObject asset(QString id,QString content){return {{"id",id},{"kind","video"},{"imported",true},{"durationMs",12000},{"width",320},{"height",180},{"fps",25},{"contentId",content}};}
static QJsonObject clip(QString id,QString aid,int at,int in,int n){return {{"id",id},{"assetId",aid},{"track","video"},{"startMs",at},{"inMs",in},{"durationMs",n},{"volume",1}};}
static QJsonObject doc(){auto d=Edit::newDocument("independent fixture");d["id"]="current-project";d["revision"]=5;d["formatManual"]=true;d["width"]=320;d["height"]=180;d["fps"]=25;
 d["assets"]=QJsonArray{asset("source-a",digest('a')),asset("source-b",digest('b'))};
 d["clips"]=QJsonArray{clip("piece-first","source-a",0,1000,4000),clip("piece-middle","source-a",4000,3000,4000),clip("piece-last","source-b",8000,500,4000)};return d;}
static O::Frozen scope(const QJsonObject&d){return O::Frozen::freeze(d,"current-project","current-turn",{"piece-first","piece-middle","piece-last"},{});}
static QJsonObject row(const QJsonObject&d,const QString&id){return ScopeEvidence::referenceRow(d,id);}
int main(){try{
 const auto d=doc();const auto f=scope(d);check(f.ready(),"valid current occurrence scope");
 const auto fixed=P::prepare(d,f,"current-turn",{4000,8000},P::Edge::Head,625,P::Placement::FixedStart);
 check(fixed.valid(),"fixed native shadow");check(row(fixed.after,"piece-middle").value("inMs")==3625&&row(fixed.after,"piece-middle").value("durationMs")==3375&&row(fixed.after,"piece-middle").value("startMs")==4000,"exact source head trim, fixed timeline start");
 check(row(fixed.after,"piece-first")==row(d,"piece-first")&&row(fixed.after,"piece-last")==row(d,"piece-last"),"repeated earlier occurrence and later peer exact");
 const auto ripple=P::prepare(d,f,"current-turn",{4000,8000},P::Edge::Head,625,P::Placement::RippleFollowingPrimary,{"piece-last"});
 check(ripple.valid(),"native explicit primary ripple shadow");check(row(ripple.after,"piece-middle").value("inMs")==3625&&row(ripple.after,"piece-middle").value("durationMs")==3375&&row(ripple.after,"piece-middle").value("startMs")==4000,"ripple target exact source/time");
 auto tail=row(d,"piece-last");tail["startMs"]=7375;check(row(ripple.after,"piece-last")==tail&&row(ripple.after,"piece-first")==row(d,"piece-first"),"only explicitly authorized suffix start shifted");
 check(ripple.certificate.value("affectedSuffix").toArray().size()==1&&ripple.certificate.value("command").toObject().value("type")=="trimLeft","auditable independently typed operation");
 const auto end=P::prepare(d,f,"current-turn",{4000,8000},P::Edge::Tail,1000,P::Placement::RippleFollowingPrimary,{"piece-last"});check(end.valid()&&row(end.after,"piece-middle").value("inMs")==3000&&row(end.after,"piece-middle").value("durationMs")==3000&&row(end.after,"piece-last").value("startMs")==7000,"tail ripple source and destination clocks distinct");
 check(!P::prepare(d,f,"current-turn",{4000,8000},P::Edge::Head,625,P::Placement::RippleFollowingPrimary).valid(),"missing independently granted suffix");
 check(!P::prepare(d,f,"current-turn",{4000,8000},P::Edge::Head,625,P::Placement::RippleFollowingPrimary,{"piece-first","piece-last"}).valid(),"unrelated prefix not authorized as suffix");
 check(!P::prepare(d,f,"current-turn",{3000,7000},P::Edge::Head,625,P::Placement::FixedStart).valid(),"source clock not whole current occurrence interval");
 check(!P::prepare(d,f,"other-turn",{4000,8000},P::Edge::Head,625,P::Placement::FixedStart).valid(),"old owner cannot reuse");
 check(!P::prepare(d,f,"current-turn",{4000,8000},P::Edge::Head,4000,P::Placement::FixedStart).valid(),"cannot remove entire target by trim");
 auto changed=d;auto rows=changed.value("clips").toArray();rows.append(QJsonObject{{"id","independent-sound"},{"track","audio"},{"assetId","source-b"},{"startMs",7500},{"inMs",0},{"durationMs",3000},{"volume",.25}});changed["clips"]=rows;
 const auto timed=scope(changed);check(!P::prepare(changed,timed,"current-turn",{4000,8000},P::Edge::Head,625,P::Placement::RippleFollowingPrimary,{"piece-last"}).valid(),"independent timed track must not silently desync");
 changed=d;rows=changed.value("clips").toArray();auto c=rows[2].toObject();c["disabled"]=true;rows[2]=c;changed["clips"]=rows;check(!P::prepare(changed,scope(changed),"current-turn",{4000,8000},P::Edge::Head,625,P::Placement::RippleFollowingPrimary,{"piece-last"}).valid(),"disabled suffix behavior not silently inferred");
 check(!P::prepare(changed,f,"current-turn",{4000,8000},P::Edge::Head,625,P::Placement::FixedStart).valid(),"current basis changed without revision");
 std::cout<<"PASS exact native occurrence shadow, source/time/primary ripple, protected prefix, rollback replay; no live writes\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
