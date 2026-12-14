#include "core/edits.h"
#include "core/store.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool b,const char *why){if(!b) throw std::runtime_error(why);}
QJsonObject asset(const char *id){return {{"id",id},{"kind","video"},{"name",QString(id)+".mov"},{"path",QString("/tmp/w22-synthetic-unrendered-")+id+".mov"},{"durationMs",1000},{"fps",25},{"hasAudio",true}};}
QJsonObject row(const QJsonObject &doc,const QString &assetId){for(auto v:doc.value("clips").toArray())if(v.toObject().value("assetId")==assetId)return v.toObject();throw std::runtime_error("clip missing");}
QJsonObject clip(const QJsonObject &d,const QString &id){return row(d,id);}
QJsonObject segment(const char *id){return {{"assetId",id},{"inMs",0},{"durationMs",1000}};}
void exact(const QJsonObject &a,const QJsonObject &b,const char *why){if(a!=b){std::cerr<<"actual="<<QJsonDocument(a).toJson(QJsonDocument::Compact).constData()<<"\nexpected="<<QJsonDocument(b).toJson(QJsonDocument::Compact).constData()<<"\n";throw std::runtime_error(why);}}
QJsonObject fixture(bool disabled){
    auto d=Edit::newDocument("independent move replay");
    Edit::apply(d,"importAssets",{{"assets",QJsonArray{asset("orange"),asset("violet"),asset("cyan")}}});
    check(clip(d,"orange").value("startMs")==0&&clip(d,"violet").value("startMs")==1000&&clip(d,"cyan").value("startMs")==2000,"initial real import placement");
    if(disabled){
        Edit::applyTimelineAction(d,"setClipEnabled",{{"clipId",clip(d,"violet").value("id")},{"enabled",false}});
        Edit::apply(d,"assembleVideo",{{"segments",QJsonArray{segment("orange"),segment("cyan")}}});
        check(clip(d,"violet").value("disabled")==true&&clip(d,"violet").value("startMs")==1000&&clip(d,"cyan").value("startMs")==1000,"native assembly retains disabled overlapping row");
    }
    return d;
}
void move(const QJsonObject&before,QJsonObject&after){
    after=before;
    Edit::apply(after,"move",{{"clipId",clip(before,"orange").value("id")},{"direction","right"}});
    check(clip(after,"orange").value("startMs")==1000,"actual selected clip moved");
}
void run(bool disabled){
    auto before=fixture(disabled),after=before;
    move(before,after);
    auto delta=Edit::diff(before,after);
    check(!delta.isEmpty(),"meaningful move delta");
    if(disabled)check(clip(after,"cyan").value("startMs")==0&&clip(after,"violet").value("startMs")==2000,"actual cyan/orange swap plus retained disabled row");
    QTemporaryDir tmp;check(tmp.isValid(),"isolated real SQLite");Store db(tmp.path());const auto pid=before.value("id").toString();
    db.transaction([&]{db.saveDocument(after);db.record(pid,"AI","move fixture","single-ai-round",delta);});
    check(db.hasSingleActiveAIRoundEdit(pid,"single-ai-round"),"actual persisted single AI round row");
    const auto step=db.undoEntries(pid,false,false).first().toObject(),round=db.undoEntries(pid,false,true).first().toObject();
    check(step==round&&step.value("patch")==delta,"ordinary and round undo select exact same persisted action");
    auto undo=after;const int conflicts=Edit::replay(undo,step.value("patch").toArray(),true);
    std::cout<<(disabled?"disabled-retained":"ordinary")<<" original replay conflicts="<<conflicts<<"\n";
    exact(undo,before,"actual undo not exact");check(conflicts==0,"matching undo reports conflict");
    check(Edit::replay(undo,delta,false)==0,"matching redo reports conflict");exact(undo,after,"actual redo not exact");
    auto manual=after;Edit::apply(manual,"volume",{{"clipId",clip(after,"orange").value("id")},{"volume",0.4}});
    auto expected=before;Edit::apply(expected,"volume",{{"clipId",clip(before,"orange").value("id")},{"volume",0.4}});
    check(Edit::replay(manual,delta,true)==0,"independent manual gain wrongly conflicts");exact(manual,expected,"manual gain lost or timing not undone");
}

