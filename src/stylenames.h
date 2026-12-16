#pragma once
#include "common.h"
#include "core/store.h"
#include "core/diagnostics.h"
#include <QRegularExpression>
#include <QSet>

namespace StyleNames {
inline QString key(QString s) {
    static const QRegularExpression separators(QStringLiteral(R"([\p{Z}\p{P}\p{Cf}\s]+)"));
    return s.normalized(QString::NormalizationForm_KC).toCaseFolded().remove(separators);
}

struct Catalog {
    QSet<QString> used;
    QJsonArray names;
    explicit Catalog(const Store &db,const QString &exclude={}) {
        for(const auto &v:db.list("styles")){
            const auto row=v.toObject();
            if(row["id"]==exclude)continue;
            const auto name=row["name"].toString().trimmed();
            const auto normalized=key(name);
            used.insert(normalized);
            // Provide short preset names, never paths, records or long legacy file titles.
            // The local collision check still covers every saved name.
            static const QRegularExpression label(QStringLiteral(R"(^[\p{L}\p{M}\p{N} ·_-]{1,16}$)"));
            static const QRegularExpression han(QStringLiteral(R"(^\p{Han}{2,8}$)"));
            if(row["pendingStyleName"].toBool())continue;
            if(label.match(name).hasMatch()&&!name.startsWith("sk-",Qt::CaseInsensitive))names.append(name);
            else if(han.match(normalized).hasMatch())names.append(normalized);
        }
    }
    QString unique(const QString &base) const {
        if(!used.contains(key(base)))return base;
        for(int n=2;;++n){
            const auto suffix=QString::number(n);
            const auto value=base.left(8-suffix.size())+suffix;
            if(!used.contains(key(value)))return value;
        }
    }
    void validate(const QString &name) const {
        require(!key(name).isEmpty(),"请输入风格名称");
        require(!used.contains(key(name)),"已有同名风格，请换一个名称");
    }
};

inline QJsonValue existing(const Store &db,const QJsonObject &style) {
    if(!style["pendingStyleName"].toBool())return QJsonValue::Undefined;
    return Catalog(db,style["id"].toString()).names;
}

inline QString choose(const Catalog &catalog,const QJsonArray &choices,const QString &summary) {
    static const QRegularExpression valid(QStringLiteral(R"(^\p{Han}{2,8}$)"));
    static const QRegularExpression generic(QStringLiteral("^(?:新风格|参考风格|学习风格|视频风格|剪辑风格|未命名|风格名称|这是|这个视频|本视频|主要讲|视频展示|正在学习|介绍了|展示了|教你|今天|我们)"));
    for(const auto &v:choices){
        const auto name=v.toString().trimmed();
        if(valid.match(name).hasMatch()&&!generic.match(name).hasMatch()&&name!=summary&&!catalog.used.contains(key(name)))return name;
    }
    return {};
}

// Resolve against the live catalog inside the same write transaction as
// the style. Another learning task may have claimed the first choice.
inline void finish(const Store &db,const QJsonObject &before,QJsonObject &learned){
    const auto suggestions=learned.take("styleNameCandidates").toArray();
    learned.remove("pendingStyleName");
    learned["name"]=before["name"];
    const auto id=learned["id"].toString();
    if(!before["pendingStyleName"].toBool()){
        if(db.get("styles",id)["name"]!=before["name"])Catalog(db,id).validate(before["name"].toString());
        return;
    }
    const Catalog catalog(db,id);
    const auto summary=learned["referenceStudy"].toObject()["summary"].toString();
    auto name=choose(catalog,suggestions,summary);
    const bool fallback=name.isEmpty();
    if(fallback){
        // An invalid or absent suggestion must not discard a successful study.
        QString base=summary.isEmpty()?"参考音色":"镜头随记";
        for(const auto &word:QStringList{"开箱","手工","探店","游戏","旅行","教程","解说","动画","美食"}){
            if(summary.contains(word)){base=word+"随拍";break;}
        }
        name=catalog.unique(base);
    }
    learned["name"]=name;
    Diagnostics::record("style.name_selected",{{"styleId",Diagnostics::id(id)},{"result",fallback?"fallback":"model"},
        {"reason",fallback?(suggestions.isEmpty()?"missing_candidates":"no_unique_candidate"):"none"}});
}
}
