#include "providerwholescope.h"
#include "emptycreativeconstraints.h"
#include "core/bingeometry.h"
#include <iostream>

int main(){
    try{
        qputenv("ANTCUT_EMPTY_CREATIVE_V2_ENABLE","1");
        const QString explicitPixels="用现有素材做一部小电影，尺寸180×320，画面完整不裁剪，帧率20fps";
        const QString portrait="制作一条9:16竖屏视频，不裁剪画面，帧率25";
        qputenv("ANTCUT_EMPTY_GEOMETRY_ENABLE","0");
        require(EmptyCreativeConstraints::unsupported(explicitPixels)&&!ProviderWholeScope::emptyCreativePurpose(explicitPixels).valid(),"geometry OFF no grant");
        qputenv("ANTCUT_EMPTY_GEOMETRY_ENABLE","1");
        auto a=ProviderWholeScope::purpose(explicitPixels);
        require(a.valid()&&a.constraints.value("emptyCreativeV2")==true&&a.constraints.value("binGeometry")==QJsonObject{{"width",180},{"height",320},{"fps",20},{"fit",true}}&&
            !EmptyCreativeConstraints::unsupported(explicitPixels),"exact dimension + fit + fps");
        auto b=ProviderWholeScope::purpose(portrait);
        require(b.valid()&&b.constraints.value("binGeometry")==QJsonObject{{"width",1080},{"height",1920},{"fps",25},{"fit",true}},"explicit portrait ratio canonical preset");
        for(const QString &p:QStringList{
            "做一部小电影，尺寸181×320，不裁剪",
            "做一部小电影，尺寸180×320",
            "做一部小电影，画幅9:16，不裁剪，横屏16:9",
            "做一部小电影，尺寸180×320，不裁剪，帧率20fps，帧率25fps",
            "做一部小电影，尺寸180×320，不裁剪，帧率20.5fps",
            "做一部小电影，尺寸180×320，不裁剪，添加旁白",
            "做一部小电影，尺寸180×320，不裁剪，导出",
            "制作一条9:16视频",
            "如果要制作一条9:16视频，不裁剪",
            "做一部小电影，尺寸180×320，不裁剪，裁切填满画布",
            "做一部小电影，尺寸180×320，不裁剪，使用其他项目里的素材"}){
            auto v=ProviderWholeScope::purpose(p);require(!v.valid()||!v.constraints.contains("binGeometry"),"unsafe geometry: "+p);
        }
        const auto old=ProviderWholeScope::emptyCreativePurpose("做一部小电影，让人感到平静，不添加配乐");
        require(old.valid()&&!old.constraints.contains("binGeometry"),"ordinary no silent geometry");
        auto spec=a.constraints;spec["observedRanges"]=QJsonObject{{"A1",QJsonArray{QJsonObject{{"inMs",0},{"outMs",2500}}}}};
        QJsonObject cmd{{"type","resize"},{"width",180},{"height",320}};require(!WholePurpose::selectedStyleCommand(spec,cmd),"raw resize never admitted");
        cmd={{"type","assembleVideo"},{"segments",QJsonArray{QJsonObject{{"assetId","A1"},{"inMs",0},{"durationMs",1500}}}},{"geometry",a.constraints.value("binGeometry")}};
        require(!WholePurpose::selectedStyleCommand(spec,cmd),"raw geometry override never admitted");
        std::cout<<"PASS owner geometry normalized and old/default unsafe combinations rejected\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
