// Isolated synthetic pure contract test. No provider, recognized source,
// model, OS lease, native commit, rendering or product qualification.
#define main prior_recognized_creative_contract_fixture_main
#include "recognized_creative_contract_unit.cpp"
#undef main
#include "ordinarywholeadmission.h"
#include "recognizedcreativeowner.h"

namespace U=ProviderWholeScope;
namespace A=OrdinaryWholeAdmission;
namespace H=SourceUnderstandingCatalog;
namespace {
constexpr auto flag="ANTCUT_ORDINARY_SEMANTIC_SLOTS_ENABLE";
QJsonObject nativeDoc(){
    auto d=doc();auto assets=d.value("assets").toArray();
    for(qsizetype i=0;i<assets.size();++i){
        auto row=assets.at(i).toObject();
        const auto path=row.value("path").toString();
        QFile file(path);check(file.open(QIODevice::WriteOnly),"fresh synthetic inert file");
        check(file.write("synthetic fixture only")==22,"fixture bytes");file.close();
        row["contentSignature"]=analysisFileSignature(path);assets[i]=row;
    }
    d["assets"]=assets;return d;
}
QJsonObject ownerFor(const QString&text,const QJsonObject&d,const A::Inventory&inv,bool slot){
    const QString mid="synthetic-owner-id";
    const auto pid=d.value("id"),rev=d.value("revision");
    const auto hash=ScopeEvidence::promptHash(text);
    QJsonObject consent{{"version",1},{"action","create_draft_with_recognized_facts"},{"project",pid},{"owner",mid},
        {"revision",rev},{"beforeHash",ScopeEvidence::snapshotHash(d)},{"ownerHash",hash},
        {"scopeHash",sha(u'e')},{"routeHash",sha(u'f')},{"receiptBindingsHash",sha(u'd')},
        {"descriptorHash",H::hash(inv.descriptors)},{"sourcePolicy","current_imported"}};
    if(slot)consent["goalKind"]=U::ordinarySlotGoalKind;
    return {{"id",mid},{"role","user"},{"text",text},
        {"ownerProjectRoute",QJsonObject{{"version",1},{"origin",pid},{"target",pid},{"turnId",mid},
            {"targetRevision",rev},{"switched",false},{"effectiveHash",hash},{"rawHash",hash}}},
        {U::ordinaryConsentKey,consent}};
}
QJsonObject selectedPlan(const QString&first,const QString&second){
    // Independent synthetic unit shape. Candidate observation/slot labels
    // do not create authority; actual review is a separate runtime gate.
    return {{"version",1},{"dispatch",planNonce},{"segments",QJsonArray{
        piece("asset-opaque-a",first),piece("asset-opaque-b",second)}}};
}
}
int main(){
    try{
        QTemporaryDir tmp;check(tmp.isValid(),"synthetic unit scratch root");
        fixtureDirectory=tmp.path();
        const auto d=nativeDoc();const auto inv=A::inventory(d);check(bool(inv),"inert fixture inventory shape");
        qunsetenv(flag);qputenv("ANTCUT_ORDINARY_WHOLE_ADMISSION_ENABLE","1");
        const QString aesthetic="用现有视频剪个短片，成片时长4秒，不加字幕";
        const QString explicitSeparate="用这些素材剪成一条短片，分别选取雾林、岩壁各2秒的镜头，雾林在岩壁之前，成片时长4秒，不添加字幕，不导出";
        const QString ordered="用这些素材剪成一条短片，依次选取海岸、峡谷各2秒的镜头，成片时长4秒，不新增额外声音或文字";
        const QString implicitOrdered="剪个短片，依照竹林、古桥的次序各取2秒，成片时长4秒，不添加文字和声音";
        const auto old=A::compile(aesthetic,d,inv,"synthetic-owner-id",sha(u'e'),sha(u'f'));
        check(!old.isEmpty()&&!old.contains("goalKind"),"old default shape");
        check(!U::ordinarySemanticSlotsEnabled()&&!U::ordinaryUiGoal(explicitSeparate)&&
              A::compile(explicitSeparate,d,inv,"synthetic-owner-id",sha(u'e'),sha(u'f'),true).isEmpty(),"new UI route default off");
        qputenv(flag,"1");
        check(A::compile(aesthetic,d,inv,"synthetic-owner-id",sha(u'e'),sha(u'f'),true)==old,"old aesthetic certificate exact even when feature on");
        const auto three=WholePurpose::orderedSemanticSlots("依次选取落叶、山径、石屋各3秒的镜头");
        check(three.valid&&three.value.value("ordered")==true&&three.value.value("slots").toArray().size()==3,"independent three-slot ordered grammar");
        WholePurpose::Accumulator ast;ast.add(three,0,32);
        check(ast.finish()&&ast.values.value("slotBefore").toArray().size()==2&&ast.values.value("slotOrder").toArray().size()==3,"native adjacency graph not label syntax");
        const auto negative=WholePurpose::noNewComponentList("不新增额外声音或文字");
        check(negative.valid&&negative.kind=="forbid"&&negative.value.value("flags").toArray().size()==4&&
              negative.value.value("flags").toArray().contains("forbidNewCaption"),"typed text and audio additive ban");
        check(!WholePurpose::noNewComponentList("不添加配乐和新素材").valid&&
              !WholePurpose::noNewComponentList("删除声音").recognized&&
              !WholePurpose::noNewComponentList("不保留声音").recognized,"no partial unknown list or existing audio action");
        for(const auto&text:QStringList{explicitSeparate,ordered,implicitOrdered}){
            const auto goal=U::ordinaryUiGoal(text);check(bool(goal),"exact native slot UI route");
            check(goal.whole.source==U::Source::CurrentImported&&goal.brief.value("before").toArray().size()==1&&
                  goal.brief.value("slots").toArray().size()==2&&
                  goal.whole.constraints.value("totalDuration").toObject().value("minMs")==4000,"typed order, count and duration");
            check(A::compile(text,d,inv,"synthetic-owner-id",sha(u'e'),sha(u'f')).isEmpty(),"old raw qualification cannot obtain new slot branch");
            const auto preview=A::compile(text,d,inv,"synthetic-owner-id",sha(u'e'),sha(u'f'),true);
            check(!preview.isEmpty()&&U::ordinarySlotCertificate(preview)&&preview.value("writeAuthority")==false&&
                  preview.value("state")=="qualification_only"&&preview.value("discretionary")==QJsonArray{"pacing"},"distinct private UI-only preview");
            const auto hard=preview.value("hard").toObject();
            check(hard.value("noAdditions").toArray().size()==6&&hard.value("noExport")==true&&hard.value("observedRanges")==inv.ranges,"no expanded permissions");
        }
        // Root noun is descriptive only. These otherwise well-formed
        // slot requests cannot silently promise unsupported controls.
        const QString rootTail="，分别选取水塘、木屋各2秒的镜头，水塘在木屋之前，成片时长4秒，不新增文字和声音";
        for(const auto&artifact:QStringList{"静音短片","混音视频","淡入淡出短片","加速短片","降低音量成片",
            "音量降低视频","倒放短片","降噪短片","4个镜头的短片","半分钟视频","25帧的短片","1080像素视频"}){
            const auto text=QStringLiteral("用这些素材剪成一条")+artifact+rootTail;
            check(!U::ordinaryUiGoal(text)&&A::compile(text,d,inv,"synthetic-owner-id",sha(u'e'),sha(u'f'),true).isEmpty(),
                "embedded root operation or unparsed quantity cannot become descriptive goal");
        }
        check(U::visualArtifactDenied("混音短片")&&U::visualArtifactDenied("淡出视频")&&
              U::visualArtifactHasHardQuantity("4个镜头的短片")&&!U::visualArtifactHasHardQuantity("旅行短片"),
              "shared established artifact deny-only guards");
        for(const auto&text:QStringList{
            ordered+QStringLiteral("，删除原声"),
            ordered+QStringLiteral("，加入音乐"),
            ordered+QStringLiteral("，导出"),
            ordered+QStringLiteral("，成片时长7秒"),
            ordered+QStringLiteral("，使用其他项目里的素材"),
            QStringLiteral("用这些素材剪成一条短片，依次选取竹林、竹林各2秒的镜头，不导出"),
            QStringLiteral("用这些素材剪成一条短片，分别选取竹林、石桥各2秒的镜头，竹林在石桥之前，石桥在竹林之前，不导出"),
            QStringLiteral("用这些素材剪成一条短片，分别选取古桥、草地各2秒的镜头，成片时长5秒，不导出"),
            QStringLiteral("用这些素材剪成一条短片，依次选取古桥、草地各2秒的镜头，不新增声音和未知组件")})
            check(!U::ordinaryUiGoal(text)&&A::compile(text,d,inv,"synthetic-owner-id",sha(u'e'),sha(u'f'),true).isEmpty(),"unresolved/contradictory slots fail closed");
        for(auto name:{"ANTCUT_ORDINARY_WHOLE_SUBMIT_ENABLE","ANTCUT_RECOGNIZED_CREATIVE_NATIVE_QUALIFICATION_ENABLE",
                       "ANTCUT_RECOGNIZED_CREATIVE_TRANSPORT_ENABLE","ANTCUT_SOURCE_UNDERSTANDING_PLAN_ENABLE",
                       "ANTCUT_RECOGNIZED_WHOLE_VISUAL_ROUTE_ENABLE"})qputenv(name,"1");
        auto owner=ownerFor(ordered,d,inv,true);
        const auto cert=A::compileSubmitted(owner,d,sha(u'f'));
        check(!cert.isEmpty()&&U::ordinarySlotCertificate(cert)&&cert.value("writeAuthority")==true&&U::ordinaryConsentValid(owner,cert),
              "discriminated durable shape, no live authority claimed");
        owner["recognizedCreativeOwner"]=cert;
        check(RecognizedCreativeOwner::current(cert,owner,d,sha(u'f'))&&U::semanticPurposeForOwner(owner,d).valid(),"same AST, brief and exact cert recompiled");
        check(A::compileSubmitted(ownerFor(ordered,d,inv,false),d,sha(u'f')).isEmpty(),"missing new explicit UI consent kind");
        auto altered=owner;auto alteredCert=cert;alteredCert.remove("goalKind");altered["recognizedCreativeOwner"]=alteredCert;
        check(!RecognizedCreativeOwner::current(alteredCert,altered,d,sha(u'f'))&&!U::semanticPurposeForOwner(altered,d).valid(),"stripped mode cannot fall back");
        alteredCert=cert;auto badBrief=cert.value("brief").toObject();badBrief["before"]=QJsonArray{};alteredCert["brief"]=badBrief;
        altered["recognizedCreativeOwner"]=alteredCert;
        check(!RecognizedCreativeOwner::current(alteredCert,altered,d,sha(u'f'))&&!U::semanticPurposeForOwner(altered,d).valid(),"stripped hard order rejected");
        const auto f=C::Frozen::freeze(d,cert.value("hard").toObject(),cert.value("brief").toObject(),projection(),
            {{sourceA,sha(u'a')},{sourceB,sha(u'b')}},sourceProofs(),planNonce,{});
        check(f.frozen()&&f.select(selectedPlan("slot-1","slot-2")),"native synthetic shadow valid only for exact typed order");
        check(!f.select(selectedPlan("slot-2","slot-1"))&&!f.select(selectedPlan("slot-1","slot-1"))&&
              !f.select(mutate(selectedPlan("slot-1","slot-2"),0,"durationMs",1000)),"swapped edge, duplicate, wrong duration denied");
        check(!f.providerPayload().contains("goalKind"),"private goal discriminator not transmitted");
        qunsetenv(flag);
        check(!U::ordinaryConsentValid(owner,cert)&&!RecognizedCreativeOwner::current(cert,owner,d,sha(u'f'))&&
              !U::semanticPurposeForOwner(owner,d).valid(),"turning new route off denies existing marker, no fallback");
        std::cout<<"ordinary semantic UI source-only shaped controls (no native lease or model)\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
