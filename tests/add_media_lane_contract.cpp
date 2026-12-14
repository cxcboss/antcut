#include "core/edits.h"
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>
#include <stdexcept>
#include <limits>
#include <iostream>

namespace {
void check(bool ok, const char *message) {
    if (!ok) throw std::runtime_error(message);
}
QJsonObject asset(const QString &id, const QString &kind) {
    // Metadata only: no file is opened, created, imported or decoded.
    return {{"id",id},{"kind",kind},{"durationMs",8000},{"fps",30},{"imported",true}};
}
QJsonObject row(const QString &id,const QString &track,qint64 at,qint64 in,qint64 len,double gain=1.0) {
    return {{"assetId",id},{"track",track},{"startMs",at},{"inMs",in},{"durationMs",len},{"volume",gain}};
}
QJsonObject args(const QString &id,const QString &track,qint64 in,qint64 len) {
    return {{"assetId",id},{"track",track},{"inMs",in},{"durationMs",len}};
}
QJsonObject appendExact(QJsonObject &doc,const QJsonObject &input,QJsonObject expected,
                        QSet<QString> &ids,int newLaneOrder=0) {
    const QJsonObject before=doc;
    check(!Edit::apply(doc,"addClip",input).isEmpty(),"native apply label");
    const auto rows=doc.value("clips").toArray();
    check(rows.size()==before.value("clips").toArray().size()+1,"single native addition");
    const auto added=rows.last().toObject();
    const auto id=added.value("id").toString();
    check(added.value("id").isString()&&!id.isEmpty()&&!ids.contains(id),"fresh unique native id");
    ids.insert(id);
    if(newLaneOrder!=0){
        const auto lane=added.value("videoLane").toString();
        check(added.value("videoLane").isString()&&!lane.isEmpty()&&!ids.contains(lane),"new distinct nonnull lane");
        ids.insert(lane);
        expected["videoLane"]=lane; expected["videoLaneOrder"]=newLaneOrder;
    }
    expected["id"]=id;
    check(added==expected,"exact native row (generated id/lane only substituted)");
    if(!expected.contains("videoLane")){
        check(!added.contains("videoLane")&&!added.contains("videoLaneOrder"),"primary optional lane keys must be absent, not null");
    }
    auto expectedRows=before.value("clips").toArray();expectedRows.append(expected);
    auto expectedDoc=before;expectedDoc["clips"]=expectedRows;
    check(doc==expectedDoc,"full native document exact: existing row order, assets, fields unchanged");
    return added;
}
void rejected(QJsonObject &doc,const QJsonObject &input) {
    const auto before=doc;bool threw=false;
    try { Edit::apply(doc,"addClip",input); }
    catch(const std::exception &) { threw=true; }
    check(threw&&doc==before,"invalid native addition must reject atomically");
}
}
int main() {
    try {
        auto doc=Edit::newDocument("synthetic metadata");
        doc["assets"]=QJsonArray{asset("picture","video"),asset("sound","audio")};
        doc["fpsAutomatic"]=false;
        QSet<QString> ids;
        for(const QString &track:{QStringLiteral("video"),QStringLiteral("audio"),QStringLiteral("voice")}){
            const auto source=track=="video"?QStringLiteral("picture"):QStringLiteral("sound");
            auto first=args(source,track,125,750); first["startMs"]=100;
            appendExact(doc,first,row(source,track,100,125,750),ids);
            auto next=args(source,track,375,625); next["volume"]=0.5;
            appendExact(doc,next,row(source,track,850,375,625,0.5),ids);
            // Explicit primary lane normalization must not reinsert either optional key.
            auto primary=args(source,track,100,500);primary["videoLane"]="";primary["startMs"]=1475;
            appendExact(doc,primary,row(source,track,1475,100,500),ids);
            auto secondary=args(source,track,200,600);secondary["newTrack"]=true;
            const auto firstLane=appendExact(doc,secondary,row(source,track,0,200,600),ids,1);
            auto explicitLane=args(source,track,300,400);explicitLane["videoLane"]=firstLane.value("videoLane");
            auto expected=row(source,track,600,300,400);
            expected["videoLane"]=firstLane.value("videoLane");expected["videoLaneOrder"]=1;
            appendExact(doc,explicitLane,expected,ids);
            auto secondTrack=args(source,track,50,300);secondTrack["newTrack"]=true;secondTrack["startMs"]=20;
            appendExact(doc,secondTrack,row(source,track,20,50,300),ids,2);
            // Primary append ignores secondary occupancy entirely.
            appendExact(doc,args(source,track,0,200),row(source,track,1975,0,200),ids);
        }
        // Video asset routed explicitly to voice remains valid, same absent-lane contract.
        auto videoVoice=args("picture","voice",750,200);videoVoice["startMs"]=2300;
        appendExact(doc,videoVoice,row("picture","voice",2300,750,200),ids);
        auto bad=args("sound","video",0,100);rejected(doc,bad);
        bad=args("picture","subtitle",0,100);rejected(doc,bad);
        bad=args("sound","audio",0,100);bad["videoLane"]="missing-lane";rejected(doc,bad);
        bad=args("picture","video",0,100);bad["startMs"]=qint64(std::numeric_limits<qint32>::max())+1;rejected(doc,bad);
        bad=args("picture","video",0,100);bad["durationMs"]=qint64(std::numeric_limits<qint32>::max())+1;rejected(doc,bad);
        bad=args("sound","voice",7900,101);rejected(doc,bad);
        bad=args("sound","voice",0,0);rejected(doc,bad);
        std::cout<<"ADD_MEDIA_LANE_CONTRACT_PASS rows=22 rejected=7 metadata_only=1\n";
        return 0;
    } catch(const std::exception &e) {
        std::cerr<<"ADD_MEDIA_LANE_CONTRACT_FAIL "<<e.what()<<'\n';return 1;
    }
}
