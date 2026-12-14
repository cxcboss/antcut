#include "core/selectedreviewevidence.h"
#include <QCoreApplication>
#include <iostream>
#include <stdexcept>
namespace R=SelectedReviewEvidence;
static void check(bool b,const char*msg){if(!b)throw std::runtime_error(msg);}
static QString h(QChar c){return QString(64,c);}
static QJsonObject sourceProof(){
    return {{"receiptHash",h(u'a')},{"profileHash",h(u'b')},{"heldHash",h(u'c')},{"videoStream",0},
        {"videoTimeBaseNumerator",1},{"videoTimeBaseDenominator",1000},{"audioStream",1},
        {"audioTimeBaseNumerator",1},{"audioTimeBaseDenominator",48000}};
}
static R::Input fixture(int clips=1,qint64 duration=2000){
    R::Input in;
    QJsonArray assets,rows,pieces;
    for(int i=0;i<clips;++i){
        const auto cid="clip-"+QString::number(i),aid="asset-"+QString::number(i);
        assets.append(QJsonObject{{"id",aid},{"kind","video"},{"imported",true},{"path","/private/synthetic/"+aid},
            {"durationMs",40000},{"contentId",h(u'd')}});
        QJsonObject row{{"id",cid},{"assetId",aid},{"track","video"},{"inMs",4000},{"startMs",i*duration},
            {"durationMs",duration},{"volume",1}};
        rows.append(row);row["clipId"]=cid;row["privateSourceProof"]=sourceProof();pieces.append(row);
        in.demands[cid]={R::Visual::Temporal,false,false,false,false};
    }
    in.actual={{"id","project"},{"revision",2},{"clips",rows},{"assets",assets}};
    const auto after=ScopeEvidence::snapshotHash(in.actual);
    in.receipt={{"version",1},{"afterHash",after},{"afterRevision",2}};
    in.actualBinding={{"version",1},{"selectionHash",h(u'e')},{"nativeReceiptHash",SourceUnderstanding::hash(in.receipt)},
        {"afterHash",after},{"selected",pieces}};
    // These are only pure fixtures. Real host callbacks must reconstruct
    // raw receipt and byte/PTS evidence; no native claims made here.
    in.live=[](){return true;};
    in.verifiedPoint=[](const QString&,const QJsonObject&){return true;};
    in.verifiedInterval=[](const QString&,const QJsonObject&){return true;};
    return in;
}
static QJsonObject point(qint64 at,int id=0,QChar pixel=u'f',bool text=false,bool uncertain=false){
    const QJsonObject ts{{"status","exact"},{"pts",at},{"timeBaseNumerator",1},{"timeBaseDenominator",1000}};
    const auto texts=text?QJsonArray{QJsonObject{{"id",0},{"text","合成字样"},{"role","sign"},{"uncertain",uncertain},
        {"box",QJsonValue(QJsonValue::Null)}}}:QJsonArray{};
    return {{"version",1},{"kind","source_sample"},{"sourceDigest",h(u'd')},{"sampleMs",at},{"timestamp",ts},
        {"pixelDigest",h(pixel)},{"observationReceipt",h(u'a')},
        {"frame",QJsonObject{{"id",id},{"sampleMs",at},{"scene","synthetic scene"},{"events",QJsonArray{}},{"visibleText",texts},
            {"origin","provider_frame_observation"},{"coverage","sample_point_only"},{"timestamp",ts}}}};
}
static QJsonObject interval(const R::Input&i,QString kind,qint64 a,qint64 b,QString coverage){
    return {{"version",1},{"kind",kind},{"sourceDigest",h(u'd')},{"startMs",a},{"endMs",b},
        {"receiptHash",h(u'a')},{"basisHash",SourceUnderstanding::hash(i.actualBinding)},{"coverage",coverage}};
}
static QJsonObject row(const R::Result&r){return r.privateRows.first().toObject();}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    try{
        qunsetenv(R::flag);
        auto i=fixture();
        check(!R::enabled()&&!R::qualify(i).valid,"default off");
        qputenv(R::flag,"1");
        i.points["clip-0"]={point(1000),point(4900),point(9000)};
        auto r=R::qualify(i);
        check(r.valid&&!r.eligible&&r.requests.size()==2&&row(r).value("filledCells")==1,"full source three, selected only one");
        for(auto v:r.requests){
            const auto x=v.toObject(),cell=x.value("cell").toObject();
            check(cell.value("startMs").toInteger()>=4000&&cell.value("endMs").toInteger()<=6000&&
                R::covers(cell,cell.value("targetMs").toInteger()),"missing cells only within selected half-open span");
        }
        i.points["clip-0"]={point(4000,0),point(4900,1),point(5999,2)};
        r=R::qualify(i);check(r.valid&&r.eligible&&r.requests.isEmpty()&&row(r).value("sampledVisualStatus")=="sampled_same"&&
            row(r).value("continuousActionVerified")==false,"same actual pixels across distinct times not motion");
        i.points["clip-0"]={point(4000,0),point(4900,1,u'a'),point(5999,2,u'b')};
        r=R::qualify(i);check(r.eligible&&row(r).value("sampledVisualStatus")=="sampled_change"&&row(r).value("creativeGoalVerified")==false,
            "dynamic samples not event truth");
        i.points["clip-0"].append(point(4900,1,u'f'));
        r=R::qualify(i);check(r.valid&&!r.eligible&&row(r).value("pointConflict")==true,"duplicate timestamp conflicting bytes");
        i.points["clip-0"]={point(4000,0),point(4900,1),point(6000,2)};
        r=R::qualify(i);check(!r.eligible&&r.requests.size()==1,"exclusive right boundary");
        auto invalid=point(5999,2);invalid["timestamp"]=QJsonObject{{"status","unavailable"}};
        i.points["clip-0"]={point(4000,0),point(4900,1),invalid};
        r=R::qualify(i);check(!r.eligible&&r.requests.size()==1,"unknown actual PTS");
        invalid=point(5999,2);invalid["sourceDigest"]=h(u'a');
        i.points["clip-0"]={point(4000,0),point(4900,1),invalid};
        check(!R::qualify(i).eligible,"wrong source digest");
        i.points["clip-0"]={point(4000,0),point(4900,1),point(5999,2)};
        i.verifiedPoint=[](const QString&,const QJsonObject&){return false;};
        check(R::qualify(i).requests.size()==3,"receipt shape alone cannot authenticate point");
        i=fixture();i.demands["clip-0"].visual=R::Visual::Static;i.points["clip-0"]={point(4900)};
        check(R::qualify(i).eligible&&R::qualify(i).requests.isEmpty(),"static existing singleton no extra observations");
        i.demands["clip-0"].visual=R::Visual::Continuous;i.points["clip-0"]={point(4000,0),point(4900,1),point(5999,2)};
        r=R::qualify(i);check(!r.eligible&&r.requests.size()==1&&r.requests.first().toObject().value("kind")=="local_sequence","continuous goal needs bounded native sequence");
        auto seq=interval(i,"sequence",4000,6000,"decoded_sequence");seq["nativeClockVerified"]=true;seq["sampleCount"]=50;
        i.intervals["clip-0"]={{"sequence",seq}};
        check(R::qualify(i).eligible&&row(R::qualify(i)).value("continuousActionVerified")==false,"actual sequence eligibility not action verification");
        i=fixture();i.demands["clip-0"]={R::Visual::None,true,false,true,false};
        r=R::qualify(i);check(!r.eligible&&r.requests.size()==2,"speech and measured PCM separate scoped modalities");
        auto speech=interval(i,"speech",4000,6000,"complete_cues_in_span");speech["cueCount"]=1;speech["uncertain"]=false;speech["partialOrConflict"]=true;
        auto audio=interval(i,"audio",4000,6000,"decoded_pcm_interval");audio["nativeClockVerified"]=true;audio["audibleMeasured"]=true;audio["gainVerified"]=true;
        i.intervals["clip-0"]={{"speech",speech},{"audio",audio}};
        check(!R::qualify(i).eligible,"speech conflict despite audio measure");
        speech["partialOrConflict"]=false;i.intervals["clip-0"]={{"speech",speech},{"audio",audio}};
        check(R::qualify(i).eligible&&row(R::qualify(i)).value("exactSpeechVerified")==false,"cue estimate separate from audible native measure");
        speech["cueCount"]=0;i.intervals["clip-0"]={{"speech",speech},{"audio",audio}};
        check(!R::qualify(i).eligible,"zero cue not absence of speech");
        i=fixture();i.demands["clip-0"]={R::Visual::Static,false,true,false,false};
        i.points["clip-0"]={point(4900,0,u'f',true,true)};
        check(!R::qualify(i).eligible,"uncertain text cannot count as certain");
        i.points["clip-0"]={point(4900,0,u'f',true,false)};
        check(R::qualify(i).eligible,"known visible text sample eligible");
        i=fixture();i.demands["clip-0"]={R::Visual::Static,false,false,false,true};
        i.points["clip-0"]={point(4900)};
        r=R::qualify(i);check(!r.eligible&&r.requests.size()==1&&r.requests.first().toObject().value("startMs")==0,"source time and actual timeline render time separate");
        auto render=interval(i,"render",0,2000,"actual_output_samples");
        render["outputHash"]=h(u'b');render["nativeClockVerified"]=true;render["sampleCount"]=1;
        i.intervals["clip-0"]={{"render",render}};
        check(R::qualify(i).eligible,"independently verified actual output sample eligibility");
        render["basisHash"]=h(u'e');i.intervals["clip-0"]={{"render",render}};
        check(!R::qualify(i).eligible,"foreign output basis denied");
        i=fixture(8,6000);r=R::qualify(i);
        check(r.valid&&r.overBudget&&!r.eligible&&r.requests.isEmpty(),"bounded no silent truncation");
        i=fixture();i.points["peer"]={point(4900)};check(!R::qualify(i).valid,"unselected peer evidence rejected");
        i=fixture();i.actual["revision"]=3;check(!R::qualify(i).valid,"native receipt after revision drift");
        i=fixture();int live=0;i.live=[&](){return ++live==1;};check(!R::qualify(i).valid,"late cancel/stale live recheck");
        // Rebind the synthetic receipt after deliberately corrupting a
        // native row. A passing callback and self-consistent hashes must
        // not widen Frozen::actualBinding's exact seven native fields.
        auto rebind=[](R::Input &x,const QJsonArray &rows){
            x.actual["clips"]=rows;
            const auto after=ScopeEvidence::snapshotHash(x.actual);
            x.receipt["afterHash"]=after;
            x.actualBinding["afterHash"]=after;
            x.actualBinding["nativeReceiptHash"]=SourceUnderstanding::hash(x.receipt);
        };
        i=fixture();i.points["clip-0"]={point(4000,0),point(4900,1),point(5999,2)};
        check(R::qualify(i).eligible,"exact seven-key native row remains eligible");
        for(const auto &extra:QList<QJsonObject>{
            QJsonObject{{"speed",QJsonValue(QJsonValue::Null)}},
            QJsonObject{{"speed","1"}},QJsonObject{{"speed",1}},
            QJsonObject{{"sourceDurationMs",2000}},QJsonObject{{"effect","synthetic"}},
            QJsonObject{{"opacity",1}},QJsonObject{{"volume",0.5}},
            QJsonObject{{"volume","1"}}}){
            auto bad=i;auto rows=bad.actual.value("clips").toArray();auto first=rows.first().toObject();
            for(auto it=extra.constBegin();it!=extra.constEnd();++it)first[it.key()]=it.value();
            rows[0]=first;rebind(bad,rows);
            check(!R::qualify(bad).valid,"non-native field or gain denied despite rebound synthetic receipt");
        }
        auto bad=i;auto rows=bad.actual.value("clips").toArray();auto first=rows.first().toObject();
        first.remove("volume");rows[0]=first;rebind(bad,rows);
        check(!R::qualify(bad).valid,"missing native field denied");
        bad=fixture(2);rows=bad.actual.value("clips").toArray();auto second=rows.at(1).toObject();
        second["id"]=rows.at(0).toObject().value("id");rows[1]=second;rebind(bad,rows);
        auto pieces=bad.actualBinding.value("selected").toArray();auto piece=pieces.at(1).toObject();
        piece["clipId"]=pieces.at(0).toObject().value("clipId");pieces[1]=piece;bad.actualBinding["selected"]=pieces;
        check(!R::qualify(bad).valid,"duplicated native and selected clip identity denied");
        std::cout<<"selected-review-evidence pure contract assertions (no real native evidence claimed)\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
