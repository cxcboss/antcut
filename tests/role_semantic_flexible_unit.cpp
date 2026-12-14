// Structural-only tests. Existing synthetic baseline fixture is not a
// producer/Store/media proof; actual host journey is independently required.
#define main role_fixed_structural_main
#include "role_composition_skeleton_unit.cpp"
#undef main
#include "rolecompositionsemanticowner.h"
namespace O=RoleCompositionSemanticOwner;
namespace U=SourceUnderstandingMultiRoleDiscovery::RoleUniverse;
namespace {
QJsonObject recognized(const QJsonObject&d){
    auto out=qualified(d),sources=out.value("sources").toObject();
    for(auto id:{QStringLiteral("coastNative"),QStringLiteral("hillNative")}){
        auto row=sources.value(id).toObject();QJsonArray samples;
        for(auto value:row.value("observations").toArray()){
            auto s=value.toObject();
            s["semantic"]=QJsonObject{{"scene","synthetic shoreline view"},{"events",QJsonArray{}},
                {"visibleText",QJsonArray{}},{"timestamp",QJsonObject{{"status","unavailable"}}}};
            samples.append(s);
        }
        row["observations"]=samples;sources[id]=row;
    }
    out["sources"]=sources;return out;
}
QJsonObject flexible(const QJsonObject&d){
    auto a=authority(d);QJsonArray slotsRows;for(int i=0;i<3;++i)slotsRows.append(QJsonObject{{"assets",QJsonArray{"coastNative","hillNative"}}});
    a["slots"]=slotsRows;a["slotPolicy"]=QJsonObject{{"min",1},{"max",3},{"minDurationMs",250}};
    a["goal"]="prioritize contrasting scenes";return a;
}
QJsonObject response(QJsonArray rows){return {{"version",1},{"dispatch",nonce},{"segments",rows}};}
void verifyChoice(const QJsonObject&a,const QJsonObject&q,const QJsonObject&d,const QJsonObject&c,int n){
    auto f=K::Frozen::freeze(a,q,d,nonce,true);check(f.frozen(),"actual scoped shape admits delegated policy");
    check(f.providerProjection().value("slotPolicy")==a.value("slotPolicy")&&
        f.providerProjection().value("goal")==a.value("goal"),"opaque finite goal and count bound");
    const auto r=f.consume(K::wire(c),a,q,d);
    check(bool(r)&&r.draft.value("pictures").toArray().size()==n&&r.draft.value("audio").toArray()==QJsonArray{a.value("audio")}&&
        r.draft.value("captions").toArray()==QJsonArray{a.value("caption")}&&r.draft.value("totalMs")==5000,
        "delegated candidate count only; native fixed roles unchanged");
    check(f.bindingCurrent(r.binding,r.draft,a,q,d)&&!f.consume(K::wire(c),a,q,d),"one-shot accepted binding");
}
void rejectChoice(const QJsonObject&a,const QJsonObject&q,const QJsonObject&d,const QJsonObject&c){
    auto f=K::Frozen::freeze(a,q,d,nonce,true);check(f.frozen(),"valid flexible fixture");
    check(!f.consume(K::wire(c),a,q,d)&&!f.consume(K::wire(candidate()),a,q,d),"reject and consume once");
}
}
int main(){try{
    const auto d=document(),q=recognized(d),a=flexible(d);
    check(U::inspect(a,d).valid(),"native universe independently checks delegated prefix");
    const auto one=response(QJsonArray{piece(0,1,0,1000,5000,0)});
    const auto two=candidate();
    const auto three=response(QJsonArray{piece(0,0,0,0,1500,0),piece(1,1,0,1500,1500,1500),piece(2,0,1,4000,2000,3000)});
    verifyChoice(a,q,d,one,1);verifyChoice(a,q,d,two,2);verifyChoice(a,q,d,three,3);
    rejectChoice(a,q,d,response({}));
    rejectChoice(a,q,d,response(QJsonArray{piece(0,0,0,0,1200,0),piece(1,1,0,2200,1200,1200),
        piece(2,0,1,4400,1200,2400),piece(3,0,2,6500,1400,3600)}));
    rejectChoice(a,q,d,mutatePiece(three,1,"slot",slot(2)));
    rejectChoice(a,q,d,response(QJsonArray{piece(0,0,0,900,200,0),piece(1,1,0,1000,4800,200)}));
    rejectChoice(a,q,d,mutatePiece(two,1,"source",alias(7)));
    rejectChoice(a,q,d,mutatePiece(two,1,"timelineStartMs",1999));
    auto bad=a;bad["goal"]="private-draft-name";check(!U::inspect(bad,d).valid()&&!K::Frozen::freeze(bad,q,d,nonce,true).frozen(),"goal not native authority");
    bad=a;bad["slotPolicy"]=QJsonObject{{"min",1},{"max",4},{"minDurationMs",250}};
    check(!U::inspect(bad,d).valid()&&!K::Frozen::freeze(bad,q,d,nonce,true).frozen(),"max cannot diverge from declared slots");
    // New varied, independently explicit owner utterances. No prescribed
    // slot count in any of these; exact roles, timeline and goal remain.
    const QString first=QStringLiteral("用当前项目已导入的所有视频剪成一个可编辑草稿。片段数量、取舍、顺序和时长由你决定。画面重点是场景变化。旁白用《voiceNative.private-name》全长。字幕用《captionsNative.private-name》原文和原时码。以旁白时长为准。保留原声。只保存草稿。");
    const QString second=QStringLiteral("字幕用《captionsNative.private-name》。字幕原文和原时间轴不动。旁白完整保留。旁白用《voiceNative.private-name》。使用本项目导入的全部视频素材。制作一份可编辑草稿。由你挑选画面片段和顺序。画面重点是可见动作。总时长与旁白一致。");
    auto third=second;third.replace("总时长与旁白一致","总时长为5秒");third.replace("画面重点是可见动作","选材目标：突出特写");
    for(const auto&text:{first,second,third}){
        const auto parsed=O::compile(text,d);
        if(parsed.isEmpty())throw std::runtime_error(O::clarify(text,d).toUtf8().constData());
        check(parsed.value("slotPolicy").toObject().value("min")==1&&parsed.value("slotPolicy").toObject().value("max")==8&&
            parsed.value("videos").toObject().size()==3&&K::delegatedGoal(parsed.value("goal")),
            "explicit whole bin/roles; host allows delegated count");
    }
    auto missing=second;missing.replace("旁白完整保留。","");check(O::compile(missing,d).isEmpty(),"no inferred full voice from mere role name");
    auto contradiction=first;contradiction+="不改草稿。";check(O::compile(contradiction,d).isEmpty(),"global hold never becomes write");
    auto foreign=first;foreign.replace("当前项目","其他项目");check(O::compile(foreign,d).isEmpty(),"no foreign scope");
    auto polluted=first;polluted.replace("场景变化","/private/secret.mp4");check(O::compile(polluted,d).isEmpty(),"no arbitrary raw goal");
    auto forced=first;forced+="共2段。";check(O::compile(forced,d).isEmpty(),"contradictory count rejected");
    auto exact=second;exact+="共2段。";const auto fixed=O::compile(exact,d).value("slotPolicy").toObject();
    check(fixed.value("min")==2&&fixed.value("max")==2,"explicit count remains exact");
    std::cout<<"ROLE_SEMANTIC_FLEXIBLE_UNIT synthetic_only=1 variable_count=1 goal=1 owner_order=1 denies=1\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}}
