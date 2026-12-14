#pragma once
#include "providerwholescope.h"

// A deny-only fence for the default-OFF empty-editor visual pilot. It
// cannot grant source access or change a valid historical v1 AST.
namespace EmptyCreativeConstraints {
inline bool unsupported(const QString&prompt){
    if(!ProviderWholeScope::emptyCreativeEnabled())return false;
    const auto v1=ProviderWholeScope::purposeV1(prompt),v2=ProviderWholeScope::emptyCreativePurpose(prompt);
    if(v1.constraints.value("selectedStyle")==true||v2.valid()&&v2.constraints.value("binGeometry").isObject())return false;
    bool root=v1.valid()||v2.valid();
    for(auto v:v2.parts)root|=v.toObject().value("kind")=="visualArtifact";
    const auto clauses=ClauseCertificate::classify(prompt);if(!clauses.complete)return false;
    using A=ClauseCertificate::Act;
    // Syntactic recognition only for an explicit present visual artifact
    // noun; the substring must never supply a positive write grant.
    static const QRegularExpression artifact(QStringLiteral(
        R"rx(^(?:(?:请|帮我|给我|替我|我想要|我想)\s*)*(?:剪(?:辑)?|做|制作|编排|组合|拼接|串联|生成)(?:出|成|为)?.{1,90}(?:短片|电影|影片|视频|影像|vlog|film|movie|video)$)rx"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression hardFormat(QStringLiteral(
        R"rx((?:分辨率|帧率|画幅|尺寸|横屏|竖屏|[0-9０-９]{3,4}[pＰ]|[248２４８][kＫ]|[0-9０-９]+\s*(?:[:：比×xX])[0-9０-９]+|[0-9０-９]+\s*(?:fps|帧每秒)))rx"),
        QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression hardComponent(QStringLiteral(
        R"rx((?:带|包含|含有|添加|新增|加上|加入|配上|生成)(?:新的|额外|一条|一段)?(?:字幕|旁白|配音|音乐|配乐|音效|文本|文字))rx"));
    bool hard=false;
    for(const auto&span:clauses.spans){
        if(span.act==A::Deferred||span.act==A::QueryNow||span.act==A::GlobalHold||span.act==A::LocalHold)continue;
        const auto text=ClauseCertificate::speechHead(ClauseCertificate::masked(prompt,span));
        root|=artifact.match(text).hasMatch();
        hard|=hardFormat.match(text).hasMatch()||hardComponent.match(text).hasMatch();
    }
    return root&&(hard||(!v1.valid()&&v2.malformed));
}
inline QString clarification(const QJsonObject&job){
    return job.value("providerWholeClarification").toObject().value("emptyCreativeUnsupported")==true?
        QStringLiteral("本轮暂不支持该组合，草稿未修改。"):QStringLiteral("请明确镜头时长、数量或顺序。");
}
}
