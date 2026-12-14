#include "common.h"
#include "core/edits.h"
#include "core/store.h"
#include <QTemporaryDir>
#include <iostream>

int main(){
    try{
        const QStringList keys{"markers","workRange","exportSegments"};
        const QJsonObject empty{{"markers",QJsonArray{}},{"workRange",QJsonObject{}},{"exportSegments",QJsonArray{}}};
        QTemporaryDir tmp;require(tmp.isValid(),"synthetic root");const auto path=tmp.filePath("source.mp4");
        QFile f(path);require(f.open(QIODevice::WriteOnly)&&f.write("native identity")>0,"local fixture identity");f.close();
        const QJsonObject source{{"id","source"},{"kind","video"},{"path",path},{"durationMs",4000},{"imported",true},{"fps",25}};
        const QJsonObject row{{"id","clip"},{"assetId","source"},{"track","video"},{"startMs",0},{"inMs",0},{"durationMs",4000},{"volume",1}};
        const QJsonObject command{{"type","assembleVideo"},{"segments",QJsonArray{QJsonObject{{"assetId","source"},{"inMs",500},{"durationMs",1500}}}}};
        for(int mode=0;mode<3;++mode){
            const auto pid=QString("project-%1").arg(mode);QJsonObject before{{"id",pid},{"revision",0},{"fps",25},{"fpsAutomatic",false},
                {"assets",QJsonArray{source}},{"clips",QJsonArray{row}}};
            if(mode)for(const auto&k:keys)before[k]=mode==1?QJsonValue(QJsonValue::Null):empty.value(k);
            auto after=before;const auto label=Edit::apply(after,"assembleVideo",command);
            for(const auto&k:keys)require(before.value(k)==after.value(k),"absent, null or empty document field changed");
            const auto patch=Edit::diff(before,after);require(!patch.isEmpty(),"actual native assembly diff");
            for(auto v:patch)require(v.toObject().value("space")=="clips","unexpected project property write");
            {
                Store db(tmp.filePath("store"));db.saveDocument(before);
                db.transaction([&]{db.saveDocument(after);db.record(pid,"AI",label,"round",patch);});
                require(db.get("documents",pid)==after&&db.hasRoundEdits(pid,"round"),"actual SQLite commit/history");
            }
            {
                Store db(tmp.filePath("store"));auto actual=db.get("documents",pid);const auto entries=db.undoEntries(pid,false,true);
                require(entries.size()==1,"actual persisted undo");const auto entry=entries.first().toObject();
                require(Edit::replay(actual,entry.value("patch").toArray(),true)==0&&actual==before,"exact persisted inverse");
                db.transaction([&]{db.saveDocument(actual);db.markUndo(entry.value("seq").toInteger(),true);});
            }
            {
                Store db(tmp.filePath("store"));auto actual=db.get("documents",pid);const auto entries=db.undoEntries(pid,true,false);
                require(entries.size()==1,"actual persisted redo");const auto entry=entries.first().toObject();
                require(Edit::replay(actual,entry.value("patch").toArray(),false)==0&&actual==after,"exact persisted forward");
                db.transaction([&]{db.saveDocument(actual);db.markUndo(entry.value("seq").toInteger(),false);});
            }
            for(const auto&k:keys){
                auto blocked=before;blocked[k]=k=="workRange"?QJsonValue(QJsonObject{{"inMs",0},{"outMs",100}}):
                    QJsonValue(QJsonArray{QJsonObject{{"id","held"}}});
                const auto saved=blocked;bool denied=false;try{Edit::apply(blocked,"assembleVideo",command);}catch(const std::exception&){denied=true;}
                require(denied&&blocked==saved,"nonempty project protection must deny native write");
            }
        }
        std::cout<<"PASS native assembly missing/null/empty project fields, nonempty guards, SQLite history/inverse/forward cold stores\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<'\n';return 1;}
}
