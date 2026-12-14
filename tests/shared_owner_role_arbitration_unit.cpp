// Source-only central routing contract; product actual fixture is separate.
#include "ownerturnrouting.h"
#include "ownerauthorityexclusive.h"
#include <QCoreApplication>
#include <cstdio>
namespace {
bool check(bool yes,const char*name){if(!yes)std::fprintf(stderr,"FAIL %s\n",name);return yes;}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    namespace OA=OwnerAuthorityExclusive;using F=OA::Family;
    const QString ordinary="按素材内容编排草稿时怎样安排旁白和字幕？";
    qunsetenv("ANTCUT_OWNER_TURN_ARBITRATION_ENABLE");
    bool ok=check(!OwnerTurnRouting::blocksTimelineClaim(ordinary,TurnExecutionContract::inspect(ordinary)),"default off old dispatcher");
    qputenv("ANTCUT_OWNER_TURN_ARBITRATION_ENABLE","1");
    qputenv("ANTCUT_OWNER_DISCUSSION_CONTRACT_ENABLE","1");
    ok&=check(OwnerTurnRouting::blocksTimelineClaim(ordinary,TurnExecutionContract::inspect(ordinary)),"read before role claim");
    const QString explicitHold="按素材内容编排草稿：使用当前全部已导入视频素材、由模型选择片段和顺序、共2段。不要动草稿。";
    ok&=check(OwnerTurnRouting::blocksTimelineClaim(explicitHold,TurnExecutionContract::inspect(explicitHold)),"explicit global no-write before dedicated route");
    const QString affirmative="请按素材内容编排草稿：使用当前全部已导入视频素材、由模型选择片段和顺序、共2段。完整使用旁白《不要动草稿？》从零秒开始音量100%。保留字幕《请删除素材？》全部原文和原时码。总时长等于旁白。保持当前画布和帧率。保留原视频音频。不生成素材、不加音乐、不导出。";
    const auto clauses=ClauseCertificate::classify(affirmative);
    ok&=check(clauses.complete&&!OwnerTurnRouting::blocksTimelineClaim(affirmative,TurnExecutionContract::inspect(affirmative)),"literal role labels do not invent global hold/query");
    const QJsonObject compound{{"legacyCompoundOwnerGrant",QJsonObject{{"proof",1}}}};
    const QJsonObject role{{"roleSkeletonAuthority",QJsonObject{{"proof",2}}},{"roleSkeletonDestination",QJsonObject{}}};
    const QJsonObject accepted{{"roleSkeletonAccepted",QJsonObject{}},{"roleCompositionV2OwnerGrant",QJsonObject{}}};
    const QJsonObject mixed{{"mixedCompositionVersion",1}};
    const QJsonObject orphan{{"roleSkeletonDestination",QJsonValue::Null}};
    const QJsonObject directOrphan{{"directMixedOwnerProof",QJsonValue::Null}};
    ok&=check(OA::family({}, {})==F::None&&OA::only(F::Compound,compound,compound)&&
        OA::only(F::RoleComposition,role,accepted)&&OA::only(F::MixedComposition,mixed,mixed),"single family identity (not a grant)");
    ok&=check(OA::family(compound,role)==F::Conflict&&OA::family(role,compound)==F::Conflict&&
        OA::family(mixed,accepted)==F::Conflict&&OA::family(directOrphan,compound)==F::Conflict,
        "union owner/job competing family cannot select worker");
    ok&=check(OA::family(orphan,{})==F::RoleComposition&&OA::family({},directOrphan)==F::MixedComposition,"orphan/null keys claimed fail-closed, never generic");
    return ok?0:1;
}
