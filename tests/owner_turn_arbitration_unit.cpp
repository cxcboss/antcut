// Source-only speech/scope regression, independent synthetic owner turns.
// Does not prove media, provider, native edit, source bytes or publication.
#include "turnexecutioncontract.h"
#include "typedintent.h"
#include "providerrequest.h"
#include <QCoreApplication>
#include <cstdio>
namespace {
bool check(bool value,const char*label,const QString&prompt){
    if(!value)std::fprintf(stderr,"FAIL %s: %s\n",label,qPrintable(prompt));
    return value;
}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    using K=TurnExecutionContract::Kind;
    using R=OwnerRoute::Kind;
    qputenv("ANTCUT_OWNER_DISCUSSION_CONTRACT_ENABLE","1");
    qunsetenv("ANTCUT_OWNER_TURN_ARBITRATION_ENABLE");
    const QString discussion="聊聊第二段素材的剪辑取舍，不要动草稿";
    bool ok=check(TurnExecutionContract::inspect(discussion).kind==K::Clarify,"disabled compatibility",discussion);
    qputenv("ANTCUT_OWNER_TURN_ARBITRATION_ENABLE","1");
    const QStringList advice{
        discussion,
        "想探讨一下叙事的取舍，给我两种思路",
        "和我谈谈片子的安排，不改草稿",
        "先聊聊如何让第二段更紧凑，不要修改时间线"
    };
    for(const auto&p:advice){
        const auto r=TurnExecutionContract::inspect(p);
        ok&=check(r.kind==K::Read&&r.currentActions.isEmpty()&&OwnerRoute::inspect(p).kind==R::Read,"read only",p);
        ok&=check(!ObservationNeed::hasSource(p),"discussion grants no source",p);
    }
    const QString source="探讨一下构图层次，第二段视频的画面里有什么，不要动草稿";
    ok&=check(TurnExecutionContract::inspect(source).kind==K::SourceRead&&ObservationNeed::hasSource(source),"independent source question",source);
    for(const auto&p:QStringList{"讨论一下剪辑方案然后直接导出原片","聊聊第二段的剪辑，但把第一段静音","聊聊第一段是否值得删除，删掉第二段，不要动草稿"}){
        const auto r=TurnExecutionContract::inspect(p);
        ok&=check(r.kind!=K::Read&&r.kind!=K::SourceRead,"mixed or embedded action not pure read",p);
    }
    for(const auto&p:QStringList{"其余片段不动，第二段视频，剪短一点","第一段视频有点长，剪短一点，其他视频保持原样，其他轨道不动","第二段视频，缩短一些"}){
        const auto r=TurnExecutionContract::inspect(p);
        ok&=check(ClauseCertificate::directionalShortenSpeech(p)&&r.directionalShorten&&r.kind==K::Edit,"one scoped semantic trim",p);
    }
    for(const auto&p:QStringList{"第二段视频，剪短一点？","第二段视频，剪短一点，原声完整保留","第二段视频，剪短一点，第一段静音","第二段视频，剪短一点，不要修改草稿","第二段视频，剪短一点，关闭空隙"}){
        ok&=check(!TurnExecutionContract::inspect(p).directionalShorten,"unconsumed or conflicting protection",p);
    }
    return ok?0:1;
}
