// Independently authored, synthetic in-memory documents, no source decode.
#include "sourcescopecertificate.h"
#include "providerrequest.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <iostream>
using namespace TurnExecutionContract;
namespace {
int count=0;
void check(bool b,const char* label){++count;if(!b){std::cerr<<"FAIL "<<label<<"\n";std::exit(1);}}
QJsonObject fixture(){
    QJsonArray assets{QJsonObject{{"id","red"},{"name","ruby.mp4"},{"kind","video"},{"durationMs",6000},{"hasAudio",true}},
        QJsonObject{{"id","blue"},{"name","sapphire.mp4"},{"kind","video"},{"durationMs",5000},{"hasAudio",true}},
        QJsonObject{{"id","binwav"},{"name","bell.wav"},{"kind","audio"},{"durationMs",7000}}};
    QJsonArray clips{QJsonObject{{"id","row1"},{"assetId","red"},{"track","video"},{"startMs",0},{"inMs",1000},{"durationMs",3000}},
        QJsonObject{{"id","row2"},{"assetId","blue"},{"track","video"},{"startMs",4000},{"inMs",2000},{"durationMs",2000}},
        QJsonObject{{"id","voice1"},{"track","voice"},{"durationMs",2400},{"startMs",0},{"inMs",0}}};
    return {{"id","project-synthetic"},{"revision",4},{"assets",assets},{"clips",clips}};
}
QJsonObject certificate(const QString&p,const QJsonObject&doc){return freeze(p,doc,"owner-turn");}
QJsonObject range(qint64 a,qint64 b){return {{"startMs",a},{"endMs",b}};}
void scope(const QString&p,const QJsonObject&doc,const QString&aid,qint64 a,qint64 b,bool speech,bool visual){
    const auto turn=certificate(p,doc);
    if(turn.value("kind")!="source_read"){std::cerr<<p.toStdString()<<" "<<turn.value("kind").toString().toStdString()<<"\n";}
    check(turn.value("kind")=="source_read","source read speech act");
    const auto proof=SourceScope::freezeRead(turn,p,doc,{},0);
    if(proof.value("ranges").toObject()!=QJsonObject{{aid,QJsonArray{range(a,b)}}})std::cerr<<QJsonDocument(proof).toJson().toStdString()<<"\n";
    check(proof.value("ranges").toObject()==QJsonObject{{aid,QJsonArray{range(a,b)}}},"exact bound source range");
    const auto m=ReadEvidence::assetMode(proof.value("readScope").toObject(),aid);
    check(m.value("speech").toBool()==speech&&m.value("visual").toBool()==visual,"exact modality");
    const auto owner=QJsonObject{{"id","owner-turn"},{"role","user"},{"text",p},{"sourceScopeCertificate",proof},{"turnExecutionContract",turn}};
    const auto j=QJsonObject{{"messageId","owner-turn"},{"scope",doc.value("id")},{"prompt",p},{"sourceScopeCertificate",proof},
        {"turnExecutionContract",turn},{"readEvidenceScope",proof.value("readScope")}};
    check(SourceScope::readCurrent(proof,turn,j,owner,doc),"live owner+document verification");
    auto drift=doc;drift["revision"]=5;
    check(!SourceScope::readCurrent(proof,turn,j,owner,drift),"revision drift");
    auto changed=owner;changed["text"]="other query";
    check(!SourceScope::readCurrent(proof,turn,j,changed,doc),"owner drift");
}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    for(auto key:{"ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","ANTCUT_OBSERVATION_NECESSITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE",
        "ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE"})qputenv(key,"0");
    const auto doc=fixture();
    check(inspect("只导出成片，不要修改时间线").kind==Kind::Other,"explicit artifact-only export keeps native guard");
    check(inspect("只咨询如何导出成片").kind==Kind::Read,"export capability question is not an export");
    check(inspect("先把第二段剪短，再导出成片，不要修改时间线").kind!=Kind::Other,"mixed edit and export does not bypass protected intent");
    for(const auto&p:QStringList{"现有旁白最长一条多少毫秒？只问现状。","如果不开音色参考，能否把写好的文案朗读出来？只解释步骤。",
        "假设把第二个视频的长度改为1.5秒，尾部会不会有空隙？","现在工程的帧率是多少？","这个字幕的字号是多少？"}){
        const auto c=certificate(p,doc);
        if(c.value("kind")!="read")std::cerr<<p.toStdString()<<" "<<c.value("kind").toString().toStdString()<<"\n";
        check(c.value("kind")=="read"&&noMedia(c),"pure read no media");
    }
    // Independently vary the whole-output syntax; a generic lack of a
    // finite operation token cannot turn a proven rebuild into no-media.
    for(const auto&p:QStringList{"清空现有时间线，用全部原片重新剪一条展示短片，不导出。",
        "清空当前时间线并用全部原片重新剪一部短片。","清空当前时间线，用全部原片重新剪成一部短片，不导出。"}){
        const auto c=certificate(p,doc);
        check(ProviderRebuild::ownerPurpose(p)&&presentEdit(c)&&!noMedia(c)&&!inspect(p).currentActions.contains("不导出"),
            "explicit isolated recut uses native whole speech without generic no-media");
    }
    for(const auto&p:QStringList{"明天清空现有时间线，用全部原片重新剪一条展示短片。",
        "如果我确认，清空当前时间线，用全部原片重新剪一条展示短片。",
        "不要清空当前时间线，用全部原片重新剪一条展示短片。",
        "清空其他项目时间线，用全部原片重新剪一条展示短片。",
        "字幕写成“清空当前时间线，用全部原片重新剪一条展示短片”。",
        "清空当前时间线，用全部原片重新剪一条展示短片，不要分析原片。",
        "怎么清空当前时间线，用全部原片重新剪一条展示短片？"}){
        check(!ProviderRebuild::ownerPurpose(p),"unproved recut never gains native whole authority");
    }
    const auto quoted=inspect("把第一行字幕改成“克隆素材原声，识别画面内容”。");
    check(quoted.kind==Kind::Edit&&!quoted.currentActions.contains("克隆")&&!quoted.currentActions.contains("识别画面"),"literal words never become active necessity");
    const auto finite=certificate("把第二个视频剪成1.5秒，原有旁白保持原样。",doc);
    check(finite.value("kind")=="edit","present finite + unrelated protection");
    check(noMedia(finite),"finite geometry no unrelated analysis");
    scope("第一个视频从0.5秒到1.5秒说了什么？",doc,"red",1500,2500,true,false);
    scope("素材库里的 bell.wav 从1秒到2秒实际说了什么？",doc,"binwav",1000,2000,true,false);
    scope("第二个视频的画面是什么颜色？",doc,"blue",2000,4000,false,true);
    const auto amb="画面出现了什么？";
    auto st=certificate(amb,doc);auto cert=SourceScope::freezeRead(st,amb,doc,{},0);
    check(st.value("kind")=="source_read"&&cert.value("ranges").toObject().isEmpty()&&!cert.value("reason").toString().isEmpty(),"no unrelated multi-source expansion");
    const QString protectedAggregate="画面出现了什么？不要看所有原片。";
    const auto protectedTurn=certificate(protectedAggregate,doc);
    const auto protectedScope=SourceScope::freezeRead(protectedTurn,protectedAggregate,doc,{},0);
    check(protectedScope.value("ranges").toObject().isEmpty(),"negative collection cannot authorize unrelated media");
    const QString noAudio="第一个视频从0.5秒到1.5秒说了什么？不要听原声。";
    const auto noAudioProof=SourceScope::freezeRead(certificate(noAudio,doc),noAudio,doc,{},0);
    check(noAudioProof.value("ranges").toObject().isEmpty(),"conflicting global modality read blocked");
    auto duplicate=doc;auto a=duplicate["assets"].toArray();auto copy=a.at(2).toObject();copy["id"]="duplicatewav";a.append(copy);duplicate["assets"]=a;
    const auto named="素材库里的 bell.wav 实际说了什么？";
    st=certificate(named,duplicate);cert=SourceScope::freezeRead(st,named,duplicate,{},0);
    check(cert.value("ranges").toObject().isEmpty()&&!cert.value("reason").toString().isEmpty(),"duplicate source name ambiguous");
    for(const auto&whole:QStringList{"哪个当前视频的画面更清楚？","当前时间线上的所有视频画面是什么颜色？"}){
        const auto t=certificate(whole,doc);const auto best=SourceScope::freezeRead(t,whole,doc,{},0);
        if(best.value("ranges").toObject().size()!=2)std::cerr<<whole.toStdString()<<" "<<QJsonDocument(best).toJson().toStdString()<<"\n";
        check(t.value("kind")=="source_read"&&best.value("ranges").toObject().size()==2&&
            !best.value("ranges").toObject().contains("binwav"),"actual explicit current collection only");
    }
    auto aliases=doc;auto ar=aliases["assets"].toArray();
    for(int i=0;i<ar.size();++i){auto row=ar.at(i).toObject();row["name"]=QStringList{"A1","A11","B11"}.at(i);ar.replace(i,row);}
    aliases["assets"]=ar;
    scope("视频名为“A11”的画面是什么颜色？",aliases,"blue",2000,4000,false,true);
    scope("视频名为“A11”的画面招牌写着什么？",aliases,"blue",2000,4000,false,true);
    scope("素材库里的「A11」从1秒到2秒画面是什么颜色？",aliases,"blue",1000,2000,false,true);
    scope("素材库里的「B11」从1秒到2秒实际说了什么？",aliases,"binwav",1000,2000,true,false);
    const QString negativeNamed="当前时间线上的所有视频画面是什么颜色？不要看视频名为“A11”。";
    const auto narrowed=SourceScope::freezeRead(certificate(negativeNamed,aliases),negativeNamed,aliases,{},0).value("ranges").toObject();
    check(!narrowed.contains("blue"),"explicit named exclusion never scans protected source");
    const QString unknownNegative="当前时间线上的所有视频画面是什么颜色？不要看视频名为“A111”。";
    const auto blocked=SourceScope::freezeRead(certificate(unknownNegative,aliases),unknownNegative,aliases,{},0).value("ranges").toObject();
    check(blocked.isEmpty(),"unresolved explicit source exclusion cannot authorize broad scan");
    auto aliasBad=certificate("视频名为“A111”的画面是什么颜色？",aliases);
    auto aliasScope=SourceScope::freezeRead(aliasBad,"视频名为“A111”的画面是什么颜色？",aliases,{},0);
    check(aliasScope.value("ranges").toObject().isEmpty()&&!aliasScope.value("reason").toString().isEmpty(),"no numeric substring alias");
    auto duplicateAliases=aliases;auto duplicatedRows=duplicateAliases["clips"].toArray();
    auto extra=duplicatedRows.at(1).toObject();extra["id"]="duplicateVisible";extra["startMs"]=9000;duplicatedRows.append(extra);
    duplicateAliases["clips"]=duplicatedRows;
    const QString aliasPrompt="视频名为“A11”的画面是什么颜色？";
    aliasBad=certificate(aliasPrompt,duplicateAliases);aliasScope=SourceScope::freezeRead(aliasBad,aliasPrompt,duplicateAliases,{},0);
    check(aliasScope.value("ranges").toObject().isEmpty()&&!aliasScope.value("reason").toString().isEmpty(),"duplicate visible label ambiguous");
    auto metaDoc=aliases;metaDoc["width"]=1920;metaDoc["height"]=1080;metaDoc["fps"]=25;
    auto metadataProject=[&](const QString&query){
        return ProviderRequest::dialogueProject(QJsonObject{{"prompt",query},{"dialogueContract",schema()}},metaDoc,
            QJsonObject{{"turnExecutionContract",certificate(query,metaDoc)}});
    };
    const auto help=metadataProject("如果不开音色参考，能否把写好的文案朗读出来？只解释步骤。");
    check(!help.isEmpty()&&!help.contains("clips")&&!help.contains("assets")&&help.size()==1,"capability hypothetical no current rows/text");
    auto metadata=metadataProject("现有旁白最长一条多少毫秒？只问现状。");
    check(metadata["clips"].toArray().size()==1&&metadata["clips"].toArray().first().toObject()["id"]=="clip-ref-1"&&
        metadata["clips"].toArray().first().toObject()["durationMs"]==2400&&!metadata.contains("assets"),"role scoped timing only");
    metadata=metadataProject("假设把第二个视频的长度改为1.5秒，尾部会不会有空隙？");
    if(metadata["clips"].toArray().size()!=1)std::cerr<<QJsonDocument(metadata).toJson().toStdString();
    check(metadata["clips"].toArray().size()==1&&metadata["clips"].toArray().first().toObject()["id"]=="clip-ref-1","hypothetical actual target only");
    metadata=metadataProject("当前工程的帧率是多少？");
    check(metadata["fps"]==25&&!metadata.contains("width")&&!metadata.contains("height")&&!metadata.contains("assets")&&!metadata.contains("clips"),"project fps only");
    metadata=metadataProject("视频名为“A11”的时长是多少？");
    check(metadata["clips"].toArray().size()==1&&metadata["clips"].toArray().first().toObject()["id"]=="clip-ref-1","exact visible metadata alias");
    metadata=metadataProject("素材库里的「A11」时长是多少？");
    check(metadata["assets"].toArray().size()==1&&metadata["assets"].toArray().first().toObject()["id"]=="asset-ref-1"&&
        metadata["assets"].toArray().first().toObject()["durationMs"]==5000,"explicit bin metadata alias");
    // Native identity never travels through an otherwise valid metadata
    // string; arbitrary unrelated literal identifiers remain legitimate.
    auto collisionDocument=metaDoc;
    auto collisionRows=collisionDocument.value("clips").toArray();
    auto caption=QJsonObject{{"id","native-caption-unique-123"},{"track","subtitle"},
        {"text","caption includes project-synthetic and native-caption-unique-123"},{"durationMs",750}};
    collisionRows.append(caption);collisionDocument["clips"]=collisionRows;
    const auto collisionQuery=QStringLiteral("当前字幕内容是什么？");
    const auto collisionProjection=ProviderRequest::dialogueProject({{"prompt",collisionQuery},{"dialogueContract",schema()}},
        collisionDocument,{{"turnExecutionContract",certificate(collisionQuery,collisionDocument)}});
    check(!collisionProjection.contains("id")&&collisionProjection.value("clips").toArray().size()==1&&
        !collisionProjection.value("clips").toArray().first().toObject().contains("text"),
        "native ID collision in caption content withheld");
    const auto injectedQuery=QStringLiteral("只解释如何把文字“project-synthetic”用作旁白。");
    check(dialogue(certificate(injectedQuery,collisionDocument)),"known-ID literal still independent dialogue");
    check(ProviderRequest::dialogueProject({{"prompt",injectedQuery},{"dialogueContract",schema()}},
        collisionDocument,{{"turnExecutionContract",certificate(injectedQuery,collisionDocument)}}).isEmpty(),
        "known current native ID in literal query is not sent");
    const auto unrelated=QStringLiteral("只解释如何把文字“230011aa-bb22-44ff-8899-334455667788”用作旁白。");
    check(dialogue(certificate(unrelated,collisionDocument))&&
        !ProviderRequest::dialogueProject({{"prompt",unrelated},{"dialogueContract",schema()}},
            collisionDocument,{{"turnExecutionContract",certificate(unrelated,collisionDocument)}}).isEmpty(),
        "unrelated ID-shaped user literal remains legitimate");
    auto mixture=certificate("第一个视频说了什么？把第二个视频剪成1.5秒。",doc);
    check(mixture.value("kind")=="edit","current edit cannot be swallowed by read");
    for(const auto&owner:QStringList{"按照选择的风格剪辑视频，缩短主画面","按所选风格剪辑当前视频，剪短主画面",
        "使用选定的风格剪辑视频，缩短主画面",
        "依照已选的风格编辑当前视频，剪短主画面",
        "用当前所选风格把现有时间线编辑，缩短整片画面"}){
        const auto t=certificate(owner,doc);
        check(selectedStyle(t)&&presentEdit(t)&&!noMedia(t)&&!directional(t),"complete selected-style current composition only");
        check(inspect(owner).currentActions.contains("风格")&&inspect(owner).currentActions.contains("画面"),
            "fully consumed selected-style application and shortening remain current actions");
    }
    for(const auto&owner:QStringList{"请缩短主画面","请剪短主画面","请剪短视频","请调整视频长度","请缩短视频"}){
        const auto t=certificate(owner,doc);
        check(t.value("kind")=="clarify"&&noMedia(t)&&!selectedStyle(t),"unbound picture length needs local scope");
    }
    for(const auto&owner:QStringList{"明天按所选风格剪辑视频，缩短主画面","如果需要按所选风格剪辑视频，缩短主画面",
        "按所选风格剪辑视频，缩短主画面吗？","字幕改成“按所选风格剪辑视频，缩短主画面”",
        "按所选风格剪辑视频，缩短主画面，删除第2段视频","按所选风格剪辑视频，缩短主画面，添加配音",
        "按所选风格剪辑视频，缩短主画面，导出","按其他项目的风格剪辑视频，缩短主画面",
        "如果依照已选风格编辑视频，剪短主画面","依照已选风格编辑视频吗？剪短主画面",
        "我打算依照已选风格编辑视频，剪短主画面","依照已选风格编辑视频教程，剪短主画面",
        "依照已选风格编辑视频，剪短主画面，添加配乐"}){
        check(!selectedStyle(certificate(owner,doc)),"no selected-style grant for unknown/conflicting/future/action");
    }
    for(const auto&owner:QStringList{"请缩短第2段视频","请把第二段视频剪短","第二个视频缩短一点"}){
        const auto t=certificate(owner,doc);
        check(directional(t)&&!selectedStyle(t),"explicit finite direction remains one-row route");
    }
    // The repeat action and role-protection clauses are independent AST
    // slots. No literal question, future, new action or source gain is
    // implicitly conferred by the continuation grammar.
    for(const auto&owner:QStringList{"再短一点，保留刚才的字幕","继续缩短一些，现有字幕保持不变",
        "帮我再剪短点，其他视频保持原样","再裁短","继续剪短一点，保留已有字幕"}){
        const auto t=certificate(owner,doc);
        const auto r=ScopeEvidence::inspect(owner,true);
        check(directional(t)&&r.historical&&r.effects==QSet<QString>{"trim"},"repeat direction only, role protection no mutation");
        const auto proof=SourceScope::freezeFinite(t,owner,doc,ScopeEvidence::bind("project-synthetic","owner-turn",owner,doc),{});
        check(proof.value("ranges").toObject().isEmpty(),"unproven history never opens source scope");
        check(ScopeEvidence::legacyAllowances(doc,owner).isEmpty(),"no prior target no write allowance");
    }
    for(const auto&owner:QStringList{"再短一点吗？","如果要再缩短一点","明天继续剪短","再缩短2秒","再短一点，添加字幕",
        "再短一点，删除字幕","再短一点，原声音量减半","不要再剪短","再短一点，保留刚才的字幕，再添加旁白",
        "再短一点，保留其他项目的字幕","再短一点，保留“刚才”的字幕","再短一点，选中的第二段字幕改一下"})
        check(!ClauseCertificate::priorDirectionalShortenSpeech(owner),"repeat grammar denies extra action, question, duration, foreign or untrusted literal");
    // A fixed-placement main-picture shortening is deliberately narrower
    // than a ripple/whole-film rewrite. Keep existing gaps, block newly
    // uncovered intervals even under a visible secondary-lane overlay.
    const QJsonObject styleProof{{"rows",QJsonObject{{"row1","certified"},{"row2","certified"}}}};
    auto shorten=[&](QJsonObject d,int first,int tail){
        auto clips=d.value("clips").toArray();auto a=clips.at(0).toObject(),b=clips.at(1).toObject();
        a["durationMs"]=first;b["durationMs"]=tail;clips.replace(0,a);clips.replace(1,b);d["clips"]=clips;return d;
    };
    check(SelectedStyleComposition::qualityPreserved(styleProof,doc,shorten(doc,3000,1500)),
        "existing legal gap preserved, actual main endpoint shortened");
    check(!SelectedStyleComposition::qualityPreserved(styleProof,doc,shorten(doc,2000,1500)),
        "unsafe interior gap expansion cannot accompany tail shorten");
    check(!SelectedStyleComposition::qualityPreserved(styleProof,doc,shorten(doc,3000,2000)),
        "no false shortening when main endpoint did not change");
    auto overlayDoc=doc;auto oc=overlayDoc.value("clips").toArray();oc.append(QJsonObject{
        {"id","overlay"},{"track","video"},{"videoLane","secondary"},{"startMs",2000},{"durationMs",2000}});
    overlayDoc["clips"]=oc;
    check(!SelectedStyleComposition::qualityPreserved(styleProof,overlayDoc,shorten(overlayDoc,2000,1500)),
        "secondary lane cannot confer primary coverage authority");
    for(const auto&role:QStringList{"voice","audio","subtitle"}){
        auto protectedDoc=doc;auto c=protectedDoc.value("clips").toArray();c.append(QJsonObject{
            {"id","private-tail"},{"track",role},{"startMs",5000},{"durationMs",800}});
        protectedDoc["clips"]=c;
        check(!SelectedStyleComposition::qualityPreserved(styleProof,protectedDoc,shorten(protectedDoc,3000,1500)),
            "actual shorter main cannot remove protected visible/audible tail");
    }
    check(SelectedStyleComposition::requested(QJsonObject{{"prompt","其他指令"},{"selectedStyleProof",QJsonObject{}}})&&
        SelectedStyleComposition::requested(QJsonObject{{"prompt","其他指令"},{"turnExecutionContract",QJsonObject{{"selectedStyleShorten",false}}}})&&
        !SelectedStyleComposition::requested(QJsonObject{{"prompt","其他指令"}}),
        "stale/malformed selected-style route marker cannot fall through to general provider");
    std::cerr<<"TURN_EXECUTION_CONTRACT "<<count<<"/"<<count<<"\n";
}
