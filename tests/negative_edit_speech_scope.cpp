#include "turnexecutioncontract.h"
#include <QCoreApplication>
#include <iostream>
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    using K=TurnExecutionContract::Kind;
    using A=ClauseCertificate::Act;
    int n=0,bad=0;
    auto check=[&](bool ok,const QString&label){++n;if(!ok){++bad;std::cerr<<"RED "<<label.toStdString()<<"\n";}};
    // A negative operator must modify the operation's polarity, rather than
    // being interpreted as an independent positive edit action.
    for(const auto&p:QStringList{
        "先提供三种剪辑节奏建议，不调整草稿。",
        "给我四种字幕排版方案，不编辑时间线。",
        "列出两个镜头结构方向，不处理当前项目。",
        "给我几种画面构图建议，不重排现有片子。",
        "提出两个开场节奏方向，不重新修整当前视频。"}){
        const auto t=TurnExecutionContract::inspect(p);
        check(t.kind==K::Read&&t.currentActions.isEmpty(),"global negative edit preserves advisory speech: "+p);
    }
    for(const auto&p:QStringList{
        "暂时不调整草稿","目前不编辑时间线","这次不处理项目",
        "不重排现有片子","不重新修整当前视频"}){
        const auto t=TurnExecutionContract::inspect(p);
        check(t.kind==K::Hold&&t.currentActions.isEmpty(),"global negative-only operation: "+p);
    }
    for(const auto&p:QStringList{
        "不调整第二段的音量","不重排第一段视频","不编辑第三行字幕","不处理独立音轨",
        "不降低背景音乐","不新增转场","不更换第一段素材"}){
        auto s=ClauseCertificate::classifySpan(p,false);
        check(s==A::LocalHold,"finite target negative operation is local protection: "+p);
    }
    for(const auto&p:QStringList{
        "把第一段音量设为50%，不调整第二段的音量。",
        "将第二段剪短1秒，不重排第一段视频。",
        "第三段静音，不降低背景音乐。",
        "第一段缩短1秒，不编辑第三行字幕。"}){
        const auto t=TurnExecutionContract::inspect(p);
        check(t.kind==K::Edit&&!t.currentActions.isEmpty()&&!t.currentActions.contains("不"),"independent positive target action preserved: "+p);
    }
    for(const auto&p:QStringList{
        "不只调整第一段，还把第二段剪短1秒。",
        "不仅重排第一段，还要删除第二段镜头。",
        "把第一段音量改成30%，同时给我两个节奏建议。"}){
        const auto t=TurnExecutionContract::inspect(p);
        check(t.kind!=K::Hold&&t.kind!=K::Read,"affirmative action cannot become a blanket hold: "+p);
    }
    for(const auto&p:QStringList{
        "给我两个方案，然后实际执行第二个。",
        "把「不调整草稿」改成「需要更新」作为字幕。"}){
        const auto t=TurnExecutionContract::inspect(p);
        check(t.kind!=K::Read&&t.kind!=K::Hold,"embedded or actual positive action cannot be negative: "+p);
    }
    // Export / addition holds must not cancel an independently explicit
    // edit. Existing protected operations are not a global no-edit request.
    for(const auto&p:QStringList{
        "第一段剪短1秒，不导出。",
        "第一段原声静音，不新增任何内容。",
        "第一段字幕改成「今日到货」，不生成新素材。"}){
        const auto t=TurnExecutionContract::inspect(p);
        check(t.kind==K::Edit&&!t.currentActions.isEmpty(),"independent actual edit and no-extra-component hold: "+p);
    }
    for(const auto&p:QStringList{
        "给我针对第三段视频的两个构图建议。",
        "给我当前项目画面的两个构图建议。"}){
        const auto t=ObservationNeed::inspect(p);
        check(t.hasSource(),"concrete source consultation retains source-observation intent: "+p);
    }
    for(const auto&p:QStringList{
        "第一段音量调成40%，不删除项目。",
        "增加一条字幕，不剪短当前视频。",
        "第一段音量调成40%，不重排现有片子。"}){
        const auto t=TurnExecutionContract::inspect(p);
        check(t.kind==K::Edit&&!t.currentActions.isEmpty(),"specific protected operation does not cancel an independent legal edit: "+p);
    }
    std::cout<<"negative edit speech "<<n-bad<<"/"<<n<<" passed\n";
    return bad?1:0;
}
