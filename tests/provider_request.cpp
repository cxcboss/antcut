#include "providerrequest.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <iostream>
namespace {
QJsonObject unpack(const ProviderRequest::Result&r){
    require(bool(r),r.error);
    const auto raw=r.envelope.value("payloadJson").toString().toUtf8();
    require(QString::fromLatin1(QCryptographicHash::hash(raw,QCryptographicHash::Sha256).toHex())==r.envelope.value("sha256"),"envelope bytes not bound");
    return QJsonDocument::fromJson(raw).object();
}
QString serial(const QJsonObject&o){return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));}
}
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);int n=0;
    const auto check=[&](bool p,const char*why){require(p,why);++n;};
    try{
        QJsonObject doc{{"id","project-current"},{"revision",4},{"name","Visible project"},{"width",1920},{"height",1080},{"fps",30},
            {"folderPath","/private/SENTINEL_folder"},{"assets",QJsonArray{
                QJsonObject{{"id","a"},{"editRef","A1"},{"name","visible.mp4"},{"kind","video"},{"durationMs",6000},{"path","/private/SENTINEL_local/a.mp4"},
                    {"unknown",QJsonObject{{"text","SENTINEL_unknown"}}}},
                QJsonObject{{"id","b"},{"editRef","A2"},{"name","SENTINEL_unused.mp4"},{"kind","video"},{"durationMs",9000},{"path","local/SENTINEL_relative/b.mp4"}}}},
            {"clips",QJsonArray{
                QJsonObject{{"id","c1"},{"editRef","C1"},{"track","video"},{"assetId","a"},{"startMs",0},{"inMs",1000},{"durationMs",2000},{"volume",1}},
                QJsonObject{{"id","c2"},{"editRef","C2"},{"track","subtitle"},{"text","SENTINEL_unrelated_caption"},{"startMs",5000},{"durationMs",2000}},
                QJsonObject{{"id","c3"},{"editRef","C3"},{"track","subtitle"},{"text","Chosen caption"},{"startMs",0},{"durationMs",500}}
            }}};
        const auto range=QJsonArray{QJsonObject{{"startMs",1000},{"endMs",3000}}};
        const auto foreign=QJsonArray{QJsonObject{{"startMs",0},{"endMs",9000}}};
        const auto ref=[](QString aid,QJsonArray r,QString good,QString bad){
            return QJsonObject{{"assetId",aid},{"sourceRanges",r},{"audioReceipt","SENTINEL_receipt"},
                {"analysis",QJsonObject{{"segments",QJsonArray{
                    QJsonObject{{"startMs",1000},{"endMs",2000},{"sampleMs",1500},{"description",good},{"unknown",QJsonObject{{"text","SENTINEL_nested"}}}},
                    QJsonObject{{"startMs",6000},{"endMs",7000},{"sampleMs",6500},{"description",bad}}}},
                    {"audio",QJsonObject{{"speech",QJsonArray{QJsonObject{{"startMs",1000},{"endMs",1500},{"text","Allowed quoted speech"}}}},
                        {"reviewCandidates",QJsonArray{QJsonObject{{"text","SENTINEL_ASR_candidate"}}}}}}}}};
        };
        QJsonObject request{{"op","plan"},{"prompt","你认为应该怎样处理这件事？"},{"project",doc},{"history",QJsonArray{"SENTINEL_history"}},
            {"manualEdits",QJsonArray{"SENTINEL_edits"}},{"conversation",QJsonArray{"SENTINEL_chat"}},{"memories",QJsonArray{"SENTINEL_memory"}},
            {"library",QJsonObject{{"folders",QJsonArray{"SENTINEL_folders"}},{"projects",QJsonArray{"SENTINEL_other_project"}},
                {"sources",QJsonArray{"SENTINEL_sources"}},{"connections",QJsonArray{"SENTINEL_conn"}},
                {"stickers",QJsonArray{QJsonObject{{"id","builtin"},{"name","star"},{"editableText",true},{"path","/tmp/SENTINEL_stickers"}}}}}},
            {"managerResults",QJsonArray{"SENTINEL_manager"}},{"connection",QJsonObject{{"apiKey","SENTINEL_key"}}},
            {"analysis",QJsonArray{ref("a",range,"Allowed observed frame","SENTINEL_out_of_range"),ref("b",foreign,"SENTINEL_unused_content","SENTINEL_bad")}}};
        ProviderRequest::Context ctx{{},doc,QJsonObject{{"a",range}},false,false,false}; ctx.ownerProjectVerified=true;
        auto unverified=ctx;unverified.ownerProjectVerified=false;
        check(!ProviderRequest::project(request,unverified),"unverified owner project cannot project");
        auto p=unpack(ProviderRequest::project(request,ctx));
        check(!serial(p).contains("SENTINEL")&&!p.contains("analysis")&&!p.contains("library")&&!p.contains("history"),"unknown route must not offer private context");
        check(p.value("project").toObject().value("assets").isUndefined(),"unknown route exposes full assets");
        request["prompt"]="把第一段视频静音。";ctx.currentBinding=true;
        p=unpack(ProviderRequest::project(request,ctx));
        check(!serial(p).contains("SENTINEL")&&p.value("project").toObject().value("clips").toArray().size()==3&&
            p.value("project").toObject().value("assets").toArray().size()==1,"scoped timeline needs topology without unrelated contents");
        check(p.value("project").toObject().value("clips").toArray().first().toObject().value("volume")==1,"scoped volume field lost");
        request["prompt"]="把第一行字幕改成“新的”。";
        p=unpack(ProviderRequest::project(request,ctx));
        check(serial(p).contains("Chosen caption")&&!serial(p).contains("SENTINEL_unrelated_caption"),"only target caption text");
        request["prompt"]="当前素材文件名和编码是什么？";ctx.currentBinding=false;
        p=unpack(ProviderRequest::project(request,ctx));
        check(p.value("project").toObject().value("assets").toArray().size()==2&&!serial(p).contains("SENTINEL_local")&&
            serial(p).contains("visible.mp4"),"explicit names use display names without paths");
        request["prompt"]="打算稍后处理片段，当下仅核查第一段从哪里开始。";
        p=unpack(ProviderRequest::project(request,ctx));
        check(p.value("project").toObject().value("clips").toArray().size()==3&&!p.contains("analysis")&&!serial(p).contains("SENTINEL"),
            "current source-independent starting point query needs numeric timeline, not source bytes");
        request["prompt"]="以后考虑修改工程名称，当前核查第一段的入点。";
        p=unpack(ProviderRequest::project(request,ctx));
        check(!p.value("project").toObject().contains("name")&&!p.contains("analysis"),"deferred project name not current disclosure");
        request["prompt"]="按照选定风格剪辑视频。";ctx.sealedCreative=true;ctx.sourceAuthorized=true;
        request["creativeAuthority"]=true;request["sourceStudy"]=true;
        request["style"]=QJsonObject{{"name","Chosen style"},{"pace","Chosen pace"},{"writing","User selected style"},{"referenceAudio","/tmp/SENTINEL_reference"}};
        p=unpack(ProviderRequest::project(request,ctx));
        check(p.value("analysis").toArray().size()==1&&serial(p).contains("Allowed observed frame")&&!serial(p).contains("SENTINEL_unused_content")&&
            !serial(p).contains("SENTINEL_out_of_range")&&!serial(p).contains("SENTINEL_ASR_candidate"),"only current authorized source interval");
        check(serial(p).contains("Chosen pace")&&!serial(p).contains("User selected style")&&!serial(p).contains("SENTINEL_reference"),"selected style bounded projection");
        ctx.authorizedRanges["b"]=foreign;
        request["prompt"]="按照选定风格剪辑视频，字幕写成“素材库”。";
        p=unpack(ProviderRequest::project(request,ctx));
        check(p.value("analysis").toArray().size()==1&&!serial(p).contains("SENTINEL_unused_content"),"quoted library word not authority for unplaced source");
        request["prompt"]="从素材库选材并剪辑视频。";
        p=unpack(ProviderRequest::project(request,ctx));
        check(p.value("analysis").toArray().size()==2,"explicit current library source lost");
        ctx.authorizedRanges.remove("b");
        auto libs=request["library"].toObject();libs["audio"]=QJsonArray{
            QJsonObject{{"id","music"},{"kind","music"},{"title","Builtin music"}},
            QJsonObject{{"id","sound"},{"kind","effect"},{"title","Builtin sound"}}};
        libs["transitions"]=QJsonArray{QJsonObject{{"id","crossfade"},{"name","Crossfade"}}};request["library"]=libs;
        request["prompt"]="剪辑视频，不要配乐，不要转场。";
        p=unpack(ProviderRequest::project(request,ctx));
        check(!p.value("library").toObject().contains("audio")&&!p.value("library").toObject().contains("transitions")&&!p.value("library").toObject().contains("stickers"),"whole production does not upload irrelevant builtin catalog");
        request["prompt"]="剪辑视频，添加音效。";
        p=unpack(ProviderRequest::project(request,ctx));
        check(p.value("library").toObject().value("audio").toArray().size()==1&&serial(p).contains("Builtin sound")&&!serial(p).contains("Builtin music"),"operation-only sound catalog");
        auto voiceLibrary=request["library"].toObject();voiceLibrary["voices"]=QJsonArray{
            QJsonObject{{"id","builtin-voice"},{"name","Default voice"},{"backend","local"}},
            QJsonObject{{"id","learned:opaque"},{"name","PRIVATE_LEARNED_PROFILE"},{"backend","learned"}}};request["library"]=voiceLibrary;
        request["prompt"]="剪辑视频，生成旁白。";p=unpack(ProviderRequest::project(request,ctx));
        check(p.value("library").toObject().value("voices").toArray().size()==1&&!serial(p).contains("PRIVATE_LEARNED_PROFILE"),"unselected learned voice hidden");
        request["creativeStudyOnly"]=true;
        request["readEvidence"]=QJsonObject{{"version",1},{"turnId","turn"},{"modes",QJsonObject{{"strict",true},{"speech",true}}},
            {"observations",QJsonArray{QJsonObject{{"id","O1"},{"source","A1"},{"modality","speech_transcript"},{"literal","Allowed quote"},{"startMs",1000},{"endMs",1200},
                {"assetId","SENTINEL_asset"},{"signature","SENTINEL_sig"}}}}};
        p=unpack(ProviderRequest::project(request,ctx));
        check(p.value("readEvidence").isObject()&&!p.contains("analysis")&&!p.contains("library")&&!serial(p).contains("SENTINEL")&&
            !p.value("project").toObject().contains("clips"),"read evidence projection only");
        request.remove("readEvidence");request.remove("creativeAuthority");request.remove("creativeStudyOnly");ctx.sealedCreative=false;ctx.sourceAuthorized=false;
        request["prompt"]="加一个贴纸。";
        p=unpack(ProviderRequest::project(request,ctx));
        check(p.value("library").toObject().value("stickers").toArray().size()==1&&!serial(p).contains("SENTINEL_stickers")&&
            !p.value("library").toObject().contains("folders"),"only operation catalog");
        request["prompt"]="给开头加一张可编辑的便签贴纸，写线索藏在哪。";
        p=unpack(ProviderRequest::project(request,ctx));
        check(p.value("library").toObject().value("stickers").toArray().size()==1&&!p.value("library").toObject().contains("audio"),
            "current explicit position component catalog missing");
        for(const auto &negative:QStringList{"不要给开头加贴纸。","之后给开头加贴纸。","怎么给开头加贴纸？","字幕写成“给开头加贴纸”。"}){
            request["prompt"]=negative;p=unpack(ProviderRequest::project(request,ctx));
            check(!p.value("library").toObject().contains("stickers"),"negative/future/question/quoted component catalog disclosure");
        }
        request["prompt"]="加一个贴纸。";
        request["executionMode"]="verify";request["verifiedSteps"]=QJsonArray{QJsonObject{{"index",1},{"result","saved"},{"command",QJsonObject{{"type","volume"},{"clipId","c1"},{"volume",0},{"path","/tmp/SENTINEL_step"}}}}};
        p=unpack(ProviderRequest::project(request,ctx));
        check(p.value("verifiedSteps").toArray().size()==1&&!serial(p).contains("SENTINEL_step"),"verify keeps bounded actual result only");
        request.remove("executionMode");request.remove("verifiedSteps");request["prompt"]="请根据附件文稿添加字幕。";
        QJsonObject attached{{"kind","text"},{"path","/tmp/SENTINEL_attachment"},{"content","Authorized current attachment"}};
        request["attachments"]=QJsonArray{attached,QJsonObject{{"kind","text"},{"path","/tmp/unlinked.txt"},{"content","SENTINEL_unlinked"}}};
        ctx.job["attachments"]=QJsonArray{attached};
        p=unpack(ProviderRequest::project(request,ctx));
        check(serial(p).contains("Authorized current attachment")&&!serial(p).contains("SENTINEL_attachment")&&!serial(p).contains("SENTINEL_unlinked"),"attachment scope and no path");
        request["prompt"]="检查 api_key: my-test-private-secret";
        check(!ProviderRequest::project(request,ctx),"credential text must not reach provider");
        for(const auto &literal:QStringList{"/tmp","/Users/synthetic/video.mov","relative/private-folder","相对目录 relative/private/file",
            "C:\\synthetic\\private.mp4","文件路径/var/private/file","file:///tmp/fixture","password=synthetic-secret","password=abc","api_key=a"}){
            request["prompt"]="字幕写成“"+literal+"”。";
            check(!ProviderRequest::project(request,ctx),"literal owner path/credential must fail closed");
        }
        check(!ProviderRequest::fields(QJsonObject{{"text","relative/private-folder"}},{"text"}).contains("text"),"nested path-like string removed");
        request["prompt"]="未知内容。";request["typedIntentContract"]=QJsonObject{{"version",1},{"mode","propose"},{"ownerRouteMode","clarify_only"},
            {"binding",QJsonObject{{"project_id","project-current"},{"revision",4},{"turn_id","turn"}}},{"operations",QJsonArray{}},
            {"responseContract","commands empty; kind query or clarify only; clarification null or string."}};
        p=unpack(ProviderRequest::project(request,ctx));
        check(p.value("typedIntentContract").isObject()&&!p.value("project").toObject().contains("clips"),"unbound clarify has schema only");
        auto typed=request.value("typedIntentContract").toObject();typed["unknown"]=QJsonObject{{"text","SENTINEL_unknown_contract"}};request["typedIntentContract"]=typed;
        check(!ProviderRequest::project(request,ctx),"unprojectable typed contract must fail closed");
        request.remove("typedIntentContract");request["prompt"]="是的，确认当前样片。";
        ctx.job=QJsonObject{{"id","current-round"},{"projectId","project-current"},{"prompt",request["prompt"]}};
        const auto row=ScopeEvidence::referenceRow(doc,"c3");
        QJsonObject receipt{{"version",1},{"jobId","current-round"},{"projectId","project-current"},
            {"promptHash",ScopeEvidence::promptHash(request["prompt"].toString())},{"revision",doc["revision"]},
            {"snapshotHash",ScopeEvidence::snapshotHash(doc)},{"rows",QJsonObject{{"c3",ScopeEvidence::snapshotHash(row)}}},
            {"roles",QJsonObject{{"c3",QJsonArray{"subtitle_style"}}}}};
        ctx.job["providerReviewScope"]=receipt;request["reviewRevision"]=QJsonObject{{"instruction","增大当前字幕字号"},{"originalIntent","SENTINEL_previous_owner"}};
        p=unpack(ProviderRequest::project(request,ctx));const auto receiptIds=ProviderRequest::reviewReceiptTargets(receipt,ctx.job,doc);
        check(receiptIds==QSet<QString>{"c3"}&&p.value("project").toObject().value("clips").toArray().size()==1&&
            serial(p).contains("Chosen caption")&&!serial(p).contains("SENTINEL")&&p["reviewRevision"].toObject()["originalIntent"]==request["prompt"],
            "current receipt repair-only row and no old intent");
        auto stale=doc;stale["revision"]=99;auto staleCtx=ctx;staleCtx.document=stale;
        check(!ProviderRequest::project(request,staleCtx),"stale review receipt cannot project");
        const auto repair=QJsonObject{{"type","subtitle"},{"clipId","c3"},{"fontSize",46}};
        check(ProviderRequest::confirmationRepairCommand(repair,doc,receiptIds,receipt),"existing verified caption style repair");
        auto wrong=repair;wrong["clipId"]="c2";check(!ProviderRequest::confirmationRepairCommand(wrong,doc,receiptIds,receipt),"out-of-receipt target rejected");
        auto textWrite=repair;textWrite["text"]="not owner-confirmed";check(!ProviderRequest::confirmationRepairCommand(textWrite,doc,receiptIds,receipt),"receipt does not authorize new text");
        check(!ProviderRequest::confirmationRepairCommand(QJsonObject{{"type","volume"},{"clipId","c3"},{"volume",0}},doc,receiptIds,receipt),"receipt does not broaden operation role");
        // Only explicit current-project bin lookup + placement gets this
        // same-kind inventory projection. Offline rows carry no evidence.
        QTemporaryDir bin;require(bin.isValid(),"synthetic bin");
        QFile live(bin.filePath("present.mp4"));require(live.open(QIODevice::WriteOnly)&&live.write("synthetic fixture")==17,"synthetic bin file");live.close();
        auto binDoc=doc;binDoc["clips"]=QJsonArray{};
        binDoc["assets"]=QJsonArray{
            QJsonObject{{"id","a"},{"kind","video"},{"editRef","A1"},{"durationMs",6000},{"path",live.fileName()},{"name","SENTINEL_available"},
                {"inTimeline",false},{"sourceAvailable",true}},
            QJsonObject{{"id","b"},{"kind","video"},{"editRef","A2"},{"durationMs",9000},{"path",bin.filePath("missing.mp4")},
                {"name","SENTINEL_missing"},{"inTimeline",false},{"sourceAvailable",false}},
            QJsonObject{{"id","audio"},{"kind","audio"},{"editRef","A3"},{"durationMs",9000},{"path",live.fileName()},{"name","SENTINEL_audio"}}};
        QJsonObject binReq{{"prompt","从素材库找出可用视频，选一个镜头放到时间线"},{"project",binDoc},
            {"analysis",QJsonArray{ref("a",range,"Available observation","SENTINEL_out_range"),
                ref("b",foreign,"SENTINEL_missing_observation","SENTINEL_missing_extra"),ref("audio",foreign,"SENTINEL_audio_observation","SENTINEL_audio_extra")}}};
        ProviderRequest::Context binCtx{{},binDoc,{{"a",range},{"b",foreign},{"audio",foreign}},false,false,true}; binCtx.ownerProjectVerified=true;
        const auto binPayload=unpack(ProviderRequest::project(binReq,binCtx));
        const auto inventory=binPayload.value("project").toObject().value("assets").toArray();
        check(ProviderRequest::explicitLibrarySelection(binReq["prompt"].toString())&&inventory.size()==2&&
            inventory.at(0).toObject()["sourceAvailable"]==true&&inventory.at(1).toObject()["sourceAvailable"]==false&&
            binPayload["analysis"].toArray().size()==1&&serial(binPayload).contains("Available observation")&&!serial(binPayload).contains("SENTINEL"),
            "explicit current bin opaque availability and actual accessible video only");
        check(ProviderRequest::explicitLibrarySelection("从本工程素材库挑一个镜头放进当前时间线。"),"single current library selection");
        for(const auto &denied:QStringList{"之后从素材库找出可用视频，选一个镜头放到时间线。","如果我确认，从素材库找出可用视频，选一个镜头放到时间线。",
            "不要从素材库找出可用视频，选一个镜头放到时间线。","字幕写成“从素材库找出可用视频，选一个镜头放到时间线”。",
            "从其他工程素材库找出可用视频，选一个镜头放到时间线。","从素材库找出可用视频，怎么选一个镜头放到时间线？"}){
            check(!ProviderRequest::explicitLibrarySelection(denied),"deferred/conditional/negative/quoted/foreign/question bin authority");
        }
        // Isolated legacy rebuild proof is an outbound-only native receipt.
        // Only this current owner, origin snapshot and actual imported file
        // identities license observation of the current scratch.
        const QString recut="清空当前时间线，用全部原片重新剪成一部短片，不导出。";
        auto origin=binDoc;origin["id"]="recut-project";origin["revision"]=7;
        origin["clips"]=QJsonArray{QJsonObject{{"id","old-caption"},{"track","subtitle"},{"text","SENTINEL_old_caption"},
            {"startMs",0},{"durationMs",500}}};
        origin["markers"]=QJsonArray{QJsonObject{{"id","old-marker"},{"name","SENTINEL_old_marker"},{"atMs",0}}};
        auto scratch=without(origin,{"markers","workRange","exportSegments"});
        scratch["id"]="recut-job";scratch["revision"]=0;scratch["internalTimelineDraft"]=true;scratch["clips"]=QJsonArray{};
        QJsonObject rebuildJob{{"id","recut-job"},{"projectId","recut-job"},{"scope","recut-project"},{"messageId","recut-turn"},
            {"prompt",recut},{"timelineRebuild",true},{"timelineRebuildTarget","recut-project"},{"timelineRebuildBaseRevision",7},{"sourceStudy",true}};
        ProviderRebuild::Inputs rebuildInputs{origin,{{"id","recut-turn"},{"role","user"},{"text",recut}},
            {{"id","recut-project"},{"revision",7}},{}};
        const auto proof=ProviderRebuild::freeze(rebuildJob,scratch,rebuildInputs,true);
        check(!proof.isEmpty()&&ProviderRebuild::ownerPurpose(recut),"native current isolated recut receipt");
        check(ProviderRebuild::ownerPurpose("清空现有时间线并用全部原片重新剪一部短片。"),"direct conjunctive current recut");
        for(const auto &denied:QStringList{"明天清空现有时间线，用全部原片重新剪成一部短片。","如果我确认，清空当前时间线，用全部原片重新剪成一部短片。",
            "不要清空当前时间线，用全部原片重新剪成一部短片。","清空其他项目时间线，用全部原片重新剪成一部短片。",
            "字幕写成“清空当前时间线，用全部原片重新剪成一部短片”。","清空当前时间线，用全部原片重新剪成一部短片，不要分析原片。",
            "怎么清空当前时间线，用全部原片重新剪成一部短片？"}){
            check(!ProviderRebuild::ownerPurpose(denied),"deferred/conditional/hold/quote/cross-project/query recut denied");
        }
        check(ProviderRebuild::freeze(rebuildJob,scratch,rebuildInputs,false).isEmpty(),"missing native creation admission");
        rebuildJob["providerRebuildScope"]=proof;
        const auto source=proof.value("sources").toObject().value("a").toObject();
        const auto actualRanges=source.value("ranges").toArray();
        QFile fp(live.fileName());require(fp.open(QIODevice::ReadOnly),"synthetic source identity");
        const auto sourceDigest=QString::fromLatin1(QCryptographicHash::hash(fp.readAll(),QCryptographicHash::Sha256).toHex());
        fp.close();
        const auto observedRow=ref("a",actualRanges,"Actual current source observation","OUT_OF_SCOPE");
        auto actualRecord=QJsonObject{{"assetId","a"},{"sourceRanges",actualRanges},{"path",live.fileName()},
            {"signature",source.value("signature")},{"contentId",sourceDigest},{"ref",sourceDigest+"/"+QString(64,'b')}};
        rebuildJob["analysis"]=QJsonArray{actualRecord};
        QJsonObject rebuildReq{{"prompt",recut},{"project",scratch},{"timelineRebuild",true},{"sourceStudy",true},
            {"analysis",QJsonArray{observedRow,ref("b",foreign,"SENTINEL_offline_observation","SENTINEL_out"),ref("peer",foreign,"SENTINEL_peer","SENTINEL_out")}},
            {"history",QJsonArray{"SENTINEL_history"}},{"conversation",QJsonArray{"SENTINEL_conversation"}},
            {"library",QJsonObject{{"projects",QJsonArray{"SENTINEL_peer_project"}}}}};
        ProviderRequest::Context rebuildCtx{rebuildJob,scratch,{{"a",actualRanges}},false,false,true,rebuildInputs}; rebuildCtx.ownerProjectVerified=true;
        const auto recutPayload=unpack(ProviderRequest::project(rebuildReq,rebuildCtx));
        const auto recutProject=recutPayload.value("project").toObject();
        check(recutPayload.value("timelineRebuild").toBool()&&recutPayload.value("sourceStudy").toBool()&&
            recutProject.value("clips").toArray().isEmpty()&&recutProject.value("assets").toArray().size()==2&&
            recutPayload.value("analysis").toArray().size()==1&&serial(recutPayload).contains("Actual current source observation")&&
            !serial(recutPayload).contains("SENTINEL")&&!serial(recutPayload).contains(live.fileName())&&!serial(recutPayload).contains(sourceDigest),
            "isolated current imported source metadata+actual evidence, no original chat/paths/peer");
        auto oldCtx=rebuildCtx;oldCtx.rebuild.original["revision"]=8;
        check(!ProviderRequest::project(rebuildReq,oldCtx),"stale original revision denied");
        oldCtx=rebuildCtx;oldCtx.rebuild.owner["text"]="SENTINEL_changed_owner";
        check(!ProviderRequest::project(rebuildReq,oldCtx),"changed current owner denied");
        oldCtx=rebuildCtx;oldCtx.rebuild.scratchHead=QJsonObject{{"id","recut-job"}};
        check(!ProviderRequest::project(rebuildReq,oldCtx),"public/nonisolated draft denied");
        oldCtx=rebuildCtx;oldCtx.job["scope"]="other-project";
        check(!ProviderRequest::project(rebuildReq,oldCtx),"cross-project scope denied");
        auto forgedScratch=scratch;auto addedAssets=forgedScratch["assets"].toArray();
        auto peer=addedAssets.first().toObject();peer["id"]="peer-imported";addedAssets.append(peer);forgedScratch["assets"]=addedAssets;
        oldCtx=rebuildCtx;oldCtx.document=forgedScratch;
        auto forgedReq=rebuildReq;forgedReq["project"]=forgedScratch;
        check(!ProviderRequest::project(forgedReq,oldCtx),"foreign imported scratch asset denied");
        oldCtx=rebuildCtx;oldCtx.job["analysis"]=QJsonArray{};
        check(!ProviderRequest::project(rebuildReq,oldCtx),"initial selection requires actual current receipt-backed source observation");
        auto wrongRecord=actualRecord;wrongRecord["sourceRanges"]=QJsonArray{QJsonObject{{"startMs",0},{"endMs",900000}}};
        check(!ProviderRebuild::record(proof,wrongRecord),"outside recut source range denied");
        wrongRecord=actualRecord;wrongRecord["ref"]="not-bound";
        check(!ProviderRebuild::record(proof,wrongRecord),"unbound analysis reference denied");
        auto exactDoc=binDoc;auto exactAssets=exactDoc["assets"].toArray();auto exactAsset=exactAssets.first().toObject();
        exactAsset["contentSignature"]=analysisFileSignature(live.fileName());exactAssets.replace(0,exactAsset);exactDoc["assets"]=exactAssets;
        exactDoc["clips"]=QJsonArray{QJsonObject{{"id","exact-c1"},{"track","video"},{"assetId","a"},{"startMs",0},{"inMs",0},
            {"durationMs",3000},{"sourceDurationMs",3000},{"speed",1}},QJsonObject{{"id","exact-c2"},{"track","video"},{"assetId","b"},{"startMs",3000},
            {"inMs",0},{"durationMs",3000},{"sourceDurationMs",3000},{"speed",1}}};
        const QString exactPrompt="把第1段视频开头剪掉1秒";
        auto exactBinding=ScopeEvidence::bind(exactDoc["id"].toString(),"exact-turn",exactPrompt,exactDoc);
        exactBinding["exactLegacyPlan"]=LegacyScoped::compile(exactDoc,exactPrompt);
        check(LegacyScoped::beforeMatches(exactBinding,exactDoc,exactPrompt),"native exact fixture");
        QJsonObject exactReq{{"prompt",exactPrompt},{"project",exactDoc},{"analysis",QJsonArray{observedRow}}};
        ProviderRequest::Context exactCtx{{{"scopeAtSend",exactBinding}},exactDoc,{{"a",actualRanges}},false,true,true}; exactCtx.ownerProjectVerified=true;
        const auto exactPayload=unpack(ProviderRequest::project(exactReq,exactCtx));
        check(exactPayload.value("project").toObject().value("clips").toArray().size()==1&&
            exactPayload.value("project").toObject().value("assets").toArray().size()==1&&!exactPayload.contains("analysis")&&
            !serial(exactPayload).contains("SENTINEL"),"actual exact native target projects only opaque geometry without source contents");
        QFile musicFile(bin.filePath("chosen-bed.wav"));require(musicFile.open(QIODevice::WriteOnly)&&musicFile.write("synthetic music")==15,"synthetic music identity");musicFile.close();
        auto musicDoc=exactDoc;auto musicAssets=musicDoc["assets"].toArray();musicAssets.removeAt(2);
        QJsonObject musicRow{{"id","music-fixture"},{"editRef","A3"},{"kind","audio"},{"name","chosen-bed.wav"},
            {"path",musicFile.fileName()},{"durationMs",14000},{"imported",true},{"hasAudio",true},{"inTimeline",false}};
        musicAssets.append(musicRow);musicDoc["assets"]=musicAssets;
        const QString musicPrompt="把已有素材剪成一条12秒产品介绍，保留原声音量不变。把素材库里唯一已导入的音频素材用作背景配乐，0秒开始持续12秒，配乐音量25%。不要导出。";
        const auto nativeMusic=MusicPlacement::authority(musicPrompt,musicDoc);
        check(nativeMusic.value("state")=="known","native imported music fixture");
        auto musicReq=QJsonObject{{"prompt",musicPrompt},{"project",musicDoc},{"analysis",QJsonArray{observedRow}},
            {"library",QJsonObject{{"audio",QJsonArray{QJsonObject{{"id","other-music"},{"kind","music"},{"title","SENTINEL_library_music"}}}}}}};
        ProviderRequest::Context musicCtx{{},musicDoc,{{"a",actualRanges}},false,false,true}; musicCtx.ownerProjectVerified=true;
        auto musicPayload=unpack(ProviderRequest::project(musicReq,musicCtx));QJsonObject selectedMusic;
        for(auto v:musicPayload.value("project").toObject().value("assets").toArray())if(v.toObject().value("id")=="music-fixture")selectedMusic=v.toObject();
        check(!selectedMusic.isEmpty()&&selectedMusic.value("kind")=="audio"&&selectedMusic.value("durationMs")==14000&&
            selectedMusic.value("sourceAvailable")==true&&!selectedMusic.contains("name")&&!selectedMusic.contains("path")&&
            !serial(musicPayload).contains("SENTINEL_library_music"),"known unique current audio gets opaque metadata only");
        musicReq["prompt"]="把已有素材剪成一条12秒产品介绍。将素材库里的chosen-bed.wav用作背景配乐，0秒开始持续12秒，配乐音量25%。";
        musicPayload=unpack(ProviderRequest::project(musicReq,musicCtx));selectedMusic={};
        for(auto v:musicPayload.value("project").toObject().value("assets").toArray())if(v.toObject().value("id")=="music-fixture")selectedMusic=v.toObject();
        check(selectedMusic.value("name")=="chosen-bed.wav"&&!selectedMusic.contains("path"),"explicit named current music safe basename");
        auto ambiguousMusic=musicDoc;auto more=musicAssets;auto otherMusic=musicRow;otherMusic["id"]="music-unused";otherMusic["name"]="SENTINEL_unused_music";more.append(otherMusic);ambiguousMusic["assets"]=more;
        musicReq["prompt"]=musicPrompt;musicReq["project"]=ambiguousMusic;musicCtx.document=ambiguousMusic;
        musicReq["analysis"]=QJsonArray{observedRow,ref("music-fixture",actualRanges,"UNREQUESTED_MUSIC_AUDIO","OUT_OF_RANGE"),ref("music-unused",actualRanges,"UNREQUESTED_OTHER_AUDIO","OUT_OF_RANGE")};
        musicCtx.authorizedRanges["music-fixture"]=actualRanges;musicCtx.authorizedRanges["music-unused"]=actualRanges;
        const auto unclear=unpack(ProviderRequest::project(musicReq,musicCtx));
        check(!serial(unclear).contains("music-fixture")&&!serial(unclear).contains("music-unused")&&!serial(unclear).contains("UNREQUESTED_MUSIC_AUDIO")&&
            !serial(unclear).contains("UNREQUESTED_OTHER_AUDIO"),"ambiguous imported audio metadata and observations not sent");
        check(ProviderRequest::currentImportedMusicDirective("明天将素材库里的chosen-bed.wav用作背景配乐，0秒开始持续12秒，配乐音量25%。",musicRow).isEmpty()&&
            ProviderRequest::currentImportedMusicDirective("字幕写成“将素材库里的chosen-bed.wav用作背景配乐”。",musicRow).isEmpty(),
            "future or quoted audio choice never opens metadata scope");
        using WholeSource=ProviderWholeScope::Source;
        for(const auto &p:QStringList{
            "剪一条1.4秒的活动纪念，整体节奏轻快。不要导出。",
            "把目前这些素材剪成一支自然清爽的活动记录，突出人物行动。",
            "用本工程现有素材制作一版介绍作品，开头用自然光镜头。",
            "从本项目素材库筛选适合开场的画面，剪成一条轻快的回顾。",
            "从当前素材库挑选合适的镜头，放到当前时间线。"}){
            check(ProviderWholeScope::purpose(p).valid(),"complete current creative goal/selection");
        }
        check(ProviderWholeScope::purpose("剪一条1.4秒的活动纪念。").source==WholeSource::Implicit&&
            ProviderWholeScope::purpose("把这些原片剪成一支记录作品。").source==WholeSource::CurrentImported&&
            ProviderWholeScope::purpose("剪一支纪念短片，只用当前时间线。").source==WholeSource::CurrentTimeline,
            "scope distinguishes implicit/current imported/explicit timeline");
        for(const auto &p:QStringList{
            "明天把这些素材剪成一支纪念作品。","如果我同意，把这些素材剪成一支纪念作品。",
            "如何用素材剪成一支纪念作品？","只看看，暂时不修改。","不要把这些素材剪成一支纪念作品。",
            "字幕写成“把这些素材剪成一支纪念作品”。","把其他项目的素材剪成一支纪念作品。",
            "剪一条纪念作品，但不要打开原片。","剪一条纪念作品，把第二段静音。",
            "把这些素材剪成一支纪念作品，只用当前时间线。","用素材做一个表格。","剪一段30秒。",
            "剪一段音频。","从素材库挑选好看的镜头。","我觉得接下来怎么处理比较好？"}){
            check(!ProviderWholeScope::purpose(p).valid(),"unknown/noncurrent/nonvisual/conflicting/focused cannot open whole scope");
        }
        for(const auto &p:QStringList{"把其他项目素材剪成一条活动纪念。","从另一个工程的素材库选择镜头。","查看非当前草稿里的原片。","跨项目选择视频。"}){
            check(ProviderWholeScope::foreignActiveSource(p),"active foreign source locator denied at shared boundary");
            auto foreignReq=QJsonObject{{"prompt",p},{"project",doc},{"analysis",QJsonArray{observedRow}}};
            check(!ProviderRequest::project(foreignReq,{{},doc,{{"a",actualRanges}},false,false,true,{},{},{},true}),"foreign scope cannot fall back to current cache");
        }
        check(!ProviderWholeScope::foreignActiveSource("当前第二段原片的画面是什么？")&&
            !ProviderWholeScope::foreignActiveSource("字幕写成“把其他项目素材剪成一条活动纪念”。")&&
            !ProviderWholeScope::foreignActiveSource("明天再用其他项目素材。")&&
            !ProviderWholeScope::foreignActiveSource("不要用其他项目的素材。")&&
            ProviderWholeScope::purpose("把这些素材剪成一支记录作品。不要用其他项目的素材。").source==WholeSource::CurrentImported,
            "current read, quote, deferred and protective foreign mentions don't assert a foreign source");
        Store wholeDb(bin.filePath("whole-proof-store"));
        auto wholeDoc=exactDoc;wholeDoc["id"]="whole-project";wholeDoc["revision"]=4;
        wholeDoc["clips"]=QJsonArray{QJsonObject{{"id","whole-row"},{"track","video"},{"assetId","a"},{"startMs",0},{"inMs",1000},
            {"durationMs",1000},{"sourceDurationMs",1000},{"speed",1}}};
        wholeDoc["markers"]=QJsonArray{QJsonObject{{"id","marker"},{"name","SENTINEL_whole_marker"},{"atMs",0}}};
        wholeDb.saveDocument(wholeDoc);
        const QString wholePrompt="剪一条1.4秒的活动纪念，整体节奏轻快。不要导出。";
        QJsonObject wholeOwner{{"id","whole-turn"},{"role","user"},{"text",wholePrompt}};
        const auto wholeProof=ProviderWholeScope::freeze(wholeDb,"whole-project",wholeOwner,wholeDoc);
        wholeOwner["providerWholeScopeAtSend"]=wholeProof;wholeDb.put("chat/whole-project","whole-turn",wholeOwner);
        QJsonObject wholeJob{{"id","whole-job"},{"scope","whole-project"},{"projectId","whole-project"},{"messageId","whole-turn"},
            {"prompt",wholePrompt},{"providerWholeScopeAtSend",wholeProof}};
        const QJsonArray partial{QJsonObject{{"startMs",1000},{"endMs",2000}}};
        check(!ProviderWholeScope::current(wholeDb,wholeJob,wholeDoc).isEmpty()&&
            ProviderWholeScope::nativeRequired(wholeProof,wholeJob,wholeDoc)==QJsonObject{{"a",partial}},
            "current actual native range limited to placed subsection");
        auto wholeRecord=actualRecord;wholeRecord["sourceRanges"]=partial;wholeJob["analysis"]=QJsonArray{wholeRecord};
        QJsonObject wholeReq{{"prompt",wholePrompt},{"project",wholeDoc},{"analysis",QJsonArray{ref("a",partial,"ACTUAL_PARTIAL","OUT_OF_SCOPE")}}};
        ProviderRequest::Context wholeCtx{wholeJob,wholeDoc,{{"a",partial}},false,false,true,{}, {},wholeProof}; wholeCtx.ownerProjectVerified=true;
        const auto wholePayload=unpack(ProviderRequest::project(wholeReq,wholeCtx));
        check(wholePayload.value("project").toObject().value("assets").toArray().size()==1&&
            wholePayload.value("analysis").toArray().size()==1&&!serial(wholePayload).contains("SENTINEL")&&
            !serial(wholePayload).contains("OUT_OF_SCOPE"),"actual partial source only, no filename/marker/extra ranges");
        auto forgedWhole=wholeCtx;forgedWhole.wholeScope["revision"]=999;
        check(!ProviderRequest::project(wholeReq,forgedWhole),"forged private whole receipt denied");
        auto ownAfter=wholeDoc;auto rows=ownAfter["clips"].toArray();auto ownRow=rows.first().toObject();ownRow["durationMs"]=800;
        ownRow["sourceDurationMs"]=800;rows[0]=ownRow;ownAfter["clips"]=rows;ownAfter["revision"]=5;
        const auto wholeDelta=Edit::diff(wholeDoc,ownAfter);check(!wholeDelta.isEmpty(),"own native proof fixture has actual delta");
        wholeDb.saveDocument(ownAfter);wholeDb.record("whole-project","AI","fixture own","whole-job",wholeDelta);
        wholeJob["savedTimelineEdit"]=true;
        check(!ProviderWholeScope::current(wholeDb,wholeJob,ownAfter).isEmpty(),"exact durable own-round reverse proof");
        auto foreignAfter=ownAfter;foreignAfter["revision"]=6;foreignAfter["name"]="foreign-change";
        wholeDb.saveDocument(foreignAfter);wholeDb.record("whole-project","user","manual","another-round",Edit::diff(ownAfter,foreignAfter));
        check(ProviderWholeScope::current(wholeDb,wholeJob,foreignAfter).isEmpty(),"foreign edit after same round invalidates scope");
        QFile changedSource(live.fileName());require(changedSource.open(QIODevice::Append)&&changedSource.write("x")==1,"synthetic source drift");changedSource.close();
        check(!ProviderRequest::project(rebuildReq,rebuildCtx),"actual source signature change revokes old receipt");
        // Independent direction-only editor projection. Synthetic observation
        // records exercise the serializer; this is not native media quality.
        QTemporaryDir directionScratch;require(directionScratch.isValid(),"direction fixture folder");
        QFile targetFile(directionScratch.filePath("target.dat"));
        require(targetFile.open(QIODevice::WriteOnly)&&targetFile.write("target media fixture")==20,"target fixture");targetFile.close();
        QFile peerFile(directionScratch.filePath("peer.dat"));
        require(peerFile.open(QIODevice::WriteOnly)&&peerFile.write("peer media fixture")==18,"peer fixture");peerFile.close();
        const QJsonArray targetRange{QJsonObject{{"startMs",100},{"endMs",2000}}};
        const QJsonObject directionDoc{{"id","directional-project"},{"revision",7},{"fps",25},
            {"assets",QJsonArray{
                QJsonObject{{"id","direction-source"},{"editRef","A1"},{"kind","video"},{"imported",true},{"path",targetFile.fileName()},
                    {"durationMs",2400},{"width",192},{"height",108}},
                QJsonObject{{"id","other-source"},{"editRef","A2"},{"kind","video"},{"imported",true},{"path",peerFile.fileName()},
                    {"durationMs",2400},{"width",108},{"height",192},{"hasAudio",true}}}},
            {"clips",QJsonArray{
                QJsonObject{{"id","direction-row"},{"editRef","C1"},{"assetId","direction-source"},{"track","video"},{"inMs",100},
                    {"startMs",0},{"durationMs",1900},{"sourceDurationMs",1900},{"volume",0.8}},
                QJsonObject{{"id","other-row"},{"editRef","C2"},{"assetId","other-source"},{"track","video"},{"inMs",0},
                    {"startMs",2400},{"durationMs",2400},{"volume",0.7}},
                QJsonObject{{"id","existing-caption"},{"track","subtitle"},{"text","unrelated fixture caption"},{"startMs",0},{"durationMs",500}}}}};
        const QString directionPrompt="第一段太长了，节奏快一点";
        const auto directionTurn=TurnExecutionContract::freeze(directionPrompt,directionDoc,"direction-turn");
        const auto directionBinding=ScopeEvidence::bind("directional-project","direction-turn",directionPrompt,directionDoc);
        const auto directionCert=SourceScope::freezeFinite(directionTurn,directionPrompt,directionDoc,directionBinding,{});
        check(SourceScope::finiteDirectional(directionCert,directionTurn)&&directionCert.value("rowId")=="direction-row"&&
            directionCert.value("ranges").toObject()==QJsonObject{{"direction-source",targetRange}},"direction current target and range");
        const QJsonObject directionObservation{{"source","Apple Vision · 本地抽帧"},{"nativeVisualEvidenceVersion",1},{"nativeVisualRanges",targetRange},
            {"segments",QJsonArray{QJsonObject{{"startMs",100},{"endMs",2000},{"sampleMs",1000},{"tone","蓝色"},
                {"localDescription","blue card"},{"description","blue card"}}}}};
        check(SourceScope::directionalObservationCurrent(directionCert,"direction-source",directionObservation),"synthetic current visual record shape");
        const QJsonObject targetRef{{"assetId","direction-source"},{"sourceRanges",targetRange},{"analysis",directionObservation}};
        const QJsonObject directionJob{{"id","direction-job"},{"scope","directional-project"},{"projectId","directional-project"},
            {"messageId","direction-turn"},{"prompt",directionPrompt},{"scopeAtSend",directionBinding},
            {"turnExecutionContract",directionTurn},{"sourceScopeCertificate",directionCert}};
        const QJsonObject directionRequest{{"prompt",directionPrompt},{"project",directionDoc},{"executionMode","plan"},
            {"analysis",QJsonArray{targetRef}},{"motionCuts",QJsonArray{0,1900,2400}},{"pendingExport",false}};
        ProviderRequest::Context directionCtx{directionJob,directionDoc,{{"direction-source",targetRange}},false,true,true};
        directionCtx.ownerProjectVerified=true;
        const auto directionPayload=unpack(ProviderRequest::project(directionRequest,directionCtx));
        const auto directionProject=directionPayload.value("project").toObject();
        const auto projectedRow=directionProject.value("clips").toArray();
        const auto projectedAsset=directionProject.value("assets").toArray();
        check(projectedRow.size()==1&&projectedRow.first().toObject().value("id")=="direction-row"&&
            projectedRow.first().toObject().value("inMs")==100&&projectedRow.first().toObject().value("durationMs")==1900&&
            !projectedRow.first().toObject().contains("volume")&&projectedAsset.size()==1&&projectedAsset.first().toObject().value("id")=="direction-source"&&
            !projectedAsset.first().toObject().contains("path")&&!projectedAsset.first().toObject().contains("width")&&
            !directionPayload.contains("motionCuts")&&!directionPayload.contains("library")&&
            directionPayload.value("analysis").toArray().size()==1&&
            directionPayload.value("analysis").toArray().first().toObject().value("sourceRanges")==targetRange,
            "finite direction target timing and current selected visual record only");
        auto absentDirectionRequest=directionRequest;absentDirectionRequest.remove("analysis");
        check(!ProviderRequest::project(absentDirectionRequest,directionCtx),"direction without native observation has no model plan");
        auto staleDirectionCtx=directionCtx;staleDirectionCtx.document["revision"]=8;
        check(!ProviderRequest::project(directionRequest,staleDirectionCtx),"direction document changed before planning");
        auto directionNoSource=directionCtx;directionNoSource.sourceAuthorized=false;
        check(!ProviderRequest::project(directionRequest,directionNoSource),"direction unavailable local source stays local");
        // Old historical wording without a complete directional action
        // may never widen to all current timeline metadata, even during a
        // previously supported generic provider path.
        const QString historyPrompt="刚才那段继续静音";
        auto historyBinding=ScopeEvidence::bind("directional-project","history-turn",historyPrompt,directionDoc);
        historyBinding["referenceTarget"]="direction-row";
        historyBinding["referenceKind"]="verified_prior";
        historyBinding["referenceRowHash"]=ScopeEvidence::snapshotHash(ScopeEvidence::referenceRow(directionDoc,"direction-row"));
        historyBinding["referenceAssetHash"]=ScopeEvidence::referenceAssetHash(directionDoc,ScopeEvidence::referenceRow(directionDoc,"direction-row"));
        auto historyRequest=directionRequest;historyRequest["prompt"]=historyPrompt;
        historyRequest["playheadMs"]=8652;historyRequest["pictureEndMs"]=9900;historyRequest["remainingCommands"]=QJsonArray{QJsonObject{{"clipId","other-row"},{"type","trim"}}};
        ProviderRequest::Context historicalCtx{{{"scopeAtSend",historyBinding}},directionDoc,{},false,true,false};
        historicalCtx.ownerProjectVerified=true;
        const auto historical=unpack(ProviderRequest::project(historyRequest,historicalCtx));
        const auto historicalProject=historical.value("project").toObject();
        check(historicalProject.value("clips").toArray().size()==1&&historicalProject.value("assets").toArray().size()==1&&
            historicalProject.value("clips").toArray().first().toObject().value("id")=="direction-row"&&
            !historical.contains("analysis")&&!historical.contains("motionCuts")&&!historical.contains("playheadMs")&&
            !historical.contains("pictureEndMs")&&!historical.contains("remainingCommands")&&!serial(historical).contains("other-row"),
            "verified history generic path exposes only actual target fields");
        historicalCtx.currentBinding=false;
        check(!ProviderRequest::project(historyRequest,historicalCtx),"unresolved history rejects before projection");
        std::cout<<"PROVIDER_REQUEST_UNIT "<<n<<" passed\n";return 0;
    }catch(const std::exception&e){std::cerr<<"provider request "<<n<<": "<<e.what()<<"\n";return 1;}
}
