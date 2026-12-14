// Independent, small QtCore contract tests. No known production media or
// fixture answers, no decoder/model substitution. Native IO gets its own test.
#include "core/readevidence.h"
#include <QCoreApplication>
#include <iostream>

int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    qputenv("ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","1");
    qputenv("ANTCUT_OBSERVATION_NECESSITY_ENABLE","1");
    int n=0;
    const auto check=[&](bool pass,const char*why){require(pass,why);++n;};
    const QJsonObject doc{{"id","fresh"},{"revision",7},
        {"assets",QJsonArray{
            QJsonObject{{"id","a"},{"name","river.mp4"},{"kind","video"},{"hasAudio",true},{"durationMs",10000}},
            QJsonObject{{"id","b"},{"name","voice.wav"},{"kind","audio"},{"durationMs",8000}},
            QJsonObject{{"id","c"},{"name","road.mp4"},{"kind","video"},{"hasAudio",true},{"durationMs",10000}},
            QJsonObject{{"id","d"},{"name","unused.mp4"},{"kind","video"},{"hasAudio",true},{"durationMs",10000}}}},
        {"clips",QJsonArray{
            QJsonObject{{"id","v1"},{"assetId","a"},{"track","video"},{"startMs",2000},{"durationMs",4000},{"inMs",1000},{"sourceDurationMs",8000},{"speed",2.0}},
            QJsonObject{{"id","v2"},{"assetId","c"},{"track","video"},{"startMs",6000},{"durationMs",5000},{"inMs",1000}},
            QJsonObject{{"id","au1"},{"assetId","b"},{"track","audio"},{"startMs",0},{"durationMs",8000},{"inMs",0}},
            QJsonObject{{"id","cc1"},{"track","subtitle"},{"startMs",0},{"durationMs",8000},{"text","Editor-only label"}}}}};
    const auto scope=[&](QString p){return ReadEvidence::scope(p,doc,{},2500);};
    const auto range=[](int a,int b){return QJsonArray{QJsonObject{{"startMs",a},{"endMs",b}}};};
    const auto bad=[](const QJsonObject&s){return !s["reason"].toString().isEmpty()&&s["ranges"].toObject().isEmpty();};
    const auto selector=[](QJsonObject r){return QJsonObject{{"id",r["id"]},{"modality",r["modality"]},{"startMs",r["startMs"]},{"endMs",r["endMs"]},{"literal",r["literal"]}};};
    const auto reply=[](QJsonArray rows){return QJsonObject{{"readEvidenceSelections",rows},{"reply","invented fact"},{"commands",QJsonArray{}}};};
    try{
        for(const auto&p:QStringList{"第一段的时间线时长多少？","当前第一行字幕是什么？","如何转录原声？","当前项目有几条轨道？"})
            check(ObservationNeed::knownNonSource(p)&&scope(p).isEmpty(),"metadata/controls must not open originals");
        for(const auto&p:QStringList{"把第二段视频静音。","剪掉第一段视频；告诉我总时长。","先听第一段原话是什么？然后把第二段视频静音。"})
            check(!ObservationNeed::hasSource(p)&&scope(p).isEmpty(),"current edit must not be swallowed by read-only route");
        auto s=scope("第一段视频前2秒的原话是什么？");
        check(s["ranges"].toObject()["a"].toArray()==range(1000,5000),"speed-aware retained source window");
        check(ReadEvidence::assetMode(s,"a")["speech"].toBool()&&!ReadEvidence::assetMode(s,"a")["visual"].toBool(),"no frame scan for speech");
        s=scope("这段录音主要说什么？");
        check(s["ranges"].toObject().size()==1&&s["ranges"].toObject()["b"].toArray()==range(0,8000),"audio-only material inside video project");
        s=scope("怎么转录原声？第一段视频画面最后2秒写了什么？");
        check(s["ranges"].toObject()["a"].toArray()==range(5000,9000)&&!ReadEvidence::assetMode(s,"a")["speech"].toBool(),"first help clause cannot eclipse second source query");
        s=scope("第一段视频前2秒原话是什么，第二段视频最后2秒画面写了什么？");
        check(s["ranges"].toObject()==QJsonObject{{"a",range(1000,5000)},{"c",range(4000,6000)}},"separate actual ranges");
        check(ReadEvidence::assetMode(s,"a")["speech"].toBool()&&!ReadEvidence::assetMode(s,"a")["visual"].toBool()&&
            !ReadEvidence::assetMode(s,"c")["speech"].toBool()&&ReadEvidence::assetMode(s,"c")["visualText"].toBool(),"separate modalities per source");
        check(bad(scope("第一段视频前2秒原话是什么，第一段视频最后2秒画面写了什么？")),"cannot broaden same source's independently restricted modes");
        check(bad(scope("第一段视频不要看前2秒，画面写了什么？")),"explicit negative interval");
        check(bad(scope("第一段视频第2秒原话是什么？")),"unsupported exact time abstention");
        check(bad(scope("ghost.wav的原话是什么？")),"missing named source");
        check(bad(scope("素材库里的假voice.wav原话是什么？")),"unknown longer filename cannot select suffix");
        check(bad(scope("voice.wavx的原话是什么？")),"partial extension must not identify existing source");
        check(bad(scope("素材库里的voice.wav画面写了什么？")),"named source of mismatched modality cannot fall back to unrelated video");
        check(bad(scope("素材“ghost.wav”的原话是什么？")),"unknown quoted filename");
        auto exactQuoted=scope("素材库里的“voice.wav”原话是什么？");
        check(exactQuoted["ranges"].toObject().size()==1&&exactQuoted["ranges"].toObject().contains("b")&&!exactQuoted["modes"].toObject()["literalQuery"].isString(),"quoted bound library source must not become literal query");
        auto scene=scope("第一段视频的画面讲了什么？");
        check(scene["ranges"].toObject().size()==1&&ReadEvidence::assetMode(scene,"a")["visualScene"].toBool()&&
            !ReadEvidence::assetMode(scene,"a")["speech"].toBool(),"figurative visual semantics never runs ASR");
        scene=scope("第二段原视频画面上的字幕是什么？");
        check(ReadEvidence::assetMode(scene,"c")["visualText"].toBool()&&!ReadEvidence::assetMode(scene,"c")["speech"].toBool(),"actual burned-in text uses picture evidence");

        check(bad(scope("素材库中的某个视频画面写了什么？")),"ambiguous library source");
        s=scope("第二段原话是什么？明天我打算遍历所有原片。");
        check(s["ranges"].toObject().size()==1&&s["ranges"].toObject().contains("c"),"deferred scope cannot broaden");
        s=scope("第一段原声说过“遍历所有原片”吗？");
        check(s["ranges"].toObject().size()==1&&s["ranges"].toObject().contains("a")&&
            s["modes"].toObject()["literalQuery"]=="遍历所有原片","quoted data cannot broaden");
        s=scope("第一段原话是什么？先不听voice.wav。");
        check(s["ranges"].toObject().size()==1&&s["ranges"].toObject().contains("a"),"independent audio exclusion");
        s=scope("素材库里的voice.wav原话是什么，第一段画面写了什么，两者一致吗？");
        check(s["modes"].toObject()["crossSources"].toBool()&&s["ranges"].toObject().size()==2,"authorized cross-source comparison");
        const auto m=s["modes"].toObject();
        QJsonObject a{{"id","O1"},{"assetId","a"},{"source","A1"},{"modality","visual_ocr"},{"startMs",1200},{"endMs",1200},{"literal","RIVER 24"},{"uncertain",false}};
        QJsonObject b{{"id","O2"},{"assetId","b"},{"source","A2"},{"modality","speech_transcript"},{"startMs",500},{"endMs",2500},{"literal","River twenty four."},{"uncertain",false}};
        QJsonObject wrong{{"id","O3"},{"assetId","c"},{"source","A3"},{"modality","speech_transcript"},{"startMs",500},{"endMs",2500},{"literal","invented wrong-source fact"},{"uncertain",false}};
        QJsonObject catalog{{"version",1},{"modes",m},{"requirements",s["requirements"]},{"rows",QJsonArray{a,b,wrong}}};
        auto out=ReadEvidence::answer(catalog,reply({selector(a),selector(b)}));
        check(out["reply"].toString().contains("RIVER 24")&&out["reply"].toString().contains("River twenty four")&&
            !out["reply"].toString().contains("invented"),"host renders only selected actual strings");
        check(ReadEvidence::answer(catalog,reply({selector(a),selector(wrong)}))["needsInput"].toBool(),"wrong source cannot satisfy independent purpose");
        auto fabricated=selector(b);fabricated["literal"]="not actual";
        check(ReadEvidence::answer(catalog,reply({selector(a),fabricated}))["needsInput"].toBool(),"provider forged text rejected");
        check(ReadEvidence::answer(catalog,reply({selector(a)}))["needsInput"].toBool(),"missing independent purpose");
        b["uncertain"]=true;catalog["rows"]=QJsonArray{a,b};
        out=ReadEvidence::answer(catalog,reply({selector(a),selector(b)}));
        check(out["needsInput"].toBool()&&out["reply"].toString().contains("不确定"),"uncertain speech must not become asserted meaning");
        const auto publicOnly=ReadEvidence::projection(catalog);
        check(publicOnly["selectionPurposes"].toArray().size()==2&&
            publicOnly["selectionPurposes"].toArray().at(0).toObject()["sources"].toArray()==QJsonArray{"A2"},
            "independent source goals use public opaque labels");
        check(publicOnly["requirements"].isUndefined()&&
            !QString::fromUtf8(QJsonDocument(publicOnly).toJson()).contains("assetId"),"provider sees only bounded public observations");
        qunsetenv("ANTCUT_OBSERVATION_NECESSITY_ENABLE");
        check(!ReadEvidence::scope("画面写了什么？",doc,{},0)["strict"].toBool(),"new strict mode default off");
        std::cout<<"OBSERVATION_NECESSITY_UNIT "<<n<<" passed\n";return 0;
    }catch(const std::exception&e){std::cerr<<"observation necessity "<<n<<": "<<e.what()<<"\n";return 1;}
}
