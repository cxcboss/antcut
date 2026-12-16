#include "providerrequest.h"
#include <QCoreApplication>
#include <iostream>
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    try{
        const QJsonObject style{{"id","chosen-style"},{"name","Visual rhythm"},{"pace","Simple cuts"},
            {"writing","SPECIFIC_APPROVED_CAPTION_PROFILE"},{"writingExample","CAPTION_EXAMPLE"},
            {"voice","DISTINCT_PRIVATE_VOICE_PROFILE"},{"referenceAudio","PRIVATE_REFERENCE"},
            {"referenceStudy",QJsonObject{{"summary","PRIVATE_UNSCOPED_MEMO"},{"narrative",QJsonObject{{"naming","昵称"},{"extra","hidden"}}}}}};
        const auto no=ProviderRequest::styleForPurpose(style,"按已选风格剪辑视频，现有字幕保持原样，现有旁白保持原样",true);
        require(no.value("pace")=="Simple cuts"&&!no.contains("writing")&&!no.contains("voice")&&!no.contains("referenceStudy")&&!no.contains("narrative"),"visual-only style excludes writing and voice");
        const auto write=ProviderRequest::styleForPurpose(style,"按已选风格剪辑视频，添加字幕",true);
        require(write.value("writing")=="SPECIFIC_APPROVED_CAPTION_PROFILE"&&write.value("writingExample")=="CAPTION_EXAMPLE"&&!write.contains("voice")&&!write.contains("referenceAudio")&&write["narrative"].toObject()==QJsonObject{{"naming","昵称"}},"explicit authorized caption writing only");
        const auto voice=ProviderRequest::styleForPurpose(style,"按已选风格剪辑视频，生成旁白",true);
        require(voice.value("voice")=="DISTINCT_PRIVATE_VOICE_PROFILE"&&!voice.contains("writing")&&!voice.contains("referenceStudy")&&!voice.contains("narrative"),"explicit authorized voice only");
        const auto unbound=ProviderRequest::styleForPurpose(style,"添加字幕，生成旁白",false);
        require(!unbound.contains("writing")&&!unbound.contains("voice"),"no scope no private style sections");
        const auto protectedStyle=ProviderRequest::styleForPurpose(style,"添加字幕，现有字幕保持原样，不需要旁白",true);
        require(!protectedStyle.contains("writing")&&!protectedStyle.contains("voice"),"conflicting protection never loosens privacy");
        const auto quoted=ProviderRequest::styleForPurpose(style,"字幕写成“生成旁白”",true);
        require(!quoted.contains("voice")&&!quoted.contains("writing"),"literal replacement does not select unrelated saved profiles");
        const auto deferred=ProviderRequest::styleForPurpose(style,"明天生成旁白",true);
        require(!deferred.contains("voice"),"deferred voice is not current purpose");
        std::cout<<"provider_style_dimensions 7/7\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
