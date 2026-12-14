#include "common.h"
#include "providerwholescope.h"
#include "emptycreativeconstraints.h"
#include <QTemporaryDir>
#include <iostream>

int main(){
    try{
        const QString request="做一部约3秒小电影，让观众感到轻松亲近，不要用「skip.mp4」素材，不加文字和音乐，保留原声";
        qputenv("ANTCUT_EMPTY_CREATIVE_V2_ENABLE","0");
        const auto old=ProviderWholeScope::purpose("把当前素材剪成一部5秒旅行短片，不添加配乐");
        require(old.valid(),"existing v1 grammar");
        require(!ProviderWholeScope::emptyCreativePurpose(request).valid(),"new route default OFF");
        qputenv("ANTCUT_EMPTY_CREATIVE_V2_ENABLE","1");
        require(ProviderWholeScope::purpose("把当前素材剪成一部5秒旅行短片，不添加配乐").ast()==old.ast(),"v1 exact hashes unchanged");
        const auto goal=ProviderWholeScope::purpose(request);
        require(goal.valid()&&goal.constraints.value("emptyCreativeV2")==true&&goal.source==ProviderWholeScope::Source::CurrentImported&&
            goal.constraints.value("excludedLabels").toArray()==QJsonArray{"skip.mp4"}&&goal.constraints.value("totalDuration").isObject(),"explicit current visual artifact scope");
        const QString salvage="把已有素材剪成一条短片，不加文字和音乐";
        require(ProviderWholeScope::purposeV1(salvage).malformed&&
            ProviderWholeScope::purpose(salvage).constraints.value("emptyCreativeV2")==true,"stronger complete no-add grammar can consume old malformed");
        for(const QString&p:QStringList{"把已有素材剪成一条短片，总时长3秒，总时长8秒","把已有素材剪成一条短片，只用时间线","把已有素材剪成一条短片，不添加配乐或未知组件"})
            require(!ProviderWholeScope::purpose(p).valid(),"new route must not rescue contradictory v1: "+p);
        for(const QString&p:QStringList{"做一部1080p小电影","制作一条9:16视频","做一部带字幕的小电影","做一部小电影，添加旁白","做一部小电影，分辨率设置1080p"})
            require(EmptyCreativeConstraints::unsupported(p),"hard inline output component unsupported: "+p);
        require(!EmptyCreativeConstraints::unsupported(request),"ordinary valid visual brief does not hit deny fence");
        const auto noTime=ProviderWholeScope::emptyCreativePurpose("做一部小电影，让观众觉得充满希望");
        require(noTime.valid()&&!noTime.constraints.contains("totalDuration"),"no invented duration");
        for(const QString &p:QStringList{
            "明天做一部小电影，让观众感到轻松",
            "我想问怎么做一部小电影",
            "做一部小电影，先不要操作",
            "做一部小电影，使用其他项目里的素材",
            "做一部小电影，添加旁白",
            "做一部小电影，分辨率设置1080p",
            "做一部小电影，导出成品",
            "做一部小电影，删除没有价值的镜头",
            "做一部小电影，不使用不相关素材",
            "做一部小电影，保留全部原声内容",
            "用选中的素材做一部小电影",
            "字幕写成「做一部小电影」"})
            require(!ProviderWholeScope::emptyCreativePurpose(p).valid(),"unconsumed authority must fail: "+p);
        QTemporaryDir tmp;require(tmp.isValid(),"synthetic source fixture");
        const auto asset=[&](const QString&id,const QString&name){
            const auto path=tmp.filePath(name);QFile f(path);require(f.open(QIODevice::WriteOnly)&&f.write(name.toUtf8())>0,"synthetic identity");f.close();
            return QJsonObject{{"id",id},{"name",name},{"kind","video"},{"imported",true},{"path",path},{"durationMs",3500},
                {"contentId",QString(64,'a')},{"contentSignature",analysisFileSignature(path)}};
        };
        const auto a=asset("one","first.mp4"),b=asset("two","second.mp4"),excluded=asset("exclude","skip.mp4");
        auto audio=a;audio["id"]="voice";audio["kind"]="audio";
        const QJsonObject before{{"id","unit"},{"revision",1},{"fps",25},{"fpsAutomatic",false},{"assets",QJsonArray{a,b,excluded,audio}},{"clips",QJsonArray{}}};
        bool all=false,available=false,valid=false;
        const auto scope=ProviderWholeScope::authorizedSources(goal,before,all,available,valid);
        require(valid&&available&&all&&scope.keys()==QStringList{"one","two"},"only actual eligible visual collection; excluded and audio omitted");
        auto stale=before;auto changed=b;changed["contentSignature"]="stale";stale["assets"]=QJsonArray{a,changed,excluded,audio};
        require(ProviderWholeScope::authorizedSources(goal,stale,all,available,valid).isEmpty()&&!valid,"stale source");
        auto duplicate=before;auto same=excluded;same["id"]="duplicate";duplicate["assets"]=QJsonArray{a,b,excluded,same,audio};
        require(ProviderWholeScope::authorizedSources(goal,duplicate,all,available,valid).isEmpty()&&!valid,"ambiguous exclusion");
        auto populated=before;populated["clips"]=QJsonArray{QJsonObject{{"id","protected"},{"track","subtitle"}}};
        require(ProviderWholeScope::authorizedSources(goal,populated,all,available,valid).isEmpty()&&!valid,"existing timeline not eligible");
        auto spec=WholePurpose::bind(goal.constraints,before,scope,false);
        QJsonObject ranges;for(auto it=scope.constBegin();it!=scope.constEnd();++it)ranges[it.key()]=it.value().toObject().value("ranges");
        spec["observedRanges"]=ranges;
        QJsonObject command{{"type","assembleVideo"},{"segments",QJsonArray{QJsonObject{{"assetId","one"},{"inMs",250},{"durationMs",1500}},QJsonObject{{"assetId","two"},{"inMs",500},{"durationMs",1500}}}}};
        require(WholePurpose::selectedStyleCommand(spec,command),"one independently scoped assembly");
        const QJsonObject aliased{{"assets",QJsonArray{QJsonObject{{"id","one"},{"editRef","A1"}},QJsonObject{{"id","two"},{"editRef","A2"}},QJsonObject{{"id","exclude"},{"editRef","A3"}}}}};
        auto raw=command;auto segs=raw.value("segments").toArray();auto first=segs.first().toObject();first["assetId"]="A1";segs[0]=first;raw["segments"]=segs;
        const QJsonObject proof{{"sources",scope}};
        require(ProviderWholeScope::resolveEmptyCreative(aliased,proof,QJsonArray{raw})==QJsonArray{command},"only granted exact alias");
        raw["sourceVoice"]=QJsonValue::Null;
        require(!WholePurpose::selectedStyleCommand(spec,ProviderWholeScope::resolveEmptyCreative(aliased,proof,QJsonArray{raw}).first().toObject()),"raw extra key never sanitized");

        QJsonObject after=before;Edit::apply(after,"assembleVideo",command);
        if(!WholePurpose::emptyCreativeResult(spec,before,after,command))std::cerr<<QJsonDocument(QJsonObject{{"before",before},{"after",after},{"patch",Edit::diff(before,after)},{"spec",spec}}).toJson(QJsonDocument::Indented).toStdString();
        require(WholePurpose::emptyCreativeResult(spec,before,after,command),"exact native whole geometry");
        WholePurpose::verifyPicture(spec,before,after);
        for(const auto &bad:QJsonArray{
            QJsonObject{{"type","assembleVideo"},{"segments",QJsonArray{QJsonObject{{"assetId","exclude"},{"inMs",0},{"durationMs",3000}}}}},
            QJsonObject{{"type","assembleVideo"},{"segments",QJsonArray{QJsonObject{{"assetId","one"},{"inMs",0},{"durationMs",3000},{"volume",.5}}}}},
            QJsonObject{{"type","narrate"},{"text","unsupported"}},
            QJsonObject{{"type","export"}}})
            require(!WholePurpose::selectedStyleCommand(spec,bad.toObject()),"no new authority from candidate");
        auto wrong=after;wrong["width"]=777;require(!WholePurpose::emptyCreativeResult(spec,before,wrong,command),"canvas cannot change");
        require(ProviderWholeScope::guardedVisual(QJsonObject{{"emptyCreativeV2Required",QJsonValue::Null}}),"malformed durable marker fences fallback");
        std::cout<<"PASS current empty imported scope, exact exclusions, v1 unchanged, malformed/foreign/future/format/addition/geometry guards\n";
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
