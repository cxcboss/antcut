// Source-only isolated test. Register/run only after review; this exercises
// actual Edit::apply/diff/replay in memory, not Store or rendered-media proof.
#include "../src/core/timelineunderstanding.h"
#include <QCoreApplication>
#include <cstdio>
#include <stdexcept>

using namespace TimelineUnderstandingProjection;
namespace {
void check(bool ok,const char*name){if(!ok)throw std::runtime_error(name);}
QJsonObject asset(const QString&id,const QString&path){
    return {{"id",id},{"kind","video"},{"path",path},{"durationMs",10000},{"hasAudio",true}};
}
QJsonObject clip(const QString&id,const QString&aid,qint64 start,qint64 in,qint64 duration,const QString&track="video"){
    return {{"id",id},{"assetId",aid},{"track",track},{"startMs",start},{"inMs",in},
            {"durationMs",duration},{"volume",1.0}};
}
QJsonObject row(const Projection&p,const QString&id){
    for(auto v:p.payload["clips"].toArray())if(v.toObject()["id"]==id)return v.toObject();return {};
}
QJsonObject map(const Projection&p,const QString&id,int index=0){
    return row(p,id)["sourceMappings"].toArray().at(index).toObject();
}
QJsonObject firstRef(const QJsonObject&m){return m["sourceEvidence"].toArray().first().toObject();}
void replace(QJsonObject&d,const QString&id,const QJsonObject&next){
    auto rows=d["clips"].toArray();for(qsizetype i=0;i<rows.size();++i)
        if(rows[i].toObject()["id"]==id){rows[i]=next;d["clips"]=rows;return;}
    throw std::runtime_error("missing row");
}
QJsonObject get(const QJsonObject&d,const QString&id){
    for(auto v:d["clips"].toArray())if(v.toObject()["id"]==id)return v.toObject();return {};
}
void revision(QJsonObject&d,qint64 n){d["revision"]=n;}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    try{
        auto d=Edit::newDocument("PRIVATE_PROJECT_NAME");d["id"]="project-A";revision(d,17);
        const auto a=asset("A","/Users/PRIVATE-source.mov"),b=asset("B","/tmp/PRIVATE-peer.mov");
        d["assets"]=QJsonArray{a,b};
        auto c1=clip("C1","A",0,1000,2000), c2=clip("C2","A",4000,1500,1000);
        c1["look"]=QJsonObject{{"preset","warm"},{"brightness",.1},{"path","/tmp/PRIVATE-look"}};
        c1["fadeInMs"]=40;c1["fadeOutMs"]=80;c1["audioFadeInMs"]=20;c1["audioFadeOutMs"]=30;
        c1["audioEffects"]=QJsonArray{"echo"};c1["mixEnvelope"]=QJsonArray{QJsonObject{{"atMs",0},{"db",-3},{"path","/tmp/PRIVATE-mix"}}};
        auto inactive=clip("OFF","A",6000,1300,500);inactive["disabled"]=true;
        auto subtitle=clip("S1","",200,0,1200,"subtitle");
        subtitle["text"]="现有字幕";subtitle["fontSize"]=28;subtitle["color"]="#ffffff";subtitle["outlineEnabled"]=true;
        subtitle["transcribedFrom"]="C1";
        auto badSubtitle=clip("S2","",1300,0,300,"subtitle");badSubtitle["text"]="/etc/PRIVATE-caption/file";
        auto peer=clip("PRIVATE_CLIP","B",3000,0,500);peer["text"]="PRIVATE_PEER_TEXT";
        d["clips"]=QJsonArray{c1,peer,c2,inactive,subtitle,badSubtitle};
        const QSet<QString> allowed{"C1","C2","OFF","S1","S2"};
        const QHash<QString,QList<Interval>> ranges{{"A",{{1300,1800},{2200,2500}}}};
        const QString content(64,'a'),wrongContent(64,'b');
        const auto ah=ScopeEvidence::snapshotHash(a);
        const QList<SourceReference> refs{
            {"A",ah,"/tmp/PRIVATE-ref-1",content,{1600,1700}},
            {"A",ah,"/tmp/PRIVATE-unscoped-ref",content,{1700,2300}},
            {"A",ah,"/tmp/PRIVATE-wrong-byte-ref",wrongContent,{2300,2400}},
            {"B",ScopeEvidence::snapshotHash(b),"/tmp/PRIVATE-peer-ref",content,{0,100}},
        };
        const auto scope=FrozenScope::freeze(d,"project-A",17,allowed,ranges);
        const auto p=scope.project(d,refs,{{"A",content},{"B",content}});
        check(p.current&&p.payload["clips"].toArray().size()==5,"initial scope");
        check(p.privateReferences.size()==1&&p.privateReferences.first().storageReference=="/tmp/PRIVATE-ref-1","qualified reference only");
        check(map(p,"C1")["sourceRange"]==json({1300,1800})&&
              map(p,"C1")["timelineSampleRange"]==json({300,800}),"initial affine clip1");
        check(map(p,"C2")["sourceRange"]==json({1500,1800})&&
              map(p,"C2")["timelineSampleRange"]==json({4000,4300}),"repeated source clip2");
        const auto r1=firstRef(map(p,"C1")),r2=firstRef(map(p,"C2"));
        check(r1["alias"]==r2["alias"]&&r1["sourceRange"]==json({1600,1700}),"same immutable source alias");
        check(r1["timelineSampleRange"]==json({600,700})&&r2["timelineSampleRange"]==json({4100,4200}),"same source maps twice");
        check(row(p,"C1")["volume"]==1&&row(p,"C1")["muted"]==false&&
              row(p,"C1")["audioFadeInMs"]==20&&row(p,"C1")["fadeInMs"]==40,"actual configured audio metadata");
        check(row(p,"C1")["renderedEffectStatus"]=="not_observed"&&row(p,"C1")["look"].toObject()["preset"]=="warm","effect metadata only");
        check(row(p,"OFF")["mappingStatus"]=="inactive"&&!row(p,"OFF").contains("sourceMappings"),"disabled row no source evidence");
        check(row(p,"S1")["text"]=="现有字幕"&&row(p,"S1")["transcribedFrom"]=="C1"&&
              row(p,"S1")["fontSize"]==28&&row(p,"S1")["mappingStatus"]=="not_applicable","editable caption metadata");
        check(row(p,"S2")["captionTextStatus"]=="withheld_or_unknown"&&!row(p,"S2").contains("text"),"path literal withheld");
        const auto wire=QJsonDocument(p.payload).toJson(QJsonDocument::Compact);
        check(!wire.contains("PRIVATE")&&!wire.contains(content.toUtf8())&&!wire.contains(ah.toUtf8()),"no raw private values");
        check(!scope.project(d,refs,{{"A",wrongContent}}).payload["clips"].toArray().isEmpty(),"nominal metadata independent of source identity");
        const auto missing=scope.project(d,refs,{});check(missing.current&&missing.privateReferences.isEmpty()&&
              !map(missing,"C1").contains("sourceEvidence"),"no source knowledge without independent fresh bytes");
        const auto sameRevisionChanged=[&]{auto x=d;auto c=c1;c["volume"]=.5;replace(x,"C1",c);return x;}();
        check(!scope.project(sameRevisionChanged).current,"same revision row mutation stale");
        auto opened=d;opened["openedAt"]="different";check(scope.project(opened).current,"opening is not edit");
        auto newer=d;revision(newer,18);check(!scope.project(newer).current,"revision stale");
        auto other=d;other["id"]="project-B";check(!scope.project(other).current,"project isolation");
        check(!FrozenScope::freeze(d,"project-A",17,{"unknown"},ranges).project(d).current,"unknown explicit clip denied");
        check(!FrozenScope::freeze(d,"project-A",17,allowed,{{"A",{{0,10001}}}}).project(d).current,"source beyond asset denied");

        // Native manual edit -> AI-style command -> further manual edit.
        // Actual Edit operations, followed by explicit revision bumps just
        // as the Store would do; no claim of real Store commit/receipt here.
        auto edited=d;
        Edit::apply(edited,"setSpeed",{{"clipId","C1"},{"speed",2.0}});
        Edit::apply(edited,"volume",{{"clipId","C1"},{"volume",0.0}});
        Edit::apply(edited,"trim",{{"clipId","C1"},{"inMs",1200},{"durationMs",600}});
        Edit::apply(edited,"move",{{"clipId","C2"},{"startMs",5000}});
        check(get(edited,"C1")["sourceDurationMs"]==1200&&get(edited,"C1")["durationMs"]==600,"native stored span");
        revision(edited,18);
        check(!scope.project(edited).current,"old projection refuses edited timeline");
        const auto editedScope=FrozenScope::freeze(edited,"project-A",18,allowed,ranges);
        const auto next=editedScope.project(edited,refs,{{"A",content}});
        check(next.current&&row(next,"C1")["durationMs"]==600&&row(next,"C1")["muted"]==true,"edited metadata current");
        check(map(next,"C1")["sourceAnchorMs"]==1200&&map(next,"C1")["sourceSpanMs"]==1200&&
              map(next,"C1")["timelineSpanMs"]==600&&map(next,"C1")["timelineSampleRange"]==json({50,300}),"2x trimmed exact affine");
        check(map(next,"C2")["timelineSampleRange"]==json({5000,5300}),"actual move reflected");
        const auto delta=Edit::diff(d,edited);auto undone=edited;
        check(Edit::replay(undone,delta,true)==0,"native undo replay");revision(undone,19);
        check(undone["clips"]==d["clips"],"undo native rows restored");
        auto undoneScope=FrozenScope::freeze(undone,"project-A",19,allowed,ranges);
        const auto un=undoneScope.project(undone,refs,{{"A",content}});
        check(un.current&&map(un,"C1")==map(p,"C1")&&!scope.project(undone).current,"undo new revision does not revive stale scope");
        check(Edit::replay(undone,delta,false)==0,"native redo replay");revision(undone,20);
        const auto redo=FrozenScope::freeze(undone,"project-A",20,allowed,ranges).project(undone,refs,{{"A",content}});
        check(redo.current&&map(redo,"C1")==map(next,"C1"),"redo reconstructs no duplicate timeline");

        auto detached=d;Edit::apply(detached,"detachAudio",{{"clipId","C1"}});revision(detached,21);
        QString sound;
        for(auto v:detached["clips"].toArray()){const auto c=v.toObject();if(c["separatedFrom"]=="C1")sound=c["id"].toString();}
        check(!sound.isEmpty(),"native detached audio row");
        auto withSound=allowed;withSound.insert(sound);
        const auto separate=FrozenScope::freeze(detached,"project-A",21,withSound,ranges).project(detached);
        check(separate.current&&row(separate,"C1")["audioDetached"]==true&&row(separate,sound)["track"]=="audio"&&
              row(separate,sound)["separatedFrom"]=="C1","detach metadata reflects actual separate row");

        auto transitioning=d;auto left=clip("C1","A",0,1000,1000),right=clip("C2","A",1000,1500,1000);
        right["transition"]=QJsonObject{{"id","dissolve"},{"fromClipId","C1"},{"durationMs",300}};
        transitioning["clips"]=QJsonArray{left,right};revision(transitioning,22);
        const auto tr=FrozenScope::freeze(transitioning,"project-A",22,{"C1","C2"},ranges).project(transitioning,refs,{{"A",content}});
        check(tr.current&&row(tr,"C1")["mappingStatus"]=="unknown_transition"&&
              row(tr,"C2")["mappingStatus"]=="unknown_transition"&&tr.privateReferences.isEmpty(),"dissolve overlap not single-source certainty");
        auto reverse=d;auto bad=c1;bad["reverse"]=true;replace(reverse,"C1",bad);revision(reverse,23);
        const auto rev=FrozenScope::freeze(reverse,"project-A",23,allowed,ranges).project(reverse);
        check(rev.current&&row(rev,"C1")["mappingStatus"]=="unknown_rate_or_bounds","unsupported reverse explicit unknown");
        // Fractional source range may have no integer timeline sample.
        const NominalMap tiny{{0,1},{0,100},100,1};
        check(sampleRangeJson(tiny,{1,2}).isNull(),"no invented millisecond sample");
        std::puts("TIMELINE_UNDERSTANDING_PROJECTION native_edit_diff_replay=1 source_ref_privacy=1");
        return 0;
    }catch(const std::exception&e){std::fprintf(stderr,"%s\n",e.what());return 1;}
}
