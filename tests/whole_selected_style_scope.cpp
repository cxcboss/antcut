#include "common.h"
#include "providerwholescope.h"
#include "core/transitions.h"
#include <iostream>
#include <QTemporaryDir>

int main(){
    try{
        using ProviderWholeScope::purpose;
        const auto explicitStyle=purpose("依照所选剪辑风格把当前已导入素材编排成一部4秒旅行短片，自然地加入转场，不新增配乐，只保存草稿");
        require(explicitStyle.valid()&&explicitStyle.source==ProviderWholeScope::Source::CurrentImported&&
            explicitStyle.constraints.value("selectedStyle")==true&&explicitStyle.constraints.value("requiredTransition")==true&&
            explicitStyle.constraints.value("noAdditions").toArray().contains("forbidNewMusic")&&
            explicitStyle.constraints.value("noExport")==true,"complete current selected whole AST");
        const auto noCut=purpose("使用当前风格把现有素材剪成一条5秒活动短片，不添加转场，保留原声");
        require(noCut.valid()&&noCut.constraints.value("selectedStyle")==true&&
            noCut.constraints.value("requiredTransition")!=true&&
            noCut.constraints.value("noAdditions").toArray().contains("forbidNewTransition"),"explicit negative transition");
        for(const QString&p:{
            "按所选风格把其他项目素材剪成一条短片",
            "按照上次风格把这些素材剪成一条短片",
            "依照当前风格把这些素材剪成一条短片，添加转场，不添加转场",
            "按当前风格剪短主画面",
            "按当前风格把这些素材剪成一条短片，新增旁白",
            "按当前风格把这些素材剪成一条短片，给第二条现有音轨音量调低",
            "明天按照当前风格把这些素材剪成一条短片",
            "字幕写成“按当前风格把这些素材剪成一条短片”",
            "按当前风格把选中的视频剪成一条短片",
            "按当前风格把素材剪成一条短片，添加转场音效"})
            require(!purpose(p).valid(),"unknown/future/foreign/contradictory selected-style scope "+p);
        QJsonObject before{{"assets",QJsonArray{QJsonObject{{"id","video"}}}},
            {"clips",QJsonArray{QJsonObject{{"id","picture"},{"track","video"},{"assetId","video"},{"startMs",0},{"inMs",0},{"durationMs",3000}},
            QJsonObject{{"id","caption"},{"track","subtitle"},{"text","local only"}}}}};
        auto after=before;
        auto rows=after.value("clips").toArray();auto picture=rows.at(0).toObject();picture["durationMs"]=2000;rows[0]=picture;after["clips"]=rows;
        require(WholePurpose::selectedStylePeersMatch(before,after),"visual row change must preserve peer");
        auto caption=rows.at(1).toObject();caption["text"]="wrong";rows[1]=caption;after["clips"]=rows;
        require(!WholePurpose::selectedStylePeersMatch(before,after),"protected row mutation");
        auto overlay=picture;overlay["id"]="overlay";overlay["assetId"]="protected-import";overlay["videoLane"]="peer-lane";
        overlay["startMs"]=0;overlay["inMs"]=0;rows.append(overlay);after["clips"]=rows;
        const auto primary=ProviderWholeScope::primarySourceRanges(after);
        require(primary.contains("video")&&!primary.contains("protected-import"),"primary scope must omit overlay");
        for(const auto&marker:QJsonArray{
            QJsonObject{{"wholeSelectedStyleRequired",QJsonValue(QJsonValue::Null)}},
            QJsonObject{{"wholeSelectedStyleConfig",QJsonObject{}}},
            QJsonObject{{"providerWholeScopeAtSend",QJsonObject{{"selectedStyleHash",false}}}}})
            require(ProviderWholeScope::selectedVisual(marker.toObject()),"malformed selected marker must deny generic path");
        require(!ProviderWholeScope::selectedVisual(QJsonObject{{"style",QJsonObject{{"id","ordinary"}}}}),"ordinary arbitrary style is not a selected whole marker");
        QTemporaryDir tmp;require(tmp.isValid(),"isolated marker test store");
        // The exact local starter admits only an empty timeline with a
        // single imported video. The path here is a synthetic unit identity;
        // original inspector gate supplies actual native playable media.
        const auto starter=purpose("按照选择的风格剪辑视频");
        require(starter.valid()&&starter.constraints.value("emptyBinStarter")==true&&
            starter.constraints.value("selectedStyle")==true&&starter.constraints.value("noExport")==true,
            "explicit starter AST");
        const auto path=tmp.filePath("identity.mp4");
        QFile f(path);require(f.open(QIODevice::WriteOnly)&&f.write("synthetic identity")>0,"synthetic source identity");
        f.close();
        QJsonObject asset{{"id","sole-video"},{"kind","video"},{"imported",true},{"path",path},
            {"durationMs",2400},{"contentId",QString(64,'a')},{"contentSignature",analysisFileSignature(path)}};
        QJsonObject empty{{"id","local-project"},{"revision",1},{"clips",QJsonArray{}},{"assets",QJsonArray{asset}}};
        bool all=false,available=false,valid=false;
        require(ProviderWholeScope::authorizedSources(starter,empty,all,available,valid).size()==1&&all&&available&&valid,
            "single imported video authorized");
        auto deny=empty;auto other=asset;other["id"]="other";
        deny["assets"]=QJsonArray{asset,other};
        require(ProviderWholeScope::authorizedSources(starter,deny,all,available,valid).isEmpty()&&!valid,"unselected second source denied");
        deny=empty;deny["clips"]=QJsonArray{QJsonObject{{"id","peer"},{"track","audio"}}};
        require(ProviderWholeScope::authorizedSources(starter,deny,all,available,valid).isEmpty()&&!valid,"existing peer denied");
        deny=empty;other=asset;other["contentSignature"]="stale";deny["assets"]=QJsonArray{other};
        require(ProviderWholeScope::authorizedSources(starter,deny,all,available,valid).isEmpty()&&!valid,"stale source denied");
        auto spec=starter.constraints;spec["emptyBinAssetId"]="sole-video";
        QJsonObject assembly{{"type","assembleVideo"},{"segments",QJsonArray{QJsonObject{{"assetId","sole-video"},{"inMs",0},{"durationMs",2400}}}}};
        require(WholePurpose::selectedStyleCommand(spec,assembly),"sole assembly allowed");
        assembly["segments"]=QJsonArray{QJsonObject{{"assetId","other"},{"inMs",0},{"durationMs",2400}}};
        require(!WholePurpose::selectedStyleCommand(spec,assembly)&&
            !WholePurpose::selectedStyleCommand(spec,QJsonObject{{"type","narrate"}}),"foreign or derived command denied");
        Store db(tmp.path());
        const QJsonObject style{{"id","chosen-style"},{"name","Chosen"}};
        QJsonObject owner{{"id","turn"},{"role","user"},{"text","按照选择的风格剪辑视频"},
            {"styleId","chosen-style"},{"connectionId","local"},{"wholeSelectedStyleConfig",style}};
        db.put("projects","local-project",QJsonObject{{"id","local-project"},{"revision",1}});
        const QJsonObject brief{{"id","brief"},{"role","user"},{"text","帮我剪一下"},{"connectionId","visual"}};
        for (const auto &negative : {"先别帮我剪一下","帮我剪一下并导出","帮我剪一下另一个项目","字幕写成帮我剪一下","如果帮我剪一下呢"})
            require(!ProviderWholeScope::briefFirstCut(negative),"ambiguous owner does not grant first cut");
        require(ProviderWholeScope::freeze(db,"local-project",brief,empty).isEmpty(),"ordinary connection not opted in");
        db.put("connections","visual",{{"id","visual"},{"singleVisionModel",true}});
        const auto bounded=ProviderWholeScope::freeze(db,"local-project",brief,empty);
        require(bounded.value("sourcePolicy")=="current_imported" && bounded.value("constraints").toObject().value("noExport")==true &&
                bounded.value("sources").toObject().size()==1,"brief first cut on current import only");
        auto occupied=empty;occupied["clips"]=before.value("clips");
        require(ProviderWholeScope::freeze(db,"local-project",brief,occupied).isEmpty(),"never replace existing timeline");
        auto attached=brief;attached["attachments"]=QJsonArray{asset};
        require(ProviderWholeScope::freeze(db,"local-project",attached,empty).isEmpty(),"no attachment expansion");
        const auto proof=ProviderWholeScope::freeze(db,"local-project",owner,empty);
        require(!proof.isEmpty()&&proof.value("sources").toObject().size()==1,"durable sole source proof");
        auto wrongOwner=owner;wrongOwner["styleId"]="none";
        require(ProviderWholeScope::freeze(db,"local-project",wrongOwner,empty).isEmpty(),"missing style denied");
        wrongOwner=owner;wrongOwner["connectionId"]="external";
        require(ProviderWholeScope::freeze(db,"local-project",wrongOwner,empty).isEmpty(),"remote starter denied");
        owner["providerWholeScopeAtSend"]=proof;db.put("chat/local-project","turn",owner);
        QJsonObject starterJob{{"id","starter-job"},{"projectId","local-project"},{"scope","local-project"},
            {"messageId","turn"},{"prompt",owner.value("text")},{"connectionId","local"},
            {"style",style},{"wholeSelectedStyleRequired",true},{"providerWholeScopeAtSend",proof}};
        require(ProviderWholeScope::current(db,starterJob,empty)==proof,"current owner proof");
        auto drift=empty;drift["revision"]=2;
        require(ProviderWholeScope::current(db,starterJob,drift).isEmpty(),"manual revision drift denied");
        auto forged=starterJob;forged["style"]=QJsonObject{{"id","different"}};
        require(ProviderWholeScope::current(db,forged,empty).isEmpty(),"forged style denied");
        QJsonObject job{{"id","job"},{"scope","project"},{"messageId","owner"}};
        db.put("chat/project","owner",QJsonObject{{"role","user"},{"wholeSelectedStyleConfig",QJsonObject{{"id","style"}}}});
        require(ProviderWholeScope::selectedVisual(db,job),"owner survives missing job proof");
        db.erase("chat/project","owner");
        db.put("wholeStyleRounds","job",QJsonObject{{"version",1},{"proofHash","private"}});
        require(ProviderWholeScope::selectedVisual(db,job),"native round survives missing owner+job proof");
        std::cout<<"PASS selected whole style AST and peer boundaries\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
