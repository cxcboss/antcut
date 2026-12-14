// Source-only contract for the owner grammar; no live source or draft writes.
#include "occurrenceowner.h"
#include "legacycompound.h"
#include <QCoreApplication>
#include <cstdio>
namespace {
bool check(bool yes,const QString&label){if(!yes)std::fprintf(stderr,"FAIL %s\n",qPrintable(label));return yes;}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    using P=OccurrenceEditPrep::Placement;
    using E=OccurrenceEditPrep::Edge;
    qputenv("ANTCUT_LEGACY_COMPOUND_ENABLE","1");qputenv("ANTCUT_OCCURRENCE_OWNER_FIXED_ENABLE","1");
    qunsetenv("ANTCUT_OWNER_OPERATION_AST_ENABLE");
    const QString old="把当前时间线4到6秒的主轨视频从末尾剪掉半秒，保持起点不变，不移动其他片段";
    const QString relative="当前时间线4秒至6秒的主轨视频开头裁掉0.5秒，保持时间线起点不变，后续同一主轨片段向前移动本次裁剪的时长";
    bool ok=check(OccurrenceOwner::parse(old).valid,"legacy fixed unchanged");
    ok &=check(OccurrenceOwner::attempt(relative)&&!OccurrenceOwner::parse(relative).valid,"default off denies new ripple");
    qputenv("ANTCUT_OWNER_OPERATION_AST_ENABLE","1");
    struct Expected{QString owner;P place;E edge;qint64 cut;};
    const QList<Expected> positive{
        {old,P::FixedStart,E::Tail,500},
        {relative,P::RippleFollowingPrimary,E::Head,500},
        {"保持片段起点不变，把当前时间线上4到6秒的主画面末尾剪去250毫秒，后面的主轨视频前移250毫秒",P::RippleFollowingPrimary,E::Tail,250},
        {"将其后同一主轨镜头统一前移这次剪掉的长度，当前时间线4到6秒的主画面片段开头裁去半秒，保持起点不变",P::RippleFollowingPrimary,E::Head,500},
        {"当前时间线4秒至6秒的主轨视频末尾裁掉1秒，不进行波纹移动，保持起点不变",P::FixedStart,E::Tail,1000}
    };
    for(const auto&c:positive){
        const auto ast=OccurrenceOwner::parse(c.owner);
        ok &=check(ast.valid&&ast.timeline.start==4000&&ast.timeline.end==6000&&ast.placement==c.place&&ast.edge==c.edge&&ast.cut==c.cut,c.owner);
    }
    const QStringList rejected{
        "当前时间线4到6秒的主轨视频开头剪掉半秒，保持起点不变，自动收拢空隙",
        "当前时间线4到6秒的主轨视频开头剪掉半秒，保持起点不变，把之后所有片段前移半秒",
        "当前时间线4到6秒的主轨视频开头剪掉半秒，保持起点不变，后续主轨片段前移1秒",
        "当前时间线4到6秒的主轨视频开头剪掉半秒，保持起点不变，后续主轨片段前移半秒，字幕不动",
        "当前时间线4到6秒的主轨视频开头剪掉半秒，后续主轨片段前移半秒",
        "如果把当前时间线4到6秒的主轨视频开头剪掉半秒，保持起点不变，后续主轨片段前移半秒",
        "原片4到6秒的主轨视频开头剪掉半秒，保持起点不变，后续主轨片段前移半秒",
        "当前时间线4到6秒的主轨视频开头剪掉半秒，保持起点不变，后续主轨片段前移半秒？",
        "当前时间线4到6秒的主轨视频开头剪掉半秒，保持起点不变，后续主轨片段前移半秒，不动草稿",
        "当前时间线4到6秒的主轨视频开头剪掉2秒，保持起点不变，后续主轨片段前移2秒"
    };
    for(const auto&p:rejected)ok &=check(!OccurrenceOwner::parse(p).valid,p);
    // Additional structural independent controls: incomplete/unknown
    // lexical classification can never itself grant authority.
    const auto variant=QStringLiteral("时间线上4到6秒的主轨视频末尾裁掉半秒，后面的同一主轨片段向前移动本次裁剪长度，保持片段起点不变");
    const auto parsed=OccurrenceOwner::parse(variant);
    ok &=check(parsed.valid&&parsed.edge==E::Tail&&parsed.placement==P::RippleFollowingPrimary&&parsed.cut==500,variant);
    for(const auto&p:QStringList{
        "时间线上4到6秒的主轨视频末尾裁掉半秒，后续主轨片段前移半秒，保持片段起点不变，然后删掉字幕",
        "时间线上4到6秒的主轨视频末尾裁掉半秒吗？保持片段起点不变，后续主轨片段前移半秒",
        "时间线上4到6秒的主轨视频末尾裁掉半秒，后续主轨片段前移半秒，保持片段起点不变，别动草稿",
        "时间线上4到6秒的主轨视频末尾裁掉「半秒」，后续主轨片段前移半秒，保持片段起点不变",
        "时间线上4到6秒的主轨视频末尾裁掉半秒，等我确认后再前移后续主轨片段，保持片段起点不变"})
        ok &=check(!OccurrenceOwner::parse(p).valid,p);
    return ok?0:1;
}
