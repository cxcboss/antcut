// Independent speech-act and authority-route contract. No project data,
// external API, or blind fixtures. This is NOT execution acceptance.
#include "ownerroute.h"
#include "typedintent.h"
#include "creativeauthority.h"
#include "common.h"
#include <QCoreApplication>
#include <iostream>
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    try{
        using K=OwnerRoute::Kind;struct T{QString text;K kind;};
        const QList<T> samples{
            {"下次我再考虑把第四段静音，现在只看看总时长",K::Read},
            {"如果明天我确认了就删第三段，先告诉我当前时长",K::Read},
            {"看一下第一段画面是什么场景，别改草稿",K::Read},
            {"先别修改草稿，把第二段剪成3秒",K::Clarify},
            {"把素材剪成8秒短片，保留完整原话，原声音量和音色保持不变，不加配乐，不要导出",K::WholeCandidate},
            {"用素材做成一条旅行短片，成片时长约十秒，现有字幕保持不变",K::WholeCandidate},
            {"剪成一条开箱视频，同时删除第二条字幕",K::Clarify},
            {"剪成一条短片，如果我同意才删除第三段",K::Clarify},
            {"剪成一条短片，原声性别不能变",K::Clarify},
            {"第一段视频静音，第二段视频不动，不生成新字幕",K::Finite},
            {"选中的片段剪短1秒，其他都不动，不添加配乐",K::Finite},
            {"第三段不改",K::Hold},
            {"把第一段调成蓝紫色",K::Finite}, // language classification != compiler coverage
            {"如果我明天想剪短第三段",K::Hold},
            {"解释一下命令「删除第三条字幕」",K::Read},
            {"把第三段视频改为「没关引号",K::Clarify},
            {"你今天好吗",K::Read},
            {"我没要求你把素材剪成短片",K::Clarify},
            {"我想把现有素材剪成短片",K::WholeCandidate},
            {"把素材剪成一条短片，整体风格偏向纪录片，节奏轻快自然",K::WholeCandidate},
            {"把素材剪成一条短片，整体节奏不要改变原声时长",K::Clarify}};
        int passed=0;
        for(const auto &t:samples){const auto got=OwnerRoute::inspect(t.text);
            require(got.kind==t.kind,QString("%1 expected=%2 got=%3").arg(t.text).arg(int(t.kind)).arg(int(got.kind)));++passed;}
        QJsonObject doc{{"id","doc"},{"revision",1},{"assets",QJsonArray{}},{"clips",QJsonArray{}}};
        qputenv("ANTCUT_TYPED_INTENT_ENABLE","1");qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE","1");qputenv("ANTCUT_CLAUSE_AUTHORITY_ENABLE","1");
        qputenv("ANTCUT_CREATIVE_SPEECH_COVERAGE_ENABLE","1");
        qunsetenv("ANTCUT_OWNER_ROUTE_ENABLE");
        require(!TypedIntent::ownerRouteEnabled(),"default must be OFF");
        qputenv("ANTCUT_OWNER_ROUTE_ENABLE","1");
        require(TypedIntent::ownerRouteEnabled(),"requires baseline finite gate");
        require(CreativeAuthority::ownerWholeCertified(samples[4].text,doc),"whole guard cannot be frozen");
        require(!CreativeAuthority::ownerWholeCertified("剪成一条短片，第三段视频不动",doc),"unknown clip protected by nothing");
        const auto read=TypedIntent::freeze(samples[0].text,doc,"t1",{},0,{},true);
        require(read["ownerRouteMode"]=="query_only"&&read["state"]=="proposal_unbound"&&!read.contains("intent")&&!read.contains("guard"),"metadata answer cannot become a write contract");
        const auto unresolved=TypedIntent::freeze(samples[8].text,doc,"t2",{},0,{},true);
        require(unresolved["ownerRouteMode"]=="clarify_only"&&unresolved["state"]=="proposal_unbound"&&!unresolved.contains("guard"),"unsupported constraint cannot create authority");
        std::cout<<"PASS "<<passed<<" independent route decisions and default gate/whole receipt/query/clarify-only checks\n";return 0;
    }catch(const std::exception &e){std::cerr<<e.what()<<"\n";return 1;}
}
