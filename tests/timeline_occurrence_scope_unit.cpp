#include "core/timelineoccurrencescope.h"
#include <iostream>
#include <stdexcept>
namespace O=TimelineOccurrenceScope;
namespace T=TimelineUnderstandingProjection;
static void check(bool ok,const char*m){if(!ok)throw std::runtime_error(m);}
static QString digest(char c){return QString(64,QChar(c));}
static QJsonObject asset(QString id,QString content){return {{"id",id},{"kind","video"},{"imported",true},{"durationMs",12000},{"contentId",content}};}
static QJsonObject clip(QString id,QString aid,int at,int in,int n){return {{"id",id},{"assetId",aid},{"track","video"},{"startMs",at},{"inMs",in},{"durationMs",n},{"volume",1}};}
static QJsonObject doc(){return {{"id","project-current"},{"revision",5},{"assets",QJsonArray{asset("asset-one",digest('a')),asset("asset-two",digest('b')),asset("asset-copy",digest('a'))}},
    {"clips",QJsonArray{clip("occ-a","asset-one",0,1000,3000),clip("occ-x","asset-two",3000,0,3000),clip("occ-b","asset-one",6000,2500,3000),clip("occ-y","asset-copy",9000,6000,3000)}}};}
static O::SourceObservation obs(const QJsonObject&d,int at,T::Interval r={1000,5500}){
    const auto a=d.value("assets").toArray().at(0).toObject();return {"asset-one",ScopeEvidence::snapshotHash(a),digest('a'),digest('e'),at,r};
}
int main(){try{
    const auto d=doc();const QString owner="owner-turn";const QSet<QString> scope{"occ-a","occ-x","occ-b"};
    const QHash<QString,QList<T::Interval>> ranges{{"asset-one",{{1000,5500}}},{"asset-two",{{0,3000}}}};
    const auto f=O::Frozen::freeze(d,"project-current",owner,scope,ranges);check(f.ready(),"valid current candidate topology");
    const auto both=f.sourceObservation(d,owner,obs(d,2800));check(both.state==O::State::Ambiguous&&both.occurrences.size()==2&&both.occurrences[0].clipId=="occ-a"&&both.occurrences[1].clipId=="occ-b","one observed source has two distinct actual occurrence identities");
    const auto first=f.sourceObservation(d,owner,obs(d,1500));check(first.unique()&&first.occurrences.first().clipId=="occ-a","source time only in first occurrence");
    const auto last=f.sourceObservation(d,owner,obs(d,4500));check(last.unique()&&last.occurrences.first().clipId=="occ-b","source time only in later occurrence");
    check(f.sourceObservation(d,owner,obs(d,5500)).state==O::State::Unknown,"half-open receipt right boundary");
    check(f.sourceObservation(d,owner,obs(d,2300,{0,3000})).state==O::State::Unknown,"unapproved evidence extent, even if sample inside scope");
    auto bad=obs(d,2000);bad.actualContentId=digest('c');check(f.sourceObservation(d,owner,bad).state==O::State::Unknown,"actual byte identity differs");
    bad=obs(d,2000);bad.assetHash=digest('d');check(f.sourceObservation(d,owner,bad).state==O::State::Unknown,"actual imported row identity differs");
    const auto exact=f.exactTimeline(d,owner,{6000,9000});check(exact.unique()&&exact.occurrences.first().clipId=="occ-b","explicit later timeline interval distinguishes repeated same source");
    check(f.exactTimeline(d,owner,{6500,8000}).state==O::State::Missing,"partial target interval not silently whole occurrence");
    check(f.exactTimeline(d,owner,{2500,5500}).state==O::State::Missing,"source range not mistaken as timeline occurrence");
    check(f.timelinePoint(d,owner,3000).occurrences.first().clipId=="occ-x"&&f.timelinePoint(d,owner,9000).state==O::State::Missing,"half-open timeline endpoint and no out-of-scope peer disclosure");
    check(f.selected(d,owner,{"occ-b"}).unique()&&f.selected(d,owner,{"occ-y"}).state==O::State::Unknown&&f.selected(d,owner,{"occ-a","occ-b"}).state==O::State::Unknown,"explicit native clip selection only");
    auto changed=d;changed["revision"]=6;check(f.exactTimeline(changed,owner,{6000,9000}).state==O::State::Unknown,"revision stale");
    changed=d;auto rows=changed.value("clips").toArray();auto row=rows[0].toObject();row["volume"]=.5;rows[0]=row;changed["clips"]=rows;check(f.exactTimeline(changed,owner,{6000,9000}).state==O::State::Unknown,"same-revision edit stale");
    check(f.exactTimeline(d,"new-owner",{6000,9000}).state==O::State::Unknown,"new turn must re-freeze");
    changed=d;rows=changed.value("clips").toArray();row=rows[2].toObject();row["speed"]=2;row["sourceDurationMs"]=6000;rows[2]=row;changed["clips"]=rows;
    const auto unsupported=O::Frozen::freeze(changed,"project-current",owner,scope,ranges);check(unsupported.ready()&&unsupported.sourceObservation(changed,owner,obs(changed,1500)).state==O::State::Unknown,"unqualified mapping cannot fake uniqueness");
    const auto timed=unsupported.exactTimeline(changed,owner,{6000,9000});check(timed.unique()&&!timed.occurrences.first().sourceKnown,"exact target metadata remains known without claiming source mapping");
    check(unsupported.selected(changed,owner,{"occ-b"}).unique(),"explicit native selection independent of content-mapping authority");
    auto unrelated=d;auto differently=unrelated.value("clips").toArray();auto u=differently[1].toObject();u["speed"]=2;u["sourceDurationMs"]=6000;differently[1]=u;unrelated["clips"]=differently;
    const auto independent=O::Frozen::freeze(unrelated,"project-current",owner,scope,ranges);check(independent.sourceObservation(unrelated,owner,obs(unrelated,1500)).unique(),"unrelated known source mapping limits not a generic ambiguity");
    auto extended=scope;extended.insert("occ-y");auto fullRanges=ranges;fullRanges["asset-copy"]={{6000,9000}};
    const auto copies=O::Frozen::freeze(d,"project-current",owner,extended,fullRanges);check(copies.ready()&&copies.sourceObservation(d,owner,obs(d,1500)).state==O::State::Unknown,"same bytes in different asset without separate clock proof");
    auto nativeTrim=d;auto nativeRows=nativeTrim.value("clips").toArray();auto nativeRow=nativeRows[2].toObject();nativeRow["speed"]=QJsonValue::Null;nativeRow["sourceDurationMs"]=nativeRow.value("durationMs");nativeRows[2]=nativeRow;nativeTrim["clips"]=nativeRows;
    const auto nativeMap=O::Frozen::freeze(nativeTrim,"project-current",owner,scope,ranges);const auto nativeExact=nativeMap.exactTimeline(nativeTrim,owner,{6000,9000});
    check(nativeExact.unique()&&nativeExact.occurrences.first().sourceKnown&&nativeExact.occurrences.first().clipHash==ScopeEvidence::snapshotHash(nativeRow),"native trim's null 1x speed with exact equal stored span is readable without changing raw row");
    nativeRow["sourceDurationMs"]=nativeRow.value("durationMs").toInteger()+1;nativeRows[2]=nativeRow;nativeTrim["clips"]=nativeRows;
    const auto unequal=O::Frozen::freeze(nativeTrim,"project-current",owner,scope,ranges).exactTimeline(nativeTrim,owner,{6000,9000});check(unequal.unique()&&!unequal.occurrences.first().sourceKnown,"unequal null-speed spans cannot mint source map");
    nativeRow.remove("sourceDurationMs");nativeRows[2]=nativeRow;nativeTrim["clips"]=nativeRows;
    const auto absent=O::Frozen::freeze(nativeTrim,"project-current",owner,scope,ranges).exactTimeline(nativeTrim,owner,{6000,9000});check(absent.unique()&&!absent.occurrences.first().sourceKnown,"null speed without native exact span remains unknown");
    changed=d;rows=changed.value("clips").toArray();row=rows[2].toObject();row["disabled"]=true;rows[2]=row;changed["clips"]=rows;
    const auto disabled=O::Frozen::freeze(changed,"project-current",owner,scope,ranges);check(disabled.ready()&&disabled.sourceObservation(changed,owner,obs(changed,2800)).unique(),"known disabled occurrence excluded from visual selection");
    auto duplicate=d;rows=duplicate.value("clips").toArray();rows.append(rows.first());duplicate["clips"]=rows;check(!O::Frozen::freeze(duplicate,"project-current",owner,scope,ranges).ready(),"duplicate raw clip id rejected");
    check(!O::Frozen::freeze(d,"foreign-project",owner,scope,ranges).ready(),"foreign project rejected");
    std::cout<<"PASS occurrence scope source vs timeline identity, current binding, ambiguity, privacy and negatives\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
