#pragma once
#include "selectionintentwire.h"

// Read-only interpretation, NOT evidence, a source grant, a native plan,
// arbitrary commands, or a publication receipt. Existing W55 opaque source
// envelope is reused. Native owner approval is a separate subsequent step.
namespace NormalDraftIntentWire {
namespace W=SelectionIntentWire;
inline constexpr int maxTimelineMs=120000;
struct Shape {
    QString turn; QHash<QString,QString> kinds;QHash<QString,qint64> durations;
    explicit operator bool()const{return !turn.isEmpty()&&!kinds.isEmpty();}
};
inline QJsonObject project(const QJsonObject&v1){
    if(!W::inspect(v1))return {};
    QJsonObject v2=v1;v2["version"]=2;v2["mode"]="normal_draft_intent";
    // Potential occurrence slots only belong to the v1 contract. The
    // interpretation stage should not send unrelated placeholder aliases.
    v2.remove("slots");
    // Imported subtitle metadata is not a qualified authored cue clock,
    // even if a positive legacy duration appears in its bin row.
    QJsonArray rows;
    for(auto v:v2.value("sources").toArray()){
        auto row=v.toObject();
        if(row.value("kind")=="subtitle")row["durationMs"]=QJsonValue(QJsonValue::Null);
        rows.append(row);
    }
    v2["sources"]=rows;
    return v2;
}
inline Shape inspect(const QJsonObject&v2){
    if(!W::keys(v2,{"version","mode","turn","writeAuthority","sourceEvidence","intentText","sources"})||
       !W::number(v2.value("version"),2,2)||v2.value("mode")!="normal_draft_intent"||
       v2.value("writeAuthority")!=false||!v2.value("writeAuthority").isBool()||
       v2.value("sourceEvidence")!="not_qualified"||!W::alias(v2.value("turn"),u'T')||
       !v2.value("intentText").isString()||v2.value("intentText").toString().trimmed().isEmpty()||
       v2.value("intentText").toString().size()>W::maxText||!v2.value("sources").isArray())return {};
    Shape shape;shape.turn=v2.value("turn").toString();
    auto sources=v2.value("sources").toArray();
    if(sources.isEmpty()||sources.size()>W::maxSources)return {};
    for(auto v:sources){
        if(!v.isObject())return {};
        const auto row=v.toObject();const auto id=row.value("source").toString(),kind=row.value("kind").toString();
        if(!W::keys(row,{"source","kind","durationMs"})||!W::alias(row.value("source"),u'S')||
           shape.kinds.contains(id)||!QStringList{"video","audio","subtitle"}.contains(kind)||
           (kind=="subtitle"?!row.value("durationMs").isNull():!W::number(row.value("durationMs"),1,86400000)))return {};
        shape.kinds[id]=kind;shape.durations[id]=row.value("durationMs").toInteger(0);
    }
    return shape;
}
inline bool choice(const QJsonValue&v,const QStringList&allowed){
    return v.isString()&&allowed.contains(v.toString());
}
inline bool candidate(const Shape&s,const QJsonObject&o){
    if(!s||!W::keys(o,{"version","turn","kind","goal","picture","duration","voice","music","captions","protections","unknowns"})||
       !W::number(o.value("version"),2,2)||o.value("turn")!=s.turn||
       !choice(o.value("kind"),{"draft","read_only","clarify","unsupported"})||
       !o.value("unknowns").isArray())return false;
    const auto kind=o.value("kind").toString();
    QSet<QString> missing,declared,roles;
    // Only enums or bounded typed data leave the interpreter. No free-text
    // model assertions, unsupported tool/effect commands or authority flags.
    const auto goal=o.value("goal").toObject();
    if(!W::keys(goal,{"purpose","pace","visualPriority"}))return false;
    const auto enumOrUnknown=[&](const QJsonValue&v,const QString&field,const QStringList&choices){
        if(v.isNull()){missing.insert(field);return true;}
        return choice(v,choices);
    };
    if(!enumOrUnknown(goal.value("purpose"),"purpose",{"coherent_sequence","short_highlights","tell_story","visual_contrast","owner_review"})||
       !enumOrUnknown(goal.value("pace"),"pace",{"calm","neutral","energetic","delegated"})||
       !enumOrUnknown(goal.value("visualPriority"),"visualPriority",{"movement","wide","detail","people","scene_contrast","coherence","delegated"}))return false;
    const auto pic=o.value("picture").toObject();
    if(!W::keys(pic,{"policy","sources"})||!pic.value("sources").isArray())return false;
    if(!enumOrUnknown(pic.value("policy"),"picturePolicy",{"delegate_bounded"}))return false;
    const auto pictures=pic.value("sources").toArray();QSet<QString> used;
    if(pictures.isEmpty())missing.insert("pictureSources");
    if(pictures.size()>W::maxSources)return false;
    for(auto v:pictures){
        const auto a=v.toString();if(!W::alias(v,u'S')||s.kinds.value(a)!="video"||used.contains(a))return false;
        used.insert(a);
    }
    const auto d=o.value("duration").toObject();
    if(!W::keys(d,{"mode","minMs","maxMs"}))return false;
    const auto dm=d.value("mode");
    if(dm.isNull())missing.insert("duration");
    else if(!choice(dm,{"fixed","range","voice_end","delegated"}))return false;
    if(dm=="fixed"||dm=="range"){
        if(!W::number(d.value("minMs"),250,maxTimelineMs)||!W::number(d.value("maxMs"),d.value("minMs").toInteger(),maxTimelineMs)||
           (dm=="fixed"&&d.value("minMs")!=d.value("maxMs")))return false;
    }else if(!d.value("minMs").isNull()||!d.value("maxMs").isNull())return false;
    // Independent audio roles; first milestone full source from t=0, gain
    // basis points, no inferred re-timing. Earlier or shifted audio requires
    // a later qualified contract, not a guessed fallback. Candidate's
    // proposal must be displayed as such and independently owner confirmed.
    const auto audio=[&](const QString&field){
        const auto a=o.value(field).toObject();
        if(!W::keys(a,{"state","source","placement","gainBp"}))return false;
        const auto state=a.value("state");
        if(state.isNull()){
            missing.insert(field);return a.value("source").isNull()&&a.value("placement").isNull()&&a.value("gainBp").isNull();
        }
        if(state=="none")return a.value("source").isNull()&&a.value("placement").isNull()&&a.value("gainBp").isNull();
        if(state!="use"||!W::alias(a.value("source"),u'S'))return false;
        const auto id=a.value("source").toString();
        if(s.kinds.value(id)!="audio"||s.durations.value(id)<=0||s.durations.value(id)>maxTimelineMs||roles.contains(id))return false;
        roles.insert(id);
        if(a.value("placement").isNull())missing.insert(field+"Placement");
        else if(a.value("placement")!="whole_at_zero")return false;
        if(a.value("gainBp").isNull())missing.insert(field+"Gain");
        else if(!W::number(a.value("gainBp"),0,20000))return false;
        if((dm=="fixed"||dm=="range")&&s.durations.value(id)>d.value("maxMs").toInteger())return false;
        return true;
    };
    if(!audio("voice")||!audio("music"))return false;
    if(dm=="voice_end"&&o.value("voice").toObject().value("state")!="use")return false;
    if(dm=="voice_end"&&o.value("music").toObject().value("state")=="use"&&
       s.durations.value(o.value("music").toObject().value("source").toString())>
       s.durations.value(o.value("voice").toObject().value("source").toString()))return false;
    const auto caption=o.value("captions").toObject();
    if(!W::keys(caption,{"state","source","placement"}))return false;
    if(caption.value("state").isNull()){
        missing.insert("captions");if(!caption.value("source").isNull()||!caption.value("placement").isNull())return false;
    }else if(caption.value("state")=="none"){
        if(!caption.value("source").isNull()||!caption.value("placement").isNull())return false;
    }else if(caption.value("state")=="use"){
        if(!W::alias(caption.value("source"),u'S')||s.kinds.value(caption.value("source").toString())!="subtitle")return false;
        if(caption.value("placement").isNull())missing.insert("captionPlacement");
        else if(caption.value("placement")!="authored_clock_at_zero")return false;
        // No guessed SRT clock/duration, cue texts or speaker confidence.
    }else return false;
    const auto protection=o.value("protections").toObject();
    if(!W::keys(protection,{"preserveVideoAudio","currentCanvas","noGenerated","noExport"})||
       protection.value("preserveVideoAudio")!=true||protection.value("currentCanvas")!=true||
       protection.value("noGenerated")!=true||protection.value("noExport")!=true)return false;
    const auto unknowns=o.value("unknowns").toArray();
    if(unknowns.size()>W::maxUnknowns)return false;
    for(auto v:unknowns){
        if(!v.isString()||declared.contains(v.toString()))return false;
        const auto u=v.toString();
        if(!missing.contains(u)&&!QStringList{"scope","editAuthority","hardConstraint","unsupportedFeature"}.contains(u))return false;
        declared.insert(u);
    }
    for(const auto&x:missing)if(!declared.contains(x))return false;
    if(kind=="draft")return declared.isEmpty()&&!pictures.isEmpty()&&
        (o.value("voice").toObject().value("state")=="use"||o.value("music").toObject().value("state")=="use"||caption.value("state")=="use");
    // Non-draft dispositions never become a write interpretation. A pure
    // consultation may be complete; ambiguous/unsupported must state why.
    return kind=="read_only"||!declared.isEmpty();
}
}
