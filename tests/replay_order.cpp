#include "core/edits.h"
#include "core/store.h"
#include "media/speechevidence.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <algorithm>
#include <random>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

namespace {
void check(bool condition, const QString &message) {
    if (!condition) throw std::runtime_error(message.toStdString());
}
QJsonObject row(const QString &id, const QString &track = "subtitle", int at = 0, const QString &asset = {}) {
    QJsonObject c{{"id", id}, {"track", track}, {"startMs", at}, {"durationMs", 1000}, {"text", id+" 字幕"}};
    if (!asset.isEmpty()) {
        c["assetId"] = asset;
        c["inMs"] = 0;
        c["volume"] = 1;
    }
    return c;
}
QJsonObject asset(const QString &id, const QString &kind = "video") {
    return {{"id", id}, {"kind", kind}, {"name", id+" 原片"}, {"durationMs", 6000}, {"fps", 30}};
}
QJsonArray ordered(const QJsonArray &rows, const QStringList &ids) {
    QJsonArray out;
    for (const auto &id : ids) {
        bool found = false;
        for (const auto &v : rows) if (v.toObject().value("id") == id) {
            out.append(v);
            found = true;
            break;
        }
        check(found, "fixture missing " + id);
    }
    return out;
}
QStringList ids(const QJsonArray &rows) {
    QStringList out;
    for (const auto &v : rows) out << v.toObject().value("id").toString();
    return out;
}
QJsonObject changed(QJsonObject d, const QString &space, const QString &id, const QString &field, const QJsonValue &value) {
    auto list=d.value(space).toArray();
    for (qsizetype i=0;i<list.size();++i) {
        auto item=list.at(i).toObject();
        if (item.value("id")!=id) continue;
        item.insert(field,value);
        list[i]=item;
        d[space]=list;
        return d;
    }
    throw std::runtime_error("fixture target absent");
}
QJsonObject editingData(QJsonObject d) {
    for (const auto *key : {"createdAt","updatedAt","openedAt","revision"}) d.remove(key);
    return d;
}
void same(const QJsonObject &actual, const QJsonObject &expected, const QString &label) {
    for (const auto &space : {QStringLiteral("assets"),QStringLiteral("clips")}) {
        if (actual.value(space)!=expected.value(space)) {
            const auto a=ids(actual.value(space).toArray()),b=ids(expected.value(space).toArray());
            throw std::runtime_error((label+" "+space+" actual=["+a.join(",")+"] expected=["+b.join(",")+"]").toStdString());
        }
    }
    check(editingData(actual)==editingData(expected), label+" non-history project properties differ");
}
void exactRoundTrip(const QJsonObject &before,const QJsonObject &after,const QString &label) {
    const auto delta=Edit::diff(before,after);
    check(!delta.isEmpty(),label+" disappeared from history");
    auto undo=after;
    check(Edit::replay(undo,delta,true)==0,label+" undo conflict despite matching input");
    same(undo,before,label+" undo");
    check(Edit::replay(undo,delta,true)==0,label+" idempotent undo conflict");
    same(undo,before,label+" idempotent undo");
    check(Edit::replay(undo,delta,false)==0,label+" redo conflict despite matching input");
    same(undo,after,label+" redo");
    check(Edit::replay(undo,delta,false)==0,label+" idempotent redo conflict");
    same(undo,after,label+" idempotent redo");
    auto forward=before;
    check(Edit::replay(forward,delta,false)==0,label+" forward replay conflict");
    same(forward,after,label+" forward");
}
QJsonObject readDoc(const QString &path) {
    QFile f(path);
    check(f.open(QIODevice::ReadOnly),"cannot open explicit synthetic document");
    QJsonParseError error{};
    auto value=QJsonDocument::fromJson(f.readAll(),&error).object();
    check(error.error==QJsonParseError::NoError&&!value.isEmpty(),"invalid synthetic JSON");
    return value;
}
QJsonObject simpleEight() {
    auto d=Edit::newDocument("reorder fixture");
    d["id"]="order-eight";
    d["formatManual"]=true;
    d["fpsAutomatic"]=false;
    QJsonArray assets,clips;
    for (int i=1;i<=8;++i) {
        const auto id=QString::number(i);
        assets.append(asset("a"+id));
        clips.append(row(id,"video",(i-1)*1000,"a"+id));
    }
    d["assets"]=assets;
    d["clips"]=clips;
    return d;
}
QJsonObject compactEight(const QJsonObject &before) {
    auto out=before;
    out["clips"]=ordered(before.value("clips").toArray(),{"3","5","1","7"});
    for (int i=0;i<4;++i) out=changed(out,"clips",QStringList{"3","5","1","7"}.at(i),"startMs",i*1000);
    return out;
}
bool isOrder(const QJsonValue &v) { return v.toObject().value("space")=="entityOrder"; }
QJsonObject orderOf(const QJsonArray &patch,const QString &space) {
    for(const auto &v:patch) {
        const auto op=v.toObject();
        if(isOrder(v)&&op.value("entitySpace")==space) return op;
    }
    return {};
}
QJsonArray replaceOrder(QJsonArray patch,const QString &space,const QJsonObject &op) {
    for(qsizetype i=0;i<patch.size();++i)
        if(isOrder(patch.at(i))&&patch.at(i).toObject().value("entitySpace")==space) {
            patch[i]=op;
            return patch;
        }
    throw std::runtime_error("order fixture not found");
}
QJsonObject sameTime() {
    auto d=Edit::newDocument("same-time layers");
    d["id"]="same-time-order";
    d["formatManual"]=true;d["fpsAutomatic"]=false;
    d["assets"]=QJsonArray{asset("base"),asset("red"),asset("blue"),asset("toneA","audio"),asset("toneB","audio"),asset("unused")};
    auto red=row("red-overlay","video",0,"red"),blue=row("blue-overlay","video",0,"blue");
    red["videoLane"]="layer-red";blue["videoLane"]="layer-blue";
    red["videoLaneOrder"]=1;blue["videoLaneOrder"]=1;
    d["clips"]=QJsonArray{row("cap-a"),row("music-a","audio",0,"toneA"),
        red,row("base","video",0,"base"),row("cap-b"),blue,row("voice-b","voice",0,"toneB")};
    return d;
}
QJsonObject permuted(const QJsonObject &d) {
    auto out=d;
    out["clips"]=ordered(d.value("clips").toArray(),{"voice-b","blue-overlay","cap-b","base","red-overlay","music-a","cap-a"});
    out["assets"]=ordered(d.value("assets").toArray(),{"unused","toneB","blue","base","red","toneA"});
    return out;
}
void pureAndStructural() {
    const auto before=sameTime(),pure=permuted(before);
    exactRoundTrip(before,pure,"pure equal-position video/audio/caption and asset reorder");
    const auto delta=Edit::diff(before,pure);
    check(delta.size()==2&&isOrder(delta.at(0))&&isOrder(delta.at(1)),
          "pure permutations did not get just two order records");
    check(SpeechEvidence::textWriteReceipt(delta).isEmpty(),"pure order became a speech write receipt");
    for(const auto &space:{QStringLiteral("assets"),QStringLiteral("clips")}) {
        const auto op=orderOf(delta,space);
        check(op.size()==5&&op.value("version")==1&&op.value("beforeOrder").toArray().size()==before.value(space).toArray().size()&&
              op.value("afterOrder").toArray().size()==pure.value(space).toArray().size(),
              "invalid versioned order metadata");
    }
    auto structural=pure;
    QJsonArray assets=structural.value("assets").toArray();
    assets.removeAt(ids(assets).indexOf("unused"));
    assets.insert(2,asset("green"));
    structural["assets"]=assets;
    auto clips=structural.value("clips").toArray();
    clips.removeAt(ids(clips).indexOf("cap-a"));
    auto green=row("green-overlay","video",0,"green");
    green["videoLane"]="layer-green";green["videoLaneOrder"]=1;
    clips.insert(3,green);
    structural["clips"]=clips;
    structural=changed(structural,"clips","cap-b","text","新字幕，保留同层级");
    structural=changed(structural,"assets","blue","name","重新命名素材");
    structural["name"]="new project name";
    exactRoundTrip(before,structural,"mixed reordered common rows/added clip and asset/removed rows/field");
    check(SpeechEvidence::textWriteReceipt(Edit::diff(before,structural)).size()==1,
          "text receipt included internal IDs");
    // Removing an asset together with its overlay, restoring it before its
    // referenced row, and reversing again must respect exact IDs and order.
    auto removed=structural;
    assets=removed.value("assets").toArray();assets.removeAt(ids(assets).indexOf("red"));removed["assets"]=assets;
    clips=removed.value("clips").toArray();clips.removeAt(ids(clips).indexOf("red-overlay"));removed["clips"]=clips;
    exactRoundTrip(before,removed,"removed and restored referenced asset and overlay");
    std::cout<<"PASS pure and mixed structural order, equal-position layers, asset references and fact receipts\n";
}
void automaticRateAndLargeOrder() {
    auto before=Edit::newDocument("automatic rate follows exact asset order");
    before["fpsAutomatic"]=true;
    auto slow=asset("first"),fast=asset("second");slow["fps"]=24;fast["fps"]=60;
    before["assets"]=QJsonArray{slow,fast};
    Edit::updateFrameRate(before);
    check(before.value("fps")==24,"automatic initial rate");
    auto after=before;
    after["assets"]=QJsonArray{fast,slow};Edit::updateFrameRate(after);
    check(after.value("fps")==60,"automatic reordered rate");
    exactRoundTrip(before,after,"asset order changes first available auto frame rate");
    auto live=after;
    auto manual=asset("manual");manual["fps"]=120;
    auto rows=after.value("assets").toArray();rows.insert(0,manual);
    live["assets"]=rows;Edit::updateFrameRate(live);
    const auto preserved=live;
    check(Edit::replay(live,Edit::diff(before,after),true)==2,"manual first asset and derived frame rate not protected");
    same(live,preserved,"later manual asset and 120fps retained");

    auto large=Edit::newDocument("large exact entity order");
    large["formatManual"]=true;large["fpsAutomatic"]=false;
    QJsonArray orderedRows,reversed;
    for(int i=0;i<10000;++i)orderedRows.append(row("caption-"+QString::number(i)));
    for(qsizetype i=orderedRows.size();i>0;--i)reversed.append(orderedRows.at(i-1));
    large["clips"]=orderedRows;
    auto largeReordered=large;largeReordered["clips"]=reversed;
    check(Edit::diff(large,largeReordered).size()==1&&isOrder(Edit::diff(large,largeReordered).at(0)),
          "large permutation should be one private order record");
    exactRoundTrip(large,largeReordered,"10000 same-time rows, no sort-by-time");
    const auto one=changed(large,"clips","caption-5000","text","一处字段");
    check(Edit::diff(large,one).size()==1&&!isOrder(Edit::diff(large,one).at(0)),
          "large field-only delta should not contain metadata");
    exactRoundTrip(large,one,"large field-only old representation");
    std::cout<<"PASS automatic frame rate and 10,000 exact equal-time rows, field-only metadata-free\n";
}
void legacy() {
    auto before=sameTime(),after=before;
    auto clips=before.value("clips").toArray(),assets=before.value("assets").toArray();
    const auto removedClip=clips.at(1),removedAsset=assets.at(3);
    clips.removeAt(1);assets.removeAt(3);
    auto insertedAsset=asset("new-sound","audio"), insertedClip=row("new-sound-clip","audio",0,"new-sound");
    assets.insert(3,insertedAsset); clips.insert(3,insertedClip);
    after["clips"]=clips; after["assets"]=assets;
    after=changed(after,"clips","cap-b","text","已修改");
    // Exact historical v0.8.8 schema: no order extension.
    const QJsonArray oldPatch{
        QJsonObject{{"space","assets"},{"id","toneA"},{"before",removedAsset},{"index",3}},
        QJsonObject{{"space","assets"},{"id","new-sound"},{"after",insertedAsset},{"index",3}},
        QJsonObject{{"space","clips"},{"id","music-a"},{"before",removedClip},{"index",1}},
        QJsonObject{{"space","clips"},{"id","cap-b"},{"field","text"},{"before","cap-b 字幕"},{"after","已修改"}},
        QJsonObject{{"space","clips"},{"id","new-sound-clip"},{"after",insertedClip},{"index",3}}
    };
    auto restored=after;
    check(Edit::replay(restored,oldPatch,true)==0,"legacy undo conflict");
    same(restored,before,"legacy undo");
    check(Edit::replay(restored,oldPatch,false)==0,"legacy redo conflict");
    same(restored,after,"legacy redo");
    const auto generated=Edit::diff(before,after);
    QJsonArray ordinary;
    for(const auto &v:generated)if(!isOrder(v))ordinary.append(v);
    check(ordinary==oldPatch,"old structural row/index format changed");
    exactRoundTrip(before,after,"new mixed asset swap exact");
    // A new mixed swap with nonsame indexes needs final order even though
    // surviving asset order is unchanged: restore referenced assets first,
    // remove old assets last, then position the actual resulting entities.
    auto shifted=after;
    assets=shifted.value("assets").toArray();const auto added=assets.takeAt(3);assets.insert(4,added);shifted["assets"]=assets;
    check(!orderOf(Edit::diff(before,shifted),"assets").isEmpty(),"missing mixed asset order metadata");
    exactRoundTrip(before,shifted,"asset add-before-remove index shift");
    // Field-only and simple inserts/removes still generate historical
    // ordinary deltas, with no long ID arrays.
    auto field=changed(before,"clips","cap-b","text","更新");
    check(Edit::diff(before,field).size()==1 && !isOrder(Edit::diff(before,field).at(0)),
          "field-only delta lost fast path");
    auto append=before;assets=append.value("assets").toArray();assets.insert(1,asset("append-unused"));append["assets"]=assets;
    check(Edit::diff(before,append).size()==1&&!isOrder(Edit::diff(before,append).at(0)),"pure asset insert unnecessary metadata");
    exactRoundTrip(before,append,"pure asset insertion");
    exactRoundTrip(append,before,"pure asset removal");
    std::cout<<"PASS legacy v0.8.8 exact ordinary format; new mixed asset turnover, pure insert/remove, fields\n";
}
void conditional() {
    const auto before=sameTime();
    auto after=permuted(before);
    // Clip-only order to allow precise protected-asset assertions.
    after["assets"]=before.value("assets");
    after=changed(after,"clips","cap-b","text","AI 字幕");
    const auto delta=Edit::diff(before,after);
    auto manual=changed(after,"clips","cap-b","text","人工保留字幕");
    check(Edit::replay(manual,delta,true)==1,"later field change was not the single conflict");
    auto expected=changed(before,"clips","cap-b","text","人工保留字幕");
    same(manual,expected,"conditional reorder preserves later field content");
    // An inserted unknown row occupies a deliberate position in the live
    // document. Do not erase it or reinterpret its layer adjacency.
    manual=after;
    auto clips=manual.value("clips").toArray();clips.insert(2,row("manual-extra"));manual["clips"]=clips;
    expected=changed(manual,"clips","cap-b","text","cap-b 字幕");
    check(Edit::replay(manual,delta,true)==1,"unknown inserted row should conflict with order only");
    same(manual,expected,"manual extra row and adjacency");
    manual=after;
    clips=manual.value("clips").toArray();clips.removeAt(ids(clips).indexOf("cap-a"));manual["clips"]=clips;
    expected=changed(manual,"clips","cap-b","text","cap-b 字幕");
    check(Edit::replay(manual,delta,true)==1,"later removed row should conflict with order");
    same(manual,expected,"manual missing row");
    manual=after;
    manual["clips"]=ordered(after.value("clips").toArray(),
        {"blue-overlay","voice-b","cap-b","base","red-overlay","music-a","cap-a"});
    expected=changed(manual,"clips","cap-b","text","cap-b 字幕");
    check(Edit::replay(manual,delta,true)==1,"later manual permutation was overwritten");
    same(manual,expected,"manual repositioning");
    // If a later edit already restored the original order, only independent
    // property changes are needed; the order operation is idempotent.
    manual=changed(before,"clips","cap-b","text","AI 字幕");
    check(Edit::replay(manual,delta,true)==0,"already restored order counted as conflict");
    same(manual,before,"already-restored order");
    // A recorded added clip was subsequently changed by a person. It may
    // not be removed merely to force the target ID ordering.
    auto structural=after;
    clips=structural.value("clips").toArray();
    clips.removeAt(ids(clips).indexOf("cap-a"));clips.insert(1,row("generated"));structural["clips"]=clips;
    auto protectedRow=changed(structural,"clips","generated","text","人工修改保留");
    const auto mixed=Edit::diff(before,structural);
    check(Edit::replay(protectedRow,mixed,true)>=2,"changed added row/order should conflict");
    const auto restoredClips=protectedRow.value("clips").toArray();
    check(ids(restoredClips).contains("generated")&&ids(restoredClips).contains("cap-a"),"manual row lost or original insert skipped");
    const auto manualGenerated=restoredClips.at(ids(restoredClips).indexOf("generated")).toObject();
    check(manualGenerated.value("text")=="人工修改保留","manual generated text overwritten");
    auto liveIds=ids(restoredClips);liveIds.removeAll("cap-a");
    check(liveIds==ids(structural.value("clips").toArray()),"conflict reordered surviving manual rows");
    // Apply the opposite-direction conditional order protection as well.
    manual=before;
    manual["clips"]=ordered(before.value("clips").toArray(),
        {"music-a","cap-a","red-overlay","base","cap-b","blue-overlay","voice-b"});
    expected=changed(manual,"clips","cap-b","text","AI 字幕");
    check(Edit::replay(manual,delta,false)==1,"later manual order was overwritten on redo");
    same(manual,expected,"conditional redo");
    // Restoring a duration can collide with a later manually inserted clip
    // in the available gap. Keep both original live timing and all absent
    // optional fields, and never reorder across the extra manual row.
    const auto eight=simpleEight();
    auto gap=eight;
    gap["clips"]=ordered(eight.value("clips").toArray(),{"3","2","1","4","5","6","7","8"});
    gap=changed(gap,"clips","1","durationMs",600);
    const auto gapDelta=Edit::diff(eight,gap);
    auto liveGap=gap;
    auto gapRows=gap.value("clips").toArray();
    auto preserve=row("manual-gap","video",700,"a1");preserve["durationMs"]=200;
    gapRows.insert(1,preserve);liveGap["clips"]=gapRows;
    const auto beforeReplay=liveGap;
    check(Edit::replay(liveGap,gapDelta,true)==2,"video collision and order conflict were not independently reported");
    same(liveGap,beforeReplay,"manual timing gap and exact optional fields preserved");
    std::cout<<"PASS conditional later fields, insert/missing/permutation, failed structural removal, redo and timing collision\n";
}
void malformed() {
    const auto before=sameTime();
    auto after=permuted(before);
    after["assets"]=before.value("assets");
    after=changed(after,"clips","cap-b","text","AI 字幕");
    after["name"]="new name";
    const auto delta=Edit::diff(before,after);
    const auto order=orderOf(delta,"clips");
    for(int i=0;i<5;++i) {
        auto malformed=order;
        switch(i) {
        case 0: malformed["version"]=2; break;
        case 1: {auto list=malformed.value("beforeOrder").toArray();list[1]=list.at(0);malformed["beforeOrder"]=list;break;}
        case 2: {auto list=malformed.value("afterOrder").toArray();list[0]=17;malformed["afterOrder"]=list;break;}
        case 3: malformed["beforeOrder"]=QJsonValue::Null;break;
        case 4: malformed["afterOrder"]=malformed.value("beforeOrder");break;
        }
        auto live=after;
        check(Edit::replay(live,replaceOrder(delta,"clips",malformed),true)>=2,"malformed order was accepted");
        check(live.value("clips")==after.value("clips")&&live.value("name")==before.value("name"),
              "malformed ordered space changed or independent project field lost");
    }
    auto ambiguousDelta=delta;ambiguousDelta.append(order);
    auto live=after;
    check(Edit::replay(live,ambiguousDelta,true)>=3&&live.value("clips")==after.value("clips")&&live.value("name")==before.value("name"),
          "duplicate order metadata not rejected");
    for(const auto &unsafe:QJsonArray{
        QJsonObject{{"space","project"},{"field","clips"},{"before",before.value("clips")},{"after",after.value("clips")}},
        QJsonObject{{"space","clips"},{"id","cap-b"},{"field","id"},{"before","cap-z"},{"after","cap-b"}}
    }) {
        auto mixed=delta;mixed.append(unsafe);
        live=after;
        check(Edit::replay(live,mixed,true)>=3&&live.value("clips")==after.value("clips")&&live.value("name")==before.value("name"),
              "mixed direct array/id write changed ordered namespace");
    }
    for(int i=0;i<3;++i) {
        live=after;
        auto clips=live.value("clips").toArray();
        auto corrupt=clips.at(1).toObject();
        if(i==0) corrupt["id"]=clips.at(0).toObject().value("id");
        if(i==1) corrupt.remove("id");
        if(i==2) corrupt["id"]=42;
        clips[1]=corrupt;live["clips"]=clips;
        check(Edit::replay(live,delta,true)>=2&&live.value("clips")==clips&&live.value("name")==before.value("name"),
              "corrupt live identity was guessed");
    }
    // A missing/non-array table is not the same as an empty table. Do not
    // materialize a null field or infer auto-rate from unknown order.
    live=after;live.remove("clips");live["fpsAutomatic"]=true;
    const auto corruptMissing=live;
    check(Edit::replay(live,delta,true)>=2&&!live.contains("clips")&&
          live.value("fps")==corruptMissing.value("fps")&&live.value("name")==before.value("name"),
          "malformed absent clip table was materialized");
    // A malformed asset namespace cannot authorize restoring a clip
    // against two indistinguishable source IDs.
    auto original=before, result=before;
    auto assets=before.value("assets").toArray();
    result["assets"]=ordered(assets,{"red","base","blue","toneA","toneB","unused"});
    auto clips=before.value("clips").toArray();
    clips.removeAt(ids(clips).indexOf("red-overlay"));result["clips"]=clips;
    auto refPatch=Edit::diff(original,result);
    live=result;
    assets=live.value("assets").toArray();assets.append(assets.at(0));live["assets"]=assets;
    check(Edit::replay(live,refPatch,true)>=2 && live.value("assets")==assets && live.value("clips")==clips,
          "ambiguous source reference incorrectly restored");
    // A malformed document doesn't cause generation of speculative order.
    auto badBefore=before,badAfter=before;
    auto bad=badBefore.value("clips").toArray();auto duplicate=bad.at(1).toObject();duplicate["id"]=bad.at(0).toObject().value("id");bad[1]=duplicate;badBefore["clips"]=bad;
    QJsonArray reversed;for(qsizetype i=bad.size();i>0;--i)reversed.append(bad.at(i-1));badAfter["clips"]=reversed;
    check(orderOf(Edit::diff(badBefore,badAfter),"clips").isEmpty(),"malformed IDs created an order record");
    std::cout<<"PASS invalid version/shape/duplicate/mixed identity writes, ambiguous source and independent fields\n";
}
QJsonArray shuffle(const QJsonArray &rows,std::mt19937 &rng) {
    QList<QJsonValue> list;
    for (const auto &v:rows)list.append(v);
    std::shuffle(list.begin(),list.end(),rng);
    QJsonArray out;for(const auto &v:list)out.append(v);
    return out;
}
void permutationFuzz() {
    std::mt19937 rng(0xA7C07u);
    for(int n=0;n<500;++n) {
        auto a=Edit::newDocument("permutation "+QString::number(n));
        a["formatManual"]=true;a["fpsAutomatic"]=false;
        QJsonArray assets,clips;
        const int count=3+int(rng()%45);
        for(int k=0;k<count;++k) {
            const auto id=QString::number(k);
            assets.append(asset("a"+id,k%3?"video":"audio"));
            auto c=row("c"+id,k%3==0?"audio":k%3==1?"subtitle":"video",0,k%3==1?QString():"a"+id);
            if(k%3==2){c["videoLane"]="overlay-"+id;c["videoLaneOrder"]=1;}
            clips.append(c);
        }
        a["assets"]=shuffle(assets,rng);a["clips"]=shuffle(clips,rng);
        auto b=a;
        if(n%3==0) {
            // Remove a referenced row together with its asset, and add
            // a new pair before permuting; no dangling references.
            const int changes=n%2==0?qMin(3,count-2):1;
            for(int k=0;k<changes;++k) {clips.removeAt(0);assets.removeAt(0);}
            for(int k=0;k<changes;++k){
                const auto id=QString::number(k);
                assets.append(asset("new-a"+id,"audio"));clips.append(row("new-c"+id,"audio",0,"new-a"+id));
            }
        }
        if(n%5==0) {
            auto item=clips.at(1).toObject();item["text"]="新文本";clips[1]=item;
            auto itemAsset=assets.at(1).toObject();itemAsset["name"]="新素材名称";assets[1]=itemAsset;
        }
        b["assets"]=shuffle(assets,rng);b["clips"]=shuffle(clips,rng);
        if(a==b)continue;
        exactRoundTrip(a,b,"seeded permutation "+QString::number(n));
    }
    std::cout<<"PASS 500 deterministic permutation cases, same-timing layers and changed membership/fields\n";
}
int replayStored(Store &db,const QString &pid,bool redo,bool round,bool crash=false) {
    const auto entries=db.undoEntries(pid,redo,round);
    check(!entries.isEmpty(),"no history entries");
    auto doc=db.get("documents",pid);
    int conflicts=0;
    db.transaction([&] {
        for(const auto &entry:entries) {
            const auto p=entry.toObject();
            conflicts+=Edit::replay(doc,p.value("patch").toArray(),!redo);
            db.markUndo(p.value("seq").toInteger(),!redo);
        }
        doc["revision"]=doc.value("revision").toInteger()+1;
        db.saveDocument(doc);
        if(crash)std::_Exit(73);
    });
    return conflicts;
}
void storeRound(const QString &executable) {
    QTemporaryDir tmp(QDir::tempPath()+"/antcut-order-test-XXXXXX");
    check(tmp.isValid(),"native Store temp");
    const auto before=sameTime();const auto pid=before.value("id").toString();
    auto first=permuted(before);
    auto final=changed(first,"clips","cap-b","text","改变字幕");
    auto clips=final.value("clips").toArray();
    final["clips"]=ordered(clips,{"red-overlay","base","cap-a","voice-b","blue-overlay","music-a","cap-b"});
    QFile marker(tmp.filePath("synthetic-only"));
    check(marker.open(QIODevice::WriteOnly),"marker");marker.write(pid.toUtf8());marker.close();
    {
        Store db(tmp.path());
        db.transaction([&] {
            db.saveDocument(final);
            db.record(pid,"AI","移动叠层","r",Edit::diff(before,first));
            db.record(pid,"AI","移动字幕","r",Edit::diff(first,final));
        });
        const auto history=db.history(pid,20,true);
        check(history.size()==2&&history.at(1).toObject().value("label")=="移动叠层"&&
              history.at(1).toObject().value("changes").toArray().isEmpty(),
              "pure reorder vanished from history or leaked IDs");
        check(!QJsonDocument(history).toJson().contains("beforeOrder")&&!QJsonDocument(history).toJson().contains("afterOrder")&&
              history.at(0).toObject().value("changes").toArray().size()==1,"history summary leaked internal order arrays or dropped field");
        check(!orderOf(db.undoEntries(pid,false,true).at(1).toObject().value("patch").toArray(),"clips").isEmpty(),
              "persistent replay order metadata missing");
    }
    QProcess child;
    child.start(executable,{"--crash-order-rollback",tmp.path()});
    check(child.waitForStarted()&&child.waitForFinished(30000)&&child.exitStatus()==QProcess::NormalExit&&child.exitCode()==73,
          "injected process exit before commit failed");
    {
        Store db(tmp.path());
        same(db.get("documents",pid),final,"crash rollback document");
        check(db.undoEntries(pid,true,false).isEmpty()&&db.undoEntries(pid,false,true).size()==2,
              "undo history changed by rolled-back process");
        check(replayStored(db,pid,false,true)==0,"native round rollback");
        same(db.get("documents",pid),before,"native round undo");
    }
    {
        Store db(tmp.path());
        same(db.get("documents",pid),before,"cold reopen after round undo");
        check(replayStored(db,pid,true,false)==0,"first step redo");
        same(db.get("documents",pid),first,"first redo step");
        check(replayStored(db,pid,true,false)==0,"second step redo");
        same(db.get("documents",pid),final,"whole original round redone");
    }
    {
        Store db(tmp.path());
        same(db.get("documents",pid),final,"cold reopen redo");
        check(db.undoEntries(pid,true,false).isEmpty(),"unexpected replay");
        check(replayStored(db,pid,false,true)==0,"second round undo");
        auto edited=db.get("documents",pid);same(edited,before,"second round exact");
        auto fork=changed(edited,"clips","cap-a","text","用户分支");
        db.transaction([&]{db.saveDocument(fork);db.record(pid,"用户","手工编辑",{},Edit::diff(edited,fork));});
        check(db.undoEntries(pid,true,false).isEmpty(),"new manual edit did not retire redo");
        check(db.undoEntries("other-project",false,true).isEmpty(),"project order/history escaped scope");
        auto large=simpleEight();large["id"]="history-size";
        auto more=large;
        auto moreClips=more.value("clips").toArray();
        QJsonArray reversed;
        for(qsizetype i=moreClips.size();i>0;--i){
            auto c=moreClips.at(i-1).toObject(); c["text"]="新文本";c["volume"]=0.5;reversed.append(c);
        }
        more["clips"]=reversed;
        const auto largePatch=Edit::diff(large,more);
        db.transaction([&]{db.saveDocument(more);db.record("history-size","AI","多字段和重排","r2",largePatch);});
        const auto projected=db.history("history-size",2,true).at(0).toObject().value("changes").toArray();
        check(projected.size()==8,"history first-eight business field changes lost");
        for(qsizetype i=0;i<projected.size();++i)check(!isOrder(projected.at(i))&&projected.at(i).toObject().value("field")==largePatch.at(i).toObject().value("field"),
              "history business field order changed");
        check(db.undoEntries("history-size",false,true).at(0).toObject().value("patch")==largePatch,
              "private replay metadata or business delta lost");
    }
    std::cout<<"PASS SQLite whole-round abort rollback, exact persisted order/redo/reopen, history projection and fork\n";
}
} // namespace

