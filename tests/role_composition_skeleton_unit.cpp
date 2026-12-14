#include "rolecompositionskeleton.h"
#include <stdexcept>
#include <iostream>

// Pure synthetic structural unit; no actual producer receipt, held byte,
// provider, project Store, native write or physical source is exercised.
namespace K=RoleCompositionSkeleton;
namespace R=RoleCompositionPlan;
namespace {
const QString nonce="d0123456789abcdef0123456789abcdef";
void check(bool ok,const char*msg){if(!ok)throw std::runtime_error(msg);}
QString digest(QChar c){return QString(64,c);}
QJsonObject range(int l,int r){return {{"startMs",l},{"endMs",r}};}
QJsonObject row(QString id,QString kind,QChar content,int duration=12000){
    return {{"id",id},{"kind",kind},{"name",id+".private-name"},{"path","/private/synthetic/"+id},
        {"imported",true},{"durationMs",duration},{"contentId",digest(content)}};
}
QJsonObject sample(int ms,const QString&kind="visual_sample"){return {{"sampleMs",ms},{"kind",kind}};}
QJsonObject document(){
    auto voice=row("voiceNative","audio",u'c',4000);voice["libraryAudioKind"]="voice";
    return {{"id","draftNative"},{"name","private-draft-name"},{"revision",19},{"width",1920},{"height",1080},{"fps",30},
        {"clips",QJsonArray{}},{"assets",QJsonArray{row("coastNative","video",u'a'),row("hillNative","video",u'b'),
            voice,row("captionsNative","subtitle",u'd',3800),row("foreignNative","video",u'e')}}};
}
QJsonObject authority(const QJsonObject&d){
    return {{"version",K::version},{"project",d.value("id")},{"owner","ownerNative"},{"job","jobNative"},{"epoch","9"},
        {"revision",d.value("revision")},{"beforeHash",ScopeEvidence::snapshotHash(d)},{"ownerHash",digest(u'1')},
        {"queue",digest(u'2')},{"queueGeneration",7},{"routeHash",digest(u'3')},{"total",QJsonObject{{"mode","voice_end"}}},
        {"audio",QJsonObject{{"assetId","voiceNative"},{"purpose","voice"},{"track","voice"},{"timelineStartMs",1000},
            {"sourceInMs",0},{"durationMs",4000},{"gain",.8}}},
        {"caption",QJsonObject{{"assetId","captionsNative"},{"timelineOffsetMs",750},{"preserveAll",true}}},
        {"slots",QJsonArray{QJsonObject{{"assets",QJsonArray{"coastNative","hillNative"}}},
            QJsonObject{{"assets",QJsonArray{"coastNative"}}}}},
        {"videos",QJsonObject{{"coastNative",QJsonArray{range(0,3000),range(4000,10000)}},
                              {"hillNative",QJsonArray{range(1000,6000)}}}},
        {"canvas",QJsonObject{{"width",1920},{"height",1080},{"fps",30},{"resizeDimensions",false},{"fixFPS",false}}},
        {"protections",QJsonObject{{"preserveSourceAudio",true},{"noGenerated",true},{"noMusic",true},{"noExport",true}}},
        {"taste","calm"}};
}
QJsonObject qualified(const QJsonObject&d){
    QJsonObject sources;
    for(const auto&v:d.value("assets").toArray()){
        const auto a=v.toObject();const auto id=a.value("id").toString(),kind=a.value("kind").toString();
        if(id=="foreignNative")continue;
        const auto receipt=id=="coastNative"?u'4':id=="hillNative"?u'5':id=="voiceNative"?u'6':u'7';
        auto entry=QJsonObject{{"proof",R::sourceRow(a,kind,digest(receipt))}};
        if(id=="coastNative"){entry["ranges"]=QJsonArray{range(0,3000),range(4000,10000)};entry["observations"]=QJsonArray{sample(1000,"wide"),sample(5000,"still"),sample(7000)};}
        if(id=="hillNative"){entry["ranges"]=QJsonArray{range(1000,6000)};entry["observations"]=QJsonArray{sample(2500,"movement")};}
        if(id=="voiceNative")entry["sourceDurationMs"]=4000;
        if(id=="captionsNative"){entry["cueCount"]=3;entry["firstCueMs"]=100;entry["maxCueEndMs"]=3800;}
        sources[id]=entry;
    }
    return {{"seal",digest(u'8')},{"sources",sources}};
}
QString alias(int i){return nonce+"_v"+QString::number(i);}
QString slot(int i){return nonce+"_s"+QString::number(i);}
QString obs(int source,int index){return alias(source)+"_o"+QString::number(index);}
QJsonObject piece(int slotIndex,int source,int observation,int in,int duration,int at){
    return {{"slot",slot(slotIndex)},{"source",alias(source)},{"observation",obs(source,observation)},
        {"sourceInMs",in},{"durationMs",duration},{"timelineStartMs",at}};
}
QJsonObject candidate(){
    // Sorted private IDs map coast to v0 and hill to v1. Production uses
    // only aliases from the frozen opaque projection, never native ids.
    return {{"version",K::version},{"dispatch",nonce},{"segments",QJsonArray{
        piece(0,1,0,1500,2000,0),piece(1,0,1,4000,3000,2000)}}};
}
QJsonObject mutate(QJsonObject o,const QString&field,const QString&key,const QJsonValue&value){
    auto nested=o.value(field).toObject();nested[key]=value;o[field]=nested;return o;
}
QJsonObject mutateSource(QJsonObject q,const QString&id,const QString&field,const QJsonValue&value){
    auto sources=q.value("sources").toObject();sources[id]=mutate(sources,id,field,value).value(id);q["sources"]=sources;return q;
}
QJsonObject mutatePiece(QJsonObject c,int i,const QString&field,const QJsonValue&value){
    auto segments=c.value("segments").toArray();auto p=segments.at(i).toObject();p[field]=value;segments[i]=p;c["segments"]=segments;return c;
}
void reject(const QJsonObject&a,const QJsonObject&q,const QJsonObject&d,const QJsonObject&c){
    auto f=K::Frozen::freeze(a,q,d,nonce);check(f.frozen(),"rejection test fixture freeze");
    const auto result=f.consume(K::wire(c),a,q,d);
    check(!result&&result.draft.isEmpty()&&result.binding.isEmpty(),"candidate rejected without partial authority");
    check(!f.frozen()&&!f.consume(K::wire(candidate()),a,q,d),"rejection spends one-shot permit");
}
void noFreeze(const QJsonObject&a,const QJsonObject&q,const QJsonObject&d){
    auto f=K::Frozen::freeze(a,q,d,nonce);check(!f.frozen()&&f.providerProjection().isEmpty(),"bad private basis must not freeze/egress");
}
}
int main(){try{
    const auto d=document(),a=authority(d),q=qualified(d),c=candidate();
    check(!K::enabled(),"no host/feature activation by a pure kernel");
    auto original=K::Frozen::freeze(a,q,d,nonce);
    check(original.frozen(),"valid skeleton freezes");
    auto f=std::move(original);
    check(!original.frozen()&&!original.consume(K::wire(c),a,q,d)&&f.frozen(),"moving permit invalidates old owner");
    const auto p=f.providerProjection();const auto bytes=K::wire(p);
    check(p.value("writeAuthority")==false&&p.value("totalMs")==5000&&p.value("taste")=="calm","derived total and finite owner taste");
    for(const auto&s:{"draftNative","ownerNative","jobNative","coastNative","hillNative","voiceNative","captionsNative",
                      "foreignNative","private-draft-name","/private/","ownerHash","routeHash","receipt","contentId","gain","caption","voice"})
        check(!bytes.contains(s),"opaque wire excludes private identity or local roles");
    const auto result=f.consume(K::wire(c),a,q,d);check(bool(result),"valid independently bounded choice");
    check(!f.frozen()&&f.providerProjection().isEmpty()&&!f.consume(K::wire(c),a,q,d),"consume once");
    check(result.draft.value("pictures").toArray()==QJsonArray{
        QJsonObject{{"assetId","hillNative"},{"sourceInMs",1500},{"durationMs",2000},{"timelineStartMs",0}},
        QJsonObject{{"assetId","coastNative"},{"sourceInMs",4000},{"durationMs",3000},{"timelineStartMs",2000}}},"private exact lowered visual schedule");
    check(result.draft.value("audio").toArray()==QJsonArray{a.value("audio")}&&
        result.draft.value("captions").toArray()==QJsonArray{a.value("caption")}&&
        result.draft.value("canvas")==a.value("canvas")&&result.draft.value("protections")==a.value("protections")&&
        result.draft.value("totalMs")==5000,"fixed local fields copied exclusively from private authority");
    check(!result.draft.contains("sources")&&!result.draft.contains("queueGeneration")&&
        !result.draft.value("captions").toArray().at(0).toObject().contains("cueCount")&&
        !R::validate(d,result.draft),"lowering is explicitly not a qualified grant");
    check(f.bindingCurrent(result.binding,result.draft,a,q,d),"exact durable binding and current basis");
    auto damaged=result.binding;damaged["candidateHash"]=digest(u'9');
    check(!f.bindingCurrent(damaged,result.draft,a,q,d),"changed durable candidate digest rejected");
    auto changedDraft=result.draft;changedDraft["totalMs"]=6000;
    check(!f.bindingCurrent(result.binding,changedDraft,a,q,d),"changed lowered draft rejected");
    auto stale=a;stale["queueGeneration"]=8;
    check(!f.bindingCurrent(result.binding,result.draft,stale,q,d),"queue generation drift rejected");
    auto alternative=c;alternative["segments"]=QJsonArray{piece(0,0,0,0,2000,0),piece(1,0,1,4000,3000,2000)};
    auto g=K::Frozen::freeze(a,q,d,nonce);const auto alt=g.consume(K::wire(alternative),a,q,d);
    check(bool(alt)&&alt.draft!=result.draft&&!g.bindingCurrent(result.binding,result.draft,a,q,d),"actual alternative accepted but no binding substitution");

    auto fixed=a;fixed["total"]=QJsonObject{{"mode","fixed"},{"ms",5000}};fixed.remove("taste");
    auto h=K::Frozen::freeze(fixed,q,d,nonce);
    check(h.frozen()&&!h.providerProjection().contains("taste")&&bool(h.consume(K::wire(c),fixed,q,d)),"explicit total without invented taste");
    for(const auto&bad:QList<QJsonObject>{
        mutatePiece(c,0,"source","hillNative"),mutatePiece(c,0,"source",alias(42)),
        mutatePiece(c,1,"source",alias(1)),mutatePiece(c,0,"slot",slot(1)),
        mutatePiece(c,0,"sourceInMs",0),mutatePiece(c,1,"sourceInMs",2500),
        mutatePiece(c,1,"sourceInMs",4000.25),mutatePiece(c,1,"durationMs","3000"),
        mutatePiece(c,1,"durationMs",0),mutatePiece(c,1,"durationMs",3001),mutatePiece(c,1,"durationMs",2999),
        mutatePiece(c,1,"timelineStartMs",1999),mutatePiece(c,1,"timelineStartMs",2001),
        mutatePiece(c,0,"observation",obs(0,0)),mutatePiece(c,0,"observation",obs(1,7)),
        mutatePiece(c,1,"sourceInMs",6000),mutatePiece(c,1,"gain",.2),
        mutatePiece(c,1,"assetId","foreignNative"),mutatePiece(c,1,"description","invented semantic text")
    })reject(a,q,d,bad);
    for(const auto&extra:QStringList{"audio","caption","gain","offset","canvas","protections","commands","route","privateHistory"}){
        auto bad=c;bad[extra]=QJsonObject{};reject(a,q,d,bad);
    }
    auto bad=c;bad["dispatch"]="dffffffffffffffffffffffffffffffff";reject(a,q,d,bad);
    bad=c;bad["version"]="1";reject(a,q,d,bad);
    bad=c;bad["segments"]=QJsonArray{piece(0,1,0,1500,2000,0)};reject(a,q,d,bad);
    bad=c;bad["segments"]=QJsonArray{piece(0,0,1,4000,2000,0),piece(1,0,1,4500,3000,2000)};
    reject(a,q,d,bad); // source overlaps, even within individually allowed windows

    // Different aliases of identical physical content cannot repeat the
    // same range. Equal hashes here are synthetic, not file proof.
    auto duplicate=d;auto rows=duplicate.value("assets").toArray();auto hill=rows.at(1).toObject();hill["contentId"]=digest(u'a');rows[1]=hill;duplicate["assets"]=rows;
    const auto da=authority(duplicate),dq=qualified(duplicate);
    auto repeated=c;repeated["segments"]=QJsonArray{piece(0,1,0,1000,2000,0),piece(1,0,0,0,3000,2000)};
    reject(da,dq,duplicate,repeated);

    // Strict duplicate keys (including escape-equivalent spelling) and
    // malformed JSON. Rejected candidate cannot subsequently be accepted.
    for(const auto&raw:QList<QByteArray>{
        QByteArray("{\"version\":1,\"version\":1}"),QByteArray("{\"version\":1,\"ver\\u0073ion\":1}"),
        QByteArray("{invalid"),QByteArray(300000,'x')
    }){
        auto once=K::Frozen::freeze(a,q,d,nonce);check(once.frozen()&&!once.consume(raw,a,q,d)&&!once.consume(K::wire(c),a,q,d),"malformed candidate spent");
    }
    for(const auto&invalid:QList<QJsonObject>{
        mutate(a,"audio","gain",-1),mutate(a,"audio","gain",2.01),mutate(a,"audio","gain","0.8"),mutate(a,"audio","durationMs",3999),
        mutate(a,"audio","sourceInMs",1),mutate(a,"audio","timelineStartMs",118000),mutate(a,"audio","purpose","music"),
        mutate(a,"caption","preserveAll",false),mutate(a,"caption","timelineOffsetMs",-1),mutate(a,"caption","timelineOffsetMs",5000),
        mutate(a,"caption","text","invented"),mutate(a,"canvas","width",1080),mutate(a,"protections","noMusic",false),
        mutate(a,"total","mode","guess"),mutate(a,"total","ms",5000),mutate(a,"videos","coastNative",QJsonArray{range(0,12001)}),
        mutate(a,"videos","coastNative",QJsonArray{range(0,6000),range(5000,10000)}),
        mutate(a,"videos","coastNative",QJsonArray{range(0,3000),range(3000,10000)})
    })noFreeze(invalid,q,d);
    auto adjacent=mutate(a,"videos","coastNative",QJsonArray{range(0,3000),range(3000,10000)});
    auto adjacentProof=mutateSource(q,"coastNative","ranges",adjacent.value("videos").toObject().value("coastNative"));
    auto bridge=c;bridge["segments"]=QJsonArray{piece(0,1,0,1500,2000,0),piece(1,0,1,2500,3000,2000)};
    reject(adjacent,adjacentProof,d,bridge); // do not infer merged proof domain
    auto missing=a;missing.remove("audio");noFreeze(missing,q,d);
    auto foreign=a;foreign["slots"]=QJsonArray{QJsonObject{{"assets",QJsonArray{"foreignNative"}}}};noFreeze(foreign,q,d);
    auto excessive=a;QJsonArray lots;for(int i=0;i<121;++i)lots.append(QJsonObject{{"assets",QJsonArray{"coastNative","hillNative"}}});
    excessive["slots"]=lots;noFreeze(excessive,q,d);
    auto taste=a;taste["taste"]="private narrative";noFreeze(taste,q,d);
    auto drift=q;drift["seal"]=digest(u'9');
    auto pending=K::Frozen::freeze(a,q,d,nonce);check(!pending.consume(K::wire(c),a,drift,d),"proof basis drift on response");
    noFreeze(a,mutateSource(q,"coastNative","observations",QJsonArray{sample(3500)}),d);
    noFreeze(a,mutateSource(q,"hillNative","ranges",QJsonArray{range(0,6000)}),d);
    noFreeze(a,mutateSource(q,"voiceNative","sourceDurationMs",3999),d);
    noFreeze(a,mutateSource(q,"captionsNative","maxCueEndMs",4500),d);
    noFreeze(a,mutateSource(q,"captionsNative","cueCount",1001),d);
    noFreeze(a,mutateSource(q,"coastNative","observations",QJsonArray{sample(1000,"arbitrary-private-text")}),d);
    auto proof=q.value("sources").toObject().value("coastNative").toObject().value("proof").toObject();proof["contentId"]=digest(u'f');
    noFreeze(a,mutateSource(q,"coastNative","proof",proof),d);
    auto wrongDoc=d;wrongDoc["revision"]=20;noFreeze(a,q,wrongDoc);
    auto malformedNonce=K::Frozen::freeze(a,q,d,"jobNative");check(!malformedNonce.frozen(),"nonce must be independent opaque syntax");
    auto repeatedNonce=K::Frozen::freeze(a,q,d,"dffffffffffffffffffffffffffffffff");
    check(repeatedNonce.frozen()&&!repeatedNonce.consume(K::wire(c),a,q,d),"late reply from earlier nonce");
    // New semantic projection is a separate explicit mode, using canonical
    // sampled observations rather than substituting a guess for content.
    // No existing original structural predicate is removed or relaxed.
    auto semanticQualified=q;
    auto observationsFor=[&](const QString&asset,QString scene){
        auto rows=semanticQualified.value("sources").toObject().value(asset).toObject().value("observations").toArray();
        for(qsizetype i=0;i<rows.size();++i){
            auto x=rows.at(i).toObject();auto at=x.value("sampleMs").toInteger();
            x["semantic"]=QJsonObject{{"scene",scene},{"events",QJsonArray{"a moving object"}},
                {"visibleText",QJsonArray{QJsonObject{{"text","BETA 39"},{"role","caption"},{"uncertain",true},{"box",QJsonValue::Null}}}},
                {"timestamp",QJsonObject{{"status","exact"},{"pts",at},{"timeBaseNumerator",1},{"timeBaseDenominator",1000}}}};
            rows[i]=x;
        }
        return rows;
    };
    semanticQualified=mutateSource(semanticQualified,"coastNative","observations",observationsFor("coastNative","a wide sea view"));
    semanticQualified=mutateSource(semanticQualified,"hillNative","observations",observationsFor("hillNative","a green footpath"));
    auto goal=a;goal["goal"]="choose a calm opening, then a moving subject";
    auto semantic=K::Frozen::freeze(goal,semanticQualified,d,nonce,true);
    const auto semanticWire=semantic.providerProjection();const auto semanticBytes=K::wire(semanticWire);
    check(semantic.frozen()&&semanticWire.value("unobservedTime")=="unknown"&&semanticWire.value("goal")==goal.value("goal")&&
        semanticBytes.contains("a wide sea view")&&semanticBytes.contains("a green footpath")&&semanticBytes.contains("BETA 39")&&
        semanticBytes.contains("provider_frame_observation")&&semanticBytes.contains("sample_point_only")&&semanticBytes.contains("uncertain"),"strict semantic sampled wire");
    check(!semanticBytes.contains("coastNative")&&!semanticBytes.contains("/private/")&&!semanticBytes.contains("contentId")&&
          !semanticBytes.contains("voiceNative"),"semantic wire still opaque and fixed local roles undisclosed");
    check(bool(semantic.consume(K::wire(c),goal,semanticQualified,d)),"semantic mode changes no lowering authority");
    check(!K::Frozen::freeze(goal,q,d,nonce,true).frozen(),"strict selection rejects uninformative position-only samples");
    auto privateGoal=goal;privateGoal["goal"]="use /private/unknown.mov";
    check(!K::Frozen::freeze(privateGoal,semanticQualified,d,nonce,true).frozen(),"private owner goal rejected");
    auto denySemantic=[&](const QString&asset,const QString&field,const QJsonValue&value){
        auto rows=semanticQualified.value("sources").toObject().value(asset).toObject().value("observations").toArray();
        auto first=rows.first().toObject();auto fields=first.value("semantic").toObject();fields[field]=value;first["semantic"]=fields;rows[0]=first;
        auto damaged=mutateSource(semanticQualified,asset,"observations",rows);
        check(!K::Frozen::freeze(goal,damaged,d,nonce,true).frozen(),"bad semantic rejected");
    };
    check(K::privateSemanticText(QStringLiteral("displayed x.mp4"),QStringList{"x.mp4"})&&
          K::privateSemanticText(QStringLiteral("seen A-3"),QStringList{"A-3"})&&
          !K::privateSemanticText(QStringLiteral("a blue frame"),QStringList{"blue"}),"short file-like private literals and common semantic word separation");
    denySemantic("coastNative","scene","local path /Users/test/private.mov");
    denySemantic("coastNative","scene","unrelated asset foreignNative");
    denySemantic("coastNative","scene",semanticQualified.value("sources").toObject().value("hillNative").toObject().value("proof").toObject().value("receipt"));
    denySemantic("hillNative","timestamp",QJsonObject{{"status","exact"},{"pts",2599},{"timeBaseNumerator",1},{"timeBaseDenominator",1000}});
    denySemantic("hillNative","visibleText",QJsonArray{QJsonObject{{"text","invented text"},{"role","confirmed"},{"uncertain",false},{"box",QJsonValue::Null}}});
    auto incomplete=semanticQualified.value("sources").toObject().value("coastNative").toObject().value("observations").toArray();
    incomplete.removeFirst();
    check(!K::Frozen::freeze(goal,mutateSource(semanticQualified,"coastNative","observations",incomplete),d,nonce,true).frozen(),"every authorized visual range needs observed semantics");
    std::cout<<"PASS pure skeletal authority, opaque one-shot visual candidate and private exact lowering\n";return 0;
}catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}}
