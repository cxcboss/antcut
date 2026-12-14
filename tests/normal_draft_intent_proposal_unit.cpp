#include "common.h"
#include "normaldraftintentproposal.h"
#include <QCoreApplication>
#include <iostream>
namespace P=NormalDraftIntentProposal;
namespace W=NormalDraftIntentWire;
namespace S=SelectionIntentWire;
namespace {
QByteArray raw(const QJsonObject&o){return QJsonDocument(o).toJson(QJsonDocument::Compact);}
QJsonObject sample(const QJsonObject&wire){
    const auto shape=W::inspect(wire);QString a,b,c;QJsonArray pics;
    for(auto v:wire.value("sources").toArray()){
        const auto row=v.toObject();const auto id=row.value("source").toString(),kind=row.value("kind").toString();
        if(kind=="video")pics.append(id);
        else if(kind=="audio"){if(a.isEmpty())a=id;else b=id;}
        else if(kind=="subtitle")c=id;
    }
    return {{"version",2},{"turn",shape.turn},{"kind","draft"},
        {"goal",QJsonObject{{"purpose","coherent_sequence"},{"pace","delegated"},{"visualPriority","coherence"}}},
        {"picture",QJsonObject{{"policy","delegate_bounded"},{"sources",pics}}},
        {"duration",QJsonObject{{"mode","fixed"},{"minMs",6000},{"maxMs",6000}}},
        {"voice",QJsonObject{{"state","use"},{"source",a},{"placement","whole_at_zero"},{"gainBp",10000}}},
        {"music",QJsonObject{{"state","use"},{"source",b},{"placement","whole_at_zero"},{"gainBp",2500}}},
        {"captions",QJsonObject{{"state","use"},{"source",c},{"placement","authored_clock_at_zero"}}},
        {"protections",QJsonObject{{"preserveVideoAudio",true},{"currentCanvas",true},{"noGenerated",true},{"noExport",true}}},
        {"unknowns",QJsonArray{}}};
}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);try{
        const auto item=[](QString id,QString kind,int n){
            return QJsonObject{{"id",id},{"name","confidential-name-"+id},{"kind",kind},{"durationMs",n},{"imported",true}};
        };
        const QJsonObject d{{"id","private-root-identity"},{"revision",7},{"name","private-root-label"},
            {"clips",QJsonArray{}},{"assets",QJsonArray{item("private-a","video",8000),item("private-b","video",8000),
                item("private-c","audio",6000),item("private-d","audio",6000),item("private-e","subtitle",0)}}};
        const QStringList all{"private-a","private-b","private-c","private-d","private-e"};
        const QJsonObject cfg{{"kind","api"},{"endpoint","http://127.0.0.1:18000/v1"},{"model","intent-model"}};
        bool live=true;auto current=[&]{return live;};
        const auto prepare=[&](P::Session&r,QString text="请剪个自然的短片，画面和声音衔接舒服",QString scope="whole_imported",
                               QStringList selected=QStringList{}){
            return r.prepare(text,d,"private-root-identity","native-owner","native-job",scope,selected.isEmpty()?all:selected,cfg,current);
        };
        // Chinese, English, genuinely vague user requests. These are schema
        // fixture inputs, not proof of online language understanding.
        for(auto prompt:QStringList{"请剪个自然的短片，画面和声音衔接舒服",
            "Please make an editable sequence with a natural rhythm and the imported audio.",
            "帮我剪一个舒服一点的版本"}){
            P::Session r;require(prepare(r,prompt),"normal scope prepared");
            const auto wire=r.takeWire(d,cfg,current);
            require(W::inspect(wire)&&wire.value("writeAuthority")==false&&wire.value("sourceEvidence")=="not_qualified"&&!wire.contains("slots"),"opaque v2 read only; no placeholders");
            for(auto m:{"private-","confidential-name","native-owner","native-job","routeHash","apiKey"})
                require(!raw(wire).contains(m),"native identities absent");
            const auto good=sample(wire);require(W::candidate(W::inspect(wire),good),"complete optional voice/music/SRT proposal");
            require(r.consume(raw(good),d,cfg,current)&&r.phase()==P::Phase::AwaitingConfirmation,"proposal is not write authority");
            auto view=r.localReview(d,cfg,current);
            require(view.value("requiresExplicitConfirmation")==true&&view.value("writeAuthority")==false&&
                view.value("sourceLabels").toObject().size()==5,"native presentation chosen rows only");
            const auto basis=r.confirm(view.value("confirmation").toString(),view.value("candidateHash").toString(),true,d,cfg,current);
            require(basis.value("state")=="confirmed_intent_only"&&basis.value("writeAuthority")==false&&
                basis.value("sourceEvidence")=="not_qualified"&&basis.value("recognitionRequired")==true&&
                basis.value("scopePolicy")=="whole_imported"&&basis.value("selected").toArray().size()==5,"native confirmation is pre-recognition");
            require(r.confirm(view.value("confirmation").toString(),view.value("candidateHash").toString(),true,d,cfg,current).isEmpty(),"one-shot confirmation");
        }
        P::Session base;require(prepare(base),"base");auto wire=base.takeWire(d,cfg,current);auto good=sample(wire);
        auto shape=W::inspect(wire);
        const auto deny=[&](const QJsonObject&x){require(!W::candidate(shape,x),"invalid candidate");};
        auto bad=good;bad["commands"]=QJsonArray{};deny(bad);
        bad=good;bad["writeAuthority"]=true;deny(bad);
        bad=good;bad["turn"]="T00000000000000000000000000000000";deny(bad);
        auto music=good.value("music").toObject();music["source"]=good.value("voice").toObject().value("source");bad=good;bad["music"]=music;deny(bad);
        music["source"]="S00000000000000000000000000000000";bad["music"]=music;deny(bad);
        auto caption=good.value("captions").toObject();caption["durationMs"]=5000;bad=good;bad["captions"]=caption;deny(bad);
        auto protect=good.value("protections").toObject();protect["noExport"]=false;bad=good;bad["protections"]=protect;deny(bad);
        const QJsonValue null(QJsonValue::Null);
        const auto absent=QJsonObject{{"state","none"},{"source",null},{"placement",null},{"gainBp",null}};
        auto optional=good;optional["voice"]=absent;optional["captions"]=QJsonObject{{"state","none"},{"source",null},{"placement",null}};
        require(W::candidate(shape,optional),"music only optional voice/SRT");
        auto unknown=good;auto g=good.value("goal").toObject();g["purpose"]=null;unknown["goal"]=g;unknown["kind"]="clarify";
        unknown["unknowns"]=QJsonArray{"purpose"};require(W::candidate(shape,unknown),"honest clarify");
        bad=unknown;bad["unknowns"]=QJsonArray{};deny(bad);
        bad=unknown;bad["kind"]="draft";deny(bad);
        require(base.consume(raw(unknown),d,cfg,current)&&base.phase()==P::Phase::TerminalReadOnly,"no native write on ambiguity");
        require(base.confirm("","",true,d,cfg,current).isEmpty(),"read-only terminal no approval");
        P::Session dupe;require(prepare(dupe),"dupe");auto w=dupe.takeWire(d,cfg,current);
        auto bytes=raw(sample(w));bytes.insert(1,"\"version\":2,");require(!dupe.consume(bytes,d,cfg,current),"duplicate JSON keys");
        P::Session stale;require(prepare(stale),"stale");w=stale.takeWire(d,cfg,current);require(stale.consume(raw(sample(w)),d,cfg,current),"candidate");
        auto view=stale.localReview(d,cfg,current);auto changed=d;changed["revision"]=8;
        require(stale.confirm(view.value("confirmation").toString(),view.value("candidateHash").toString(),true,changed,cfg,current).isEmpty(),"revision drift no confirmation");
        P::Session revoke;require(prepare(revoke),"revoked");w=revoke.takeWire(d,cfg,current);live=false;
        require(!revoke.consume(raw(sample(w)),d,cfg,current)&&revoke.phase()==P::Phase::Cancelled,"owner revoke");
        live=true;P::Session noConsent;require(prepare(noConsent),"no consent");w=noConsent.takeWire(d,cfg,current);
        require(noConsent.consume(raw(sample(w)),d,cfg,current),"candidate");view=noConsent.localReview(d,cfg,current);
        require(noConsent.confirm(view.value("confirmation").toString(),view.value("candidateHash").toString(),false,d,cfg,current).isEmpty(),"no owner approval");
        P::Session revokedConfirmation;require(prepare(revokedConfirmation),"post-candidate revoke");
        w=revokedConfirmation.takeWire(d,cfg,current);require(revokedConfirmation.consume(raw(sample(w)),d,cfg,current),"candidate");
        view=revokedConfirmation.localReview(d,cfg,current);revokedConfirmation.cancel();
        require(revokedConfirmation.confirm(view.value("confirmation").toString(),view.value("candidateHash").toString(),true,d,cfg,current).isEmpty(),
            "closed native session cannot be reused");
        P::Session mismatched;require(prepare(mismatched),"confirmation hash");
        w=mismatched.takeWire(d,cfg,current);require(mismatched.consume(raw(sample(w)),d,cfg,current),"candidate");
        view=mismatched.localReview(d,cfg,current);
        require(mismatched.confirm(view.value("confirmation").toString(),QString(64,u'0'),true,d,cfg,current).isEmpty(),"changed candidate not approved");
        P::Session route;require(prepare(route),"route");auto changedCfg=cfg;changedCfg["model"]="other-model";
        require(route.takeWire(d,changedCfg,current).isEmpty(),"route drift rejected; ABA requires native lease epoch");
        P::Session subset;require(!prepare(subset,"做一份短片","whole_imported",all.mid(0,4)),"whole cannot omit source");
        P::Session selected;require(prepare(selected,"做一份短片","selected",all.mid(0,4)),"selected read-only scope");
        w=selected.takeWire(d,cfg,current);require(W::inspect(w).kinds.size()==4&&!raw(w).contains("private-e"),"selected omitted row absent");
        P::Session foreign;require(!prepare(foreign,"做一份短片","selected",{"not-in-project"}),"foreign scope");
        // A positive bin subtitle duration is still not authored evidence.
        auto positiveSubtitle=d;auto assets=positiveSubtitle.value("assets").toArray();
        auto subtitle=assets.at(4).toObject();subtitle["durationMs"]=6000;assets[4]=subtitle;positiveSubtitle["assets"]=assets;
        P::Session authoredUnknown;require(authoredUnknown.prepare("整理画面与声音",positiveSubtitle,"private-root-identity","native-owner","native-job",
            "whole_imported",all,cfg,current),"positive legacy subtitle duration admitted only as unknown");
        auto scopedWire=authoredUnknown.takeWire(positiveSubtitle,cfg,current);auto rows=scopedWire.value("sources").toArray();
        bool found=false;for(qsizetype i=0;i<rows.size();++i){auto row=rows.at(i).toObject();
            if(row.value("kind")!="subtitle")continue;
            require(row.value("durationMs").isNull(),"actual projection subtitle duration always null before cue qualification");
            row["durationMs"]=6000;rows[i]=row;found=true;}
        require(found,"subtitle projected");scopedWire["sources"]=rows;
        require(!W::inspect(scopedWire),"positive subtitle duration on v2 wire rejected");
        for(auto key:QStringList{"markers","workRange","exportSegments","internalTimelineDraft"}){
            auto nonempty=d;
            if(key=="workRange")nonempty[key]=QJsonObject{{"startMs",0},{"endMs",1000}};
            else if(key=="internalTimelineDraft")nonempty[key]=true;
            else nonempty[key]=QJsonArray{QJsonObject{{"id","nonempty"}}};
            P::Session notBlank;require(!notBlank.prepare("整理画面与声音",nonempty,"private-root-identity","native-owner","native-job",
                "whole_imported",all,cfg,current),"full emptyDraft guard, not clips only");
        }
        P::Session privateName;require(!prepare(privateName,"使用 confidential-name-private-a 做短片"),"unresolved private label blocked");
        require(!P::exclusiveUnclaimed(QJsonObject{{"recognizedCreativeOwner",QJsonObject{}}},{}),"competing recognized route");
        require(!P::exclusiveUnclaimed({},QJsonObject{{"roleSkeletonAuthority",QJsonObject{}}}),"competing role");
        require(P::exclusiveUnclaimed({},{}),"unclaimed");
        std::cout<<"NORMAL_DRAFT_INTENT_V2_PURE_ONLY\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