QJsonArray withoutEvidence(QJsonArray d){for(qsizetype i=0;i<d.size();++i){auto op=d.at(i).toObject();op.remove("replayOverlap");d[i]=op;}return d;}
void proveMore(){
    auto before=Edit::newDocument("different historical overlapping intervals");
    Edit::apply(before,"importAssets",{{"assets",QJsonArray{asset("orange"),asset("violet"),asset("cyan")}}});
    Edit::applyTimelineAction(before,"setClipEnabled",{{"clipId",clip(before,"violet").value("id")},{"enabled",false}});
    auto shorter=segment("orange");shorter["durationMs"]=700;
    Edit::apply(before,"assembleVideo",{{"segments",QJsonArray{shorter,segment("cyan")}}});
    check(clip(before,"cyan").value("startMs")==700&&clip(before,"violet").value("startMs")==1000,"different historical overlap positions and lengths");
    auto after=before;move(before,after);
    check(clip(after,"violet").value("startMs")==1700,"native displaced disabled clip");
    const auto delta=Edit::diff(before,after),legacy=withoutEvidence(delta);
    check(delta.size()==legacy.size()&&delta!=legacy,"versioned geometry attached to real fields only");
    auto current=after;check(Edit::replay(current,delta,true)==0,"unequal historical overlap exact undo");exact(current,before,"unequal exact geometry");
    check(Edit::replay(current,delta,true)==0,"idempotent historical overlap");exact(current,before,"idempotent exact overlap");
    check(Edit::replay(current,delta,false)==0,"unequal historical overlap redo");exact(current,after,"unequal exact redo");
    // Legacy proves no unchanged disabled topology; preserve prior rows and
    // fail closed rather than silently fabricating nulls or a successful undo.
    current=after;check(Edit::replay(current,legacy,true)>0,"missing proof must not authorize overlap");exact(current,after,"legacy conflict mutated fields");
    // A duration not touched by the original move must nevertheless match
    // the exact snapshot. This is a native subsequent edit, not a forged row.
    current=after;Edit::apply(current,"trim",{{"clipId",clip(current,"cyan").value("id")},{"durationMs",800}});const auto laterDuration=current;
    check(Edit::replay(current,delta,true)>0,"later duration permitted stale geometry");exact(current,laterDuration,"later duration or starts lost");
    // Explicitly enabling the disabled protected row after the AI move makes
    // a true active-active collision if we restored the previous overlap.
    current=after;Edit::applyTimelineAction(current,"setClipEnabled",{{"clipId",clip(current,"violet").value("id")},{"enabled",true}});const auto laterEnabled=current;
    check(Edit::replay(current,delta,true)>0,"two enabled pictures authorized by old disabled proof");exact(current,laterEnabled,"later enabled state lost");
    // New row in the future restored interval: even a valid old pair cannot
    // conceal this third row. A real trim creates a free gap for native add.
    current=after;Edit::apply(current,"trim",{{"clipId",clip(current,"orange").value("id")},{"durationMs",500}});
    Edit::apply(current,"addClip",{{"assetId","orange"},{"startMs",1500},{"durationMs",200}});const auto laterUnrelated=current;
    check(Edit::replay(current,delta,true)>0,"new independent overlapping row was not protected");exact(current,laterUnrelated,"later unrelated row or properties changed");
    // Altering the serialized proof without the matching digest/delta cannot
    // turn a legitimate replay into unauthorized geometry.
    auto tampered=delta;for(qsizetype i=0;i<tampered.size();++i){auto op=tampered.at(i).toObject();if(!op.contains("replayOverlap"))continue;
        auto proofs=op.value("replayOverlap").toArray();auto p=proofs.first().toObject();p["beforeSha256"]=QString(64,'0');proofs[0]=p;op["replayOverlap"]=proofs;tampered[i]=op;}
    current=after;check(Edit::replay(current,tampered,true)>0,"tampered proof authorized overlap");exact(current,after,"tampered overlap mutated live data");
    // Dense malformed unrelated lane cannot bypass the bounded comparison
    // budget, nor permit a partial overlap when some lanes were already read.
    auto dense=after;auto denseRows=dense.value("clips").toArray();
    for(int i=0;i<720;++i)denseRows.append(QJsonObject{{"id",QString("synthetic-dense-%1").arg(i)},
        {"assetId","cyan"},{"track","video"},{"videoLane","unrelated-dense"},{"startMs",0},{"inMs",0},{"durationMs",1000}});
    dense["clips"]=denseRows;current=dense;
    check(Edit::replay(current,delta,true)>0,"overlap budget partly authorized dense replay");exact(current,dense,"dense malformed guard altered rows");
    // Store hard proof persists, ordinary assistant history remains the same
    // sequence, shape and count with no private geometry metadata.
    QTemporaryDir tmp;Store db(tmp.path());const auto pid=before.value("id").toString();db.record(pid,"AI","moves","round",delta);
    check(db.undoEntries(pid,false,false).first().toObject().value("patch")==delta,"exact durable geometry evidence lost");
    for(auto v:db.history(pid,1,true).first().toObject().value("changes").toArray())check(!v.toObject().contains("replayOverlap"),"private replay evidence leaked in public history");
    std::cout<<"unequal overlap, stale duration, enabled conflict, third row, old and tampered evidence: passed\n";
}

}
int main(int argc,char**argv){QCoreApplication app(argc,argv);try{run(false);run(true);proveMore();return 0;}catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}}
