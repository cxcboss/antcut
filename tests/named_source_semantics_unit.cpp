#include "core/readevidence.h"
#include "turnexecutioncontract.h"
#include "projectroute.h"
#include <QCoreApplication>
#include <iostream>
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    qunsetenv("ANTCUT_READ_EVIDENCE_SELECTION_ENABLE");
    qunsetenv("ANTCUT_OBSERVATION_NECESSITY_ENABLE");
    qunsetenv("ANTCUT_CREATIVE_DRAFT_ENABLE");
    const QJsonObject original{{"id","a"},{"name","JX309"},{"kind","video"},{"hasAudio",true},{"durationMs",14000},{"imported",true}};
    const QJsonObject audio{{"id","b"},{"name","Q4M7"},{"kind","audio"},{"durationMs",8000},{"imported",true}};
    QJsonObject doc{{"id","local-only"},{"revision",3},{"assets",QJsonArray{original,audio}},
        {"clips",QJsonArray{QJsonObject{{"id","v"},{"assetId","a"},{"track","video"},{"text","P91"},{"startMs",2000},{"durationMs",4000},{"inMs",3000},{"sourceDurationMs",8000},{"speed",2.0}}}}};
    auto range=[](int start,int end){return QJsonArray{QJsonObject{{"startMs",start},{"endMs",end}}};};
    const auto scope=[&](const QString&p){return ReadEvidence::scope(p,doc,{},2500,true);};
    const auto check=[&](bool pass,const char*why){require(pass,why);};
    using K=TurnExecutionContract::Kind;
    try{
        const QString visual="素材库中的JX309开头2秒的牌子写着什么？";
        const auto v=scope(visual);
        check(TurnExecutionContract::inspect(visual).kind==K::SourceRead,"natural visible label text query");
        check(v["ranges"].toObject()==QJsonObject{{"a",range(0,2000)}},"only full source-time domain");
        check(v["timelineRows"].toArray().isEmpty(),"source time is independent of placement");
        check(ReadEvidence::assetMode(v,"a")["visualText"].toBool()&&!ReadEvidence::assetMode(v,"a")["speech"].toBool(),"visual-only necessity");
        const QString take="原片Q4M7说了什么？把你听到的原话给我就好，不要修改项目。";
        const auto s=scope(take);
        check(TurnExecutionContract::inspect(take).kind==K::SourceRead,"answer delivery with no mutation");
        check(s["ranges"].toObject()==QJsonObject{{"b",range(0,8000)}},"only named recording");
        check(ReadEvidence::assetMode(s,"b")["speech"].toBool()&&!ReadEvidence::assetMode(s,"b")["visual"].toBool(),"ASR-only necessity");
        check(scope("时间线上的视频P91前2秒的画面写了什么？")["ranges"].toObject()==QJsonObject{{"a",range(3000,7000)}},"placed label speed-aware range");
        for(const auto&p:QStringList{"素材库里的JX3099牌子写了什么？","素材库里的WJX309牌子写了什么？","原片JX309与Q4M7画面写了什么？"})
            check(scope(p)["ranges"].toObject().isEmpty(),"missing or conflicting source label");
        auto extra=doc["assets"].toArray();
        const QJsonObject hanAudio{{"id","h"},{"name","录音17"},{"kind","audio"},{"durationMs",9000},{"imported",true}};
        const QJsonObject hanVideo{{"id","k"},{"name","资料A2"},{"kind","video"},{"durationMs",7000},{"imported",true}};
        extra.append(hanAudio);extra.append(hanVideo);doc["assets"]=extra;
        const QJsonObject genericAudio{{"id","g"},{"name","素材19"},{"kind","audio"},{"durationMs",8100},{"imported",true}};
        const QJsonObject genericVideo{{"id","m"},{"name","原片48"},{"kind","video"},{"durationMs",7100},{"imported",true}};
        extra.append(genericAudio);extra.append(genericVideo);doc["assets"]=extra;
        check(scope("素材19里面的说话人提到什么时候下班？")["ranges"].toObject()==QJsonObject{{"g",range(0,8100)}},"adjacent generic source noun is part of full display label");
        check(scope("原片48里的纸牌上印着什么？")["ranges"].toObject()==QJsonObject{{"m",range(0,7100)}},"adjacent generic original noun is part of full display label");
        check(scope("原片48内标牌的文字是什么？")["ranges"].toObject()==QJsonObject{{"m",range(0,7100)}},"natural inside connector");
        check(scope("原片48中招牌写着什么？")["ranges"].toObject()==QJsonObject{{"m",range(0,7100)}},"natural in connector");
        check(scope("伪原片48里的纸牌上印着什么？")["ranges"].toObject().isEmpty(),"embedded full label cannot match");
        auto numeric=genericVideo;numeric["id"]="num";numeric["name"]="48";extra.append(numeric);doc["assets"]=extra;
        check(scope("原片48里的纸牌上印着什么？")["ranges"].toObject().isEmpty(),"ambiguous adjacent generic source label");
        check(scope("原片 48里的纸牌上印着什么？")["ranges"].toObject()==QJsonObject{{"num",range(0,7100)}},"explicit space resolves generic source name");
        auto rows=doc["clips"].toArray();
        rows.append(QJsonObject{{"id","named-row"},{"assetId","m"},{"track","video"},{"text","独立P48"},{"startMs",7000},{"durationMs",1000},{"inMs",3000},{"sourceDurationMs",2000},{"speed",2.0}});
        rows.append(QJsonObject{{"id","inherited-row"},{"assetId","k"},{"track","video"},{"startMs",8000},{"durationMs",1000},{"inMs",2000},{"sourceDurationMs",2000},{"speed",2.0}});
        doc["clips"]=rows;
        check(scope("原片48里的牌子写着什么？")["ranges"].toObject().isEmpty(),"same adjacent generic full and suffix still ambiguous");
        check(scope("原片“原片48”的画面写了什么？")["ranges"].toObject()==QJsonObject{{"m",range(0,7100)}},"visible import label remains original despite placed row's independent name");
        check(scope("独立P48里的牌子写着什么？")["ranges"].toObject()==QJsonObject{{"m",range(3000,5000)}},"independent row text binds only retained interval");
        check(scope("资料A2里的牌子写着什么？")["ranges"].toObject()==QJsonObject{{"k",range(0,7000)}},"inherited asset.name is not explicit placed authority");
        check(scope("时间线上的资料A2里的牌子写着什么？")["ranges"].toObject()==QJsonObject{{"k",range(2000,4000)}},"timeline-domain head binds exact retained interval");
        check(scope("视频名为“资料A2”的牌子写着什么？")["ranges"].toObject()==QJsonObject{{"k",range(2000,4000)}},"explicit named role retains placed interval");
        const QString heard="素材库中的录音17里提到何时关门？只返回听到的原话，不要改动项目。";
        check(TurnExecutionContract::inspect(heard).kind==K::SourceRead,"interrogative utterance and standalone answer delivery");
        const QJsonArray projects{QJsonObject{{"id","local-only"},{"name","当前工作区"}},QJsonObject{{"id","other"},{"name","冬日片单"}}};
        const auto route=[&](const QString&p){return ProjectRoute::resolve(p,"local-only",projects);};
        check(route(heard).state==ProjectRoute::State::Active,"bounded heard-words reply is not project navigation");
        check(route("原片48中招牌写着什么？只返回看到的文字，不要修改草稿。").state==ProjectRoute::State::Active,"bounded visible text reply is not project navigation");
        for(const auto& navigation:QStringList{"返回另一个项目。","返回冬日片单。","返回并编辑另一个项目。"})
            check(route(navigation).state!=ProjectRoute::State::Active,"real navigation or ambiguity not swallowed by reply-delivery exception");
        auto collision=projects;collision.append(QJsonObject{{"id","reply-named-project"},{"name","听到的原话"}});
        check(ProjectRoute::resolve("只返回听到的原话。","local-only",collision).state!=ProjectRoute::State::Active,
            "real exact project title looking like reply payload stays ambiguous");


        check(scope(heard)["ranges"].toObject()==QJsonObject{{"h",range(0,9000)}},"full Han+digit source label");
        check(scope("资料A2里面的标牌印着什么？")["ranges"].toObject()==QJsonObject{{"k",range(0,7000)}},"whole bare display label with locative");
        check(scope("录音17里说明了什么原因？")["ranges"].toObject()==QJsonObject{{"h",range(0,9000)}},"implicit imported visible Han+digit label");
        check(TurnExecutionContract::inspect("录音17的时长多少？").kind==K::Read,"metadata does not require source decoding");
        auto suffix=hanAudio;suffix["id"]="suffix";suffix["name"]="17";extra.append(suffix);doc["assets"]=extra;
        check(scope(heard)["ranges"].toObject().isEmpty(),"both complete label parses have different actual sources");
        check(scope("素材库的录音 17里提到几点关门？")["ranges"].toObject()==QJsonObject{{"suffix",range(0,9000)}},"space makes media role explicit");
        check(scope("素材库中名为“录音17”的录音提到什么时候关门？")["ranges"].toObject()==QJsonObject{{"h",range(0,9000)}},"quoted precise label disambiguates");
        check(scope("素材库中的伪录音17说了什么？")["ranges"].toObject().isEmpty(),"embedded substring must not match exact visible label");
        check(TurnExecutionContract::inspect("素材库录音17发言提到何地集合？然后把第一段视频静音。").kind==K::Edit,"real edit remains independent");
        check(TurnExecutionContract::inspect("素材库录音17提到何地集合？不要修改项目。").kind==K::SourceRead,"explicit no-edit restraint");
        auto assets=doc["assets"].toArray();auto dup=original;dup["id"]="dupe";assets.append(dup);doc["assets"]=assets;
        check(scope(visual)["ranges"].toObject().isEmpty(),"duplicate import label fail closed");
        check(TurnExecutionContract::inspect("原片Q4M7说了什么？然后把第一段视频静音。").kind==K::Edit,"independent actual edit stays edit");
        check(TurnExecutionContract::inspect("原片Q4M7说了什么，但把第一段视频静音").kind==K::Edit,"same-sentence definite edit remains edit");
        check(TurnExecutionContract::inspect("原片Q4M7说过“把第一段视频静音”吗？不要修改项目。").kind==K::SourceRead,"quoted instruction remains data");
        check(TurnExecutionContract::inspect("给我生成字幕。").kind==K::Edit,"artifact operation remains edit");
        std::cout<<"NAMED_SOURCE_SEMANTICS_UNIT passed\n";
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
