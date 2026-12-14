// Independent source-only contract fixture. No actual jobs, media decoding,
// helper calls, or native writes. A later actual lane must verify those.
#include "providerrequest.h"
#include "legacygrammar.h"
#include <QCoreApplication>
#include <cstdio>

namespace {
bool check(bool ok,const char *tag){
    if(!ok)std::fprintf(stderr,"FAIL %s\n",tag);
    return ok;
}
}
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    using K=TurnExecutionContract::Kind;
    qunsetenv("ANTCUT_OWNER_DISCUSSION_CONTRACT_ENABLE");
    if(ClauseCertificate::generalDiscussion(QStringLiteral("讨论一下剪辑思路"))||ClauseCertificate::discussionHead(QStringLiteral("讨论一下剪辑思路")))return 1;
    qputenv("ANTCUT_OWNER_DISCUSSION_CONTRACT_ENABLE","1");
    const QString pid="dca00001-0000-4000-8000-000000000001";
    const QString cid="dca00002-0000-4000-8000-000000000002",other="dca00003-0000-4000-8000-000000000003";
    const QString aid="dca00004-0000-4000-8000-000000000004",owner="dca00005-0000-4000-8000-000000000005";
    const QJsonObject asset{{"id",aid},{"kind","video"},{"durationMs",9000},{"name","Private fixture title"}};
    const QJsonObject row{{"id",cid},{"assetId",aid},{"track","video"},{"startMs",0},{"inMs",0},{"durationMs",3000}};
    auto row2=row;row2["id"]=other;row2["startMs"]=3000;
    const QJsonObject doc{{"id",pid},{"revision",3},{"fps",25},{"width",1920},{"height",1080},
                          {"clips",QJsonArray{row,row2}},{"assets",QJsonArray{asset}}};
    bool ok=true;
    const QStringList reads{
        QStringLiteral("我们先讨论一下剪辑思路"),
        QStringLiteral("我想聊聊视频剪辑"),
        QStringLiteral("先探讨一下镜头衔接"),
        QStringLiteral("讨论一下如何设计字幕"),
        QStringLiteral("只谈谈配乐选择"),
        QStringLiteral("讨论一下剪辑方案，不要动草稿"),
        QStringLiteral("讨论一下剪辑节奏，等我确认后再修改草稿")
    };
    for(const auto&p:reads){
        const auto route=TurnExecutionContract::inspect(p);
        ok &= check(route.kind==K::Read&&!route.geometry&&!route.directionalShorten&&route.currentActions.isEmpty(),
                    "abstract-discussion-read");
        ok &= check(OwnerRoute::inspect(p).kind==OwnerRoute::Kind::Read&&ObservationNeed::knownNonSource(p),
                    "independent-speech-and-observation");
        ok &= check(!LegacyGrammar::candidate(p),"no-exact-edit");
        const auto cert=TurnExecutionContract::freeze(p,doc,owner);
        const QJsonObject job{{"messageId",owner},{"scope",pid},{"turnExecutionContract",cert}};
        const QJsonObject request{{"prompt",p},{"dialogueContract",TurnExecutionContract::schema()}};
        const auto projected=ProviderRequest::dialogueProject(request,doc,job);
        const QJsonObject expected{{"revision",3}};
        ok &= check(projected==expected,"revision-only-projection");
        auto stale=doc;stale["revision"]=4;
        ok &= check(ProviderRequest::dialogueProject(request,stale,job).isEmpty(),"stale-revision");
    }
    // Concrete operation/actual-source discussions do not independently
    // establish either write permission or actual source evidence.
    for(const auto&p:QStringList{QStringLiteral("讨论一下删除第二段视频"),
        QStringLiteral("探讨一下当前画面的具体内容"),QStringLiteral("讨论一下剪辑方案然后直接导出原片")}) {
        const auto r=TurnExecutionContract::inspect(p);
        if(p.contains("然后")) {
            // Independently split commands must not be demoted to advice.
            ok &= check(r.kind!=K::Read&&r.kind!=K::SourceRead,"mixed-not-pure-read");
        } else {
            ok &= check(r.kind==K::Clarify&&!ObservationNeed::hasSource(p),"unresolved-discussion");
        }
    }
    // Present command survives a neutral preceding discussion, while
    // contradictory global hold blocks it. Neither assertion grants edits.
    const auto edit=TurnExecutionContract::inspect(QStringLiteral("把第二段视频静音"));
    ok &= check(edit.kind==K::Edit&&edit.geometry,"existing-bound-geometry-speech");
    const auto mixed=TurnExecutionContract::inspect(QStringLiteral("讨论一下剪辑方案，然后把第二段视频静音"));
    ok &= check(mixed.kind==K::Edit&&!mixed.geometry,"distinct-mixed-action");
    const auto conflict=TurnExecutionContract::inspect(QStringLiteral("讨论一下剪辑方案，把第二段视频静音，不要动草稿"));
    ok &= check(conflict.kind==K::Clarify,"global-hold-conflict");
    const auto actual=TurnExecutionContract::inspect(QStringLiteral("第二段视频画面里有什么"));
    ok &= check(actual.kind==K::SourceRead,"existing-source-read");
    return ok?0:1;
}
