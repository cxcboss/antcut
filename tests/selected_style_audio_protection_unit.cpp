#include "turnexecutioncontract.h"
#include "common.h"
#include <QCoreApplication>
#include <iostream>
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    using TurnExecutionContract::inspect;
    try{
        const QString root=QStringLiteral("依照所选的剪辑风格编辑当前主画面，");
        struct Case{QString clause;bool accepted,strict;};
        const QList<Case> cases{
            {"声音保持原样",true,true},
            {"保持所有原有声音原样",true,true},
            {"不要改动原声",true,true},
            {"保持声音原样以外的要求都由你猜",false,false},
            {"所有声音保持原样",true,true},
            {"完整保留现场声",true,true},
            {"原片声音的时间范围保持不变",true,true},
            {"原声音量保持原样",true,false},
            {"保持原音的增益不变",true,false},
            {"保留原声",true,false},
            {"现有旁白保持原样",true,false},
            {"不需要新增或下载效果音",true,false},
            {"禁止导入和合成提示音",true,false},
            {"别统一混音",true,false},
            {"不用重新混音",true,false},
            {"添加音效",false,false},
            {"把原声静音",false,false},
            {"明天保持原声",false,false},
            {"如果不添加音效",false,false},
            {"原声音量保持不变，添加旁白",false,false},
            {"不要下载音效，只读一下资产信息",false,false},
            {"字幕改成“保持声音原样”",false,false}};
        for(const auto&c:cases){
            const auto prompt=root+c.clause;const auto turn=inspect(prompt);
            require(turn.selectedStyleShorten==c.accepted&&(!c.accepted||turn.selectedStyleFullSound==c.strict),
                "selected style protection misclassified: "+c.clause);
        }
        std::cout<<"selected_style_audio_protection "<<cases.size()<<"/"<<cases.size()<<"\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
