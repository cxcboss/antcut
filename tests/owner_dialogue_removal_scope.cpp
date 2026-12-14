#include "turnexecutioncontract.h"
#include "legacyscoped.h"
#include <QCoreApplication>
#include <iostream>

int main(int argc,char**argv){
    QCoreApplication app(argc,argv);QStringList errors;int checks=0;
    auto expect=[&](bool value, const QString&label){++checks;if(!value){errors<<label;std::cerr<<"RED "<<label.toStdString()<<"\n";}};
    using K=TurnExecutionContract::Kind;
    for(auto prompt:{QStringLiteral("先给我三种不同的画面节奏建议，不要修改当前草稿。"),
                    QStringLiteral("我还没有选好要裁哪一段。提供两个剪辑思路，现有时间线不要动。"),
                    QStringLiteral("请给我一份删减镜头的方案，别动片子。"),
                    QStringLiteral("提供三个可选的配乐方案，保留草稿原样。"),
                    QStringLiteral("请给我一份删减第三个画面的剪辑方案。")}){
        const auto t=TurnExecutionContract::inspect(prompt);
        expect(t.kind==K::Read&&t.currentActions.isEmpty(),"advice is read-only: "+prompt);
    }
    for(auto prompt:{QStringLiteral("给第一段添加一个转场。"),
                    QStringLiteral("给第一段加上一个转场，然后提供两个配乐建议。"),
                    QStringLiteral("给我做两个转场，添加到最后一段。"),
                    QStringLiteral("给我删除第二个镜头并提供节奏建议。"),
                    QStringLiteral("给我两个剪辑方案然后实际执行第二个。")}){
        const auto t=TurnExecutionContract::inspect(prompt);
        expect(t.kind!=K::Read&&t.kind!=K::SourceRead,"actual current operations are not advice: "+prompt);
    }
    for(auto prompt:{QStringLiteral("已经想好了，删除第三个镜头，保留第一个镜头原样，不另外添加任何内容。"),
                    QStringLiteral("我确定了，移除第三段视频，第二段视频保持原位，禁止新增任何素材。"),
                    QStringLiteral("我决定好了，去掉第三个镜头，当前其他片段保持原样，不加任何东西。")}){
        const auto a=LegacyGrammar::parse(prompt);
        expect(a.valid&&a.operation==LegacyGrammar::Operation::Remove&&a.target.ordinal==3&&a.target.role=="video"&&a.protections.size()>=2,
               "decision discourse + single exact remove with protections: "+prompt);
    }
    for(auto prompt:{QStringLiteral("已经想好了。"),QStringLiteral("等我想好了，删除第三个镜头。"),
                    QStringLiteral("我还没决定，删除第三段视频。"),QStringLiteral("我决定以后删除第三个镜头。"),
                    QStringLiteral("是否确定了，删除第三个镜头？"),QStringLiteral("我确定了，删除第三个镜头，第二个镜头也删掉。"),
                    QStringLiteral("我已经想好了，删除第三个镜头，顺便给第一段加歌。"),
                    QStringLiteral("已经想好了，删除第三个镜头，删掉源文件。")}){
        expect(!LegacyGrammar::parse(prompt).valid,"conditional, extra action and incomplete owner rejected: "+prompt);
    }
    const QJsonObject doc{{"assets",QJsonArray{QJsonObject{{"id","a1"},{"kind","video"}},QJsonObject{{"id","a2"},{"kind","video"}},QJsonObject{{"id","a3"},{"kind","video"}}}},
        {"clips",QJsonArray{QJsonObject{{"id","v1"},{"assetId","a1"},{"track","video"},{"startMs",0}},QJsonObject{{"id","v2"},{"assetId","a2"},{"track","video"},{"startMs",1000}},QJsonObject{{"id","v3"},{"assetId","a3"},{"track","video"},{"startMs",2000}}}}};
    expect(ScopeEvidence::resolve(doc,{1,"video",false,false,false})=="v1"&&ScopeEvidence::resolve(doc,{3,"video",false,false,false})=="v3","fixture actual role and ordinal resolution");
    auto pass=LegacyGrammar::parse(QStringLiteral("我确定了，删除第三个镜头，保留第一个镜头原样，不新增内容。"));
    expect(pass.valid&&LegacyScoped::protectionsMatch(doc,pass,"v3",{}),"exact protected peer remains independent");
    auto reject=LegacyGrammar::parse(QStringLiteral("我确定了，删除第三个镜头，保留第三个镜头原样，不新增内容。"));
    expect(reject.valid&&!LegacyScoped::protectionsMatch(doc,reject,"v3",{}),"same target hold conflicts and must reject");
    std::cout<<"owner dialogue/removal scope "<<checks-errors.size()<<"/"<<checks<<" passed\n";
    return errors.isEmpty()?0:1;
}