int main(int argc,char **argv) {
    QCoreApplication app(argc,argv);
    try {
        const auto args=app.arguments();
        if(args.size()==3&&args.at(1)=="--crash-order-rollback") {
            const auto root=args.at(2);
            QFile marker(QDir(root).filePath("synthetic-only"));
            check(QFileInfo(root).fileName().startsWith("antcut-order-test-")&&marker.open(QIODevice::ReadOnly)&&
                  marker.readAll()=="same-time-order","not isolated synthetic Store");
            Store db(root);
            check(db.get("documents","same-time-order").value("id")=="same-time-order","synthetic project missing");
            replayStored(db,"same-time-order",false,true,true);
            return 1;
        }
        if(args.size()==4&&args.at(1)=="--actual") {
            const auto before=readDoc(args.at(2));
            const auto wrapped=readDoc(args.at(3));
            const auto after=wrapped.value("after").isObject()?wrapped.value("after").toObject():wrapped;
            check(before.value("id")==after.value("id"),"fixture project mismatch");
            exactRoundTrip(before,after,"actual 8→4 native creative draft");
            std::cout<<"PASS exact actual before/after arrays, row fields, idempotent reverse and forward\n";
            return 0;
        }
        const auto eight=simpleEight();
        exactRoundTrip(eight,compactEight(eight),"8→4 reused native IDs");
        std::cout<<"PASS 8→4 reordered survivors\n";
        pureAndStructural();
        automaticRateAndLargeOrder();
        legacy();
        conditional();
        malformed();
        permutationFuzz();
        storeRound(app.applicationFilePath());
        return 0;
    } catch(const std::exception &e) {
        std::cerr<<e.what()<<"\n";
        return 1;
    }
}
