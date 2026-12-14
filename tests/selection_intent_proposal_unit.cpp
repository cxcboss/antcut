#include "common.h"
#include "selectionintentproposal.h"
#include <QCoreApplication>
#include <iostream>
namespace P=SelectionIntentProposal;namespace W=SelectionIntentWire;
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    try{
        const auto row=[](QString id,QString name,QString kind,QJsonValue duration){
            return QJsonObject{{"id",id},{"name",name},{"kind",kind},{"imported",true},{"durationMs",duration}};
        };
        const QJsonObject doc{{"id","project-private-identity"},{"revision",1},{"name","secret-project-title"},
            {"assets",QJsonArray{row("video-private-id","secret-red-source","video",6000),
                row("audio-private-id","secret-voice-source","audio",4000),row("caption-private-id","secret-caption-source","subtitle",0),
                row("omitted-private-id","unselected-source","video",13000)}},{"clips",QJsonArray{}}};
        const QStringList picked{"video-private-id","audio-private-id","caption-private-id"};
        const auto f=P::freeze("帮我把画面、声音和字幕安排得自然些",doc,picked);
        auto s=W::inspect(f.wire);require(bool(s)&&s.kinds.size()==3&&s.sourceByRef.size()==9,"three selected kinds only");
        require(f.wire.value("mode")=="selection_only"&&f.wire.value("sourceEvidence")=="not_qualified"&&f.wire.value("writeAuthority")==false,"scope read only and evidence unknown");
        const auto bytes=QJsonDocument(f.wire).toJson(QJsonDocument::Compact);
        for(auto value:{"secret","private-id","unselected-source"})require(!bytes.contains(value),"private or omitted material absent");
        QString vr,ar,cr,vref,aref,cref;
        for(auto it=s.sourceByRef.cbegin();it!=s.sourceByRef.cend();++it){
            auto k=s.kinds.value(it.value());if(k=="video"){vr=it.value();vref=it.key();}
            if(k=="audio"){ar=it.value();aref=it.key();}if(k=="subtitle"){cr=it.value();cref=it.key();}
        }
        require(s.durations.value(cr)==0,"subtitle without cue evidence has unknown duration");
        const QJsonValue null(QJsonValue::Null);
        auto v=QJsonObject{{"ref",vref},{"source",vr},{"role","video"},{"sourceStartMs",500},{"sourceEndMs",2500},{"timelineMs",0},{"eventRef",null}};
        auto a=QJsonObject{{"ref",aref},{"source",ar},{"role","voice"},{"sourceStartMs",0},{"sourceEndMs",2000},{"timelineMs",0},{"eventRef",null}};
        auto c=QJsonObject{{"ref",cref},{"source",cr},{"role","subtitle"},{"sourceStartMs",null},{"sourceEndMs",null},{"timelineMs",0},{"eventRef",null}};
        QJsonObject reply{{"version",1},{"turn",s.turn},{"kind","clarify"},{"occurrences",QJsonArray{v,a,c}},
            {"unknowns",QJsonArray{QJsonObject{{"ref",cref},{"field","sourceRange"}}}}};
        const auto raw=[&](QJsonObject o){return QJsonDocument(o).toJson(QJsonDocument::Compact);};
        require(!P::candidate(f.wire,raw(reply)).isEmpty(),"honest subtitle timing unknown");
        auto complete=reply;complete["kind"]="proposed";complete["occurrences"]=QJsonArray{v,a};complete["unknowns"]=QJsonArray{};
        require(!P::candidate(f.wire,raw(complete)).isEmpty(),"unused selected potential slots do not require invented occurrences");
        auto bad=reply;bad["unknowns"]=QJsonArray{};require(P::candidate(f.wire,raw(bad)).isEmpty(),"missing known unknown");
        bad=complete;bad["commands"]=QJsonArray{};require(P::candidate(f.wire,raw(bad)).isEmpty(),"command injection");
        v["source"]=cr;bad=complete;bad["occurrences"]=QJsonArray{v};require(P::candidate(f.wire,raw(bad)).isEmpty(),"foreign relation");
        c["sourceStartMs"]=0;c["sourceEndMs"]=10;bad=complete;bad["occurrences"]=QJsonArray{c};require(P::candidate(f.wire,raw(bad)).isEmpty(),"fake subtitle duration");
        auto duplicate=raw(complete);duplicate.insert(1,"\"version\":1,");require(P::candidate(f.wire,duplicate).isEmpty(),"duplicate raw rejected");
        require(P::freeze("使用 secret-red-source",doc,picked).wire.isEmpty(),"named literals separate contract");
        require(P::freeze("使用 unselected-source",doc,picked).wire.isEmpty(),"private omitted name");
        require(P::freeze("整理视频",doc,{"video-private-id","video-private-id"}).wire.isEmpty(),"duplicate selection denied");
        require(P::freeze("整理视频",doc,{"not-native"}).wire.isEmpty(),"foreign selection denied");
        require(P::transport({{"kind","api"},{"endpoint","https://example.invalid"},{"model","model"}}).isEmpty(),"online pilot excluded");
        require(P::transport({{"kind","api"},{"endpoint","http://localhost:18000/v1"},{"model","model"}}).isEmpty(),"nonliteral host excluded");
        require(P::transport({{"kind","api"},{"endpoint","http://127.0.0.1:18000/v1"},{"model","model"},{"apiKey","synthetic-fake"}}).isEmpty(),"credential excluded");
        require(P::transport({{"kind","api"},{"endpoint","http://127.0.0.1:18000/v1"},{"model","model"},{"hasKey",true}}).isEmpty(),"stored credential metadata excluded before lookup");
        for(auto raw:QStringList{"http://127.1:18000/v1","http://2130706433:18000/v1","http://0x7f000001:18000/v1",
            "http://%31%32%37.0.0.1:18000/v1","http://127.0.0.1.:18000/v1","HTTP://127.0.0.1:18000/v1"})
            require(P::transport({{"kind","api"},{"endpoint",raw},{"model","model"}}).isEmpty(),"nonliteral raw endpoint denied");
        std::cout<<"SELECTION_INTENT_PURE_CONTRACT_OK\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
