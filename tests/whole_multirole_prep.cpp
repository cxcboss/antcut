#include "wholemultiroleprep.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <iostream>
using namespace WholeMultirolePrep;
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);
    try{
        int count=0;
        auto check=[&](bool v,const char*m){if(!v)throw std::runtime_error(m);++count;};
        QTemporaryDir tmp;check(tmp.isValid(),"temporary fixture");
        auto doc=Edit::newDocument("Synthetic multi-role");
        QJsonArray assets;QJsonObject sources;
        const QByteArray srt="1\n00:00:00,700 --> 00:00:01,800\nFirst line\n\n2\n00:00:01,400 --> 00:00:02,900\nSecond line\n\n";
        auto sha=[](const QByteArray&b){return QCryptographicHash::hash(b,QCryptographicHash::Sha256);};
        auto make=[&](QString id,QString file,QString kind,QString role,qint64 duration,double fps,QByteArray bytes,qint64 lo,qint64 hi){
            const auto path=tmp.filePath(file);QFile f(path);check(f.open(QIODevice::WriteOnly)&&f.write(bytes)==bytes.size(),"fixture bytes");f.close();
            const auto digest=QString::fromLatin1(sha(bytes).toHex());
            QJsonObject row{{"id",id},{"kind",kind},{"path",path},{"name",id},{"durationMs",duration},{"fps",fps},{"imported",true},{"contentId",digest},{"size",bytes.size()}};
            assets.append(row);
            if(!role.isEmpty())sources[id]=QJsonObject{{"role",role},{"rowHash",SourceUnderstanding::hash(row)},{"sha256",digest},
                {"ranges",QJsonArray{QJsonObject{{"startMs",lo},{"endMs",hi}}}}};
        };
        make("p1","p1.mov","video","picture",6000,24,"synthetic visual A",900,2400);
        make("p2","p2.mov","video","picture",6000,60,"synthetic visual B",200,1700);
        make("wav","voice.wav","audio","audio",4000,0,"synthetic WAV bytes",0,3000);
        make("srt","title.srt","subtitle","text",0,0,srt,0,3000);
        make("peer","peer.mov","video",{},7000,120,"untouched peer",0,0);
        doc["assets"]=assets;
        const auto before=doc;
        auto grant=QJsonObject{{"version",1},{"project",doc["id"]},{"job","job"},{"turn","turn"},{"ownerHash",ScopeEvidence::promptHash("synthetic owner")},
            {"epoch","1"},{"revision",doc["revision"]},{"beforeHash",ScopeEvidence::snapshotHash(doc)},{"sources",sources},
            {"picture",QJsonArray{QJsonObject{{"assetId","p1"},{"startMs",0},{"inMs",900},{"durationMs",1500}},
                QJsonObject{{"assetId","p2"},{"startMs",1500},{"inMs",200},{"durationMs",1500}}}},
            {"audio",QJsonObject{{"assetId","wav"},{"track","voice"},{"startMs",0},{"inMs",0},{"durationMs",3000},{"volume",0.65}}},
            {"text",QJsonObject{{"assetId","srt"},{"pairedAudioAssetId","wav"},{"offsetMs",0}}}};
        auto ownerSeal=grant;bool live=true;
        const auto read=[&](const QJsonObject&row){QFile f(row["path"].toString());if(!f.open(QIODevice::ReadOnly))return QByteArray{};return sha(f.readAll());};
        Hooks hooks{[&](const QJsonObject&g,const QJsonObject&d){return live&&g==ownerSeal&&g["beforeHash"]==ScopeEvidence::snapshotHash(d);},read};
        const Binding b{doc["id"].toString(),"srt",sources["srt"].toObject()["rowHash"].toString(),1,sha(srt)};
        const auto parsed=parse(srt,b,[](const Binding&){return Currentness::Current;});
        check(parsed.status==Status::Ok&&parsed.receipt.has_value(),"real typed timed text receipt");
        const auto run=[&](){return prepare(doc,grant,*parsed.receipt,hooks);};
        auto good=run();check(bool(good),"native preparation");
        check(doc==before&&good.shadow["revision"]==before["revision"]&&good.shadow.value("assets").toArray()==assets,"untouched public input, revision and peer asset");
        const auto rows=good.shadow["clips"].toArray();
        check(rows.size()==5&&good.shadow["fps"]==60,"only selected visual fps, all roles");
        check(rows.at(0).toObject()["inMs"]==900&&rows.at(1).toObject()["startMs"]==1500&&rows.at(1).toObject()["inMs"]==200,"ordered actual picture rows");
        auto audio=rows.at(2).toObject();check(audio["assetId"]=="wav"&&audio["track"]=="voice"&&audio["startMs"]==0&&audio["inMs"]==0&&audio["durationMs"]==3000&&audio["volume"]==0.65,"native full WAV gain/clock");
        check(rows.at(3).toObject()["startMs"]==700&&rows.at(4).toObject()["startMs"]==1400&&rows.at(4).toObject()["durationMs"]==1500&&rows.at(4).toObject()["text"]=="Second line","native exact authored absolute overlap");
        check(good.sourceAssociations.size()==2&&good.sourceAssociations.value(rows.at(3).toObject()["id"].toString()).toObject()["pairedAudioAssetId"]=="wav","private authored identity association");
        const auto pristine=grant;
        auto alt=grant["audio"].toObject();alt["track"]="audio";grant["audio"]=alt;ownerSeal=grant;
        auto ordinary=run();check(bool(ordinary)&&ordinary.shadow["clips"].toArray().at(2).toObject()["track"]=="audio","explicit ordinary audio role");
        grant=ownerSeal=pristine;
        auto reject=[&](QJsonObject changed,const char*m){grant=ownerSeal=changed;check(!run(),m);grant=ownerSeal=pristine;check(doc==before,"failed preparation untouched");};
        auto change=[&](const char*k,const char*field,QJsonValue value){auto changed=pristine;auto nested=changed[k].toObject();nested[field]=value;changed[k]=nested;return changed;};
        reject(change("text","offsetMs",1),"nonzero mapping");
        reject(change("text","pairedAudioAssetId","peer"),"no association");
        reject(change("audio","durationMs",2999),"not full interval");
        reject(change("audio","track","video"),"extra role");
        reject(change("audio","assetId","peer"),"wrong source");
        auto invalid=pristine;auto p=invalid["picture"].toArray();auto second=p[1].toObject();second["startMs"]=1501;p[1]=second;invalid["picture"]=p;reject(invalid,"gap");
        invalid=pristine;p=invalid["picture"].toArray();second=p[1].toObject();second["durationMs"]=500;p[1]=second;invalid["picture"]=p;
        auto shortAudio=invalid["audio"].toObject();shortAudio["durationMs"]=2000;invalid["audio"]=shortAudio;reject(invalid,"SRT out of full output");
        invalid=pristine;auto ss=invalid["sources"].toObject();ss.remove("wav");invalid["sources"]=ss;reject(invalid,"missing source");
        invalid=pristine;ss=invalid["sources"].toObject();ss["peer"]=ss["p1"];invalid["sources"]=ss;reject(invalid,"extra source");
        invalid=pristine;ss=invalid["sources"].toObject();auto badRow=ss["p1"].toObject();badRow["rowHash"]=ScopeEvidence::promptHash("different row");ss["p1"]=badRow;invalid["sources"]=ss;reject(invalid,"source row mismatch");
        invalid=pristine;auto a=assets.at(2).toObject();a["durationMs"]=2999;auto changedAssets=assets;changedAssets[2]=a;doc["assets"]=changedAssets;
        ss=invalid["sources"].toObject();auto sa=ss["wav"].toObject();sa["rowHash"]=SourceUnderstanding::hash(a);ss["wav"]=sa;invalid["sources"]=ss;invalid["beforeHash"]=ScopeEvidence::snapshotHash(doc);
        grant=ownerSeal=invalid;check(!run(),"audio nominal shorter than requested");doc=before;grant=ownerSeal=pristine;
        doc["clips"]=QJsonArray{rows.at(0)};grant["beforeHash"]=ScopeEvidence::snapshotHash(doc);ownerSeal=grant;check(!run(),"protected existing timeline");doc=before;grant=ownerSeal=pristine;
        live=false;check(!run(),"stale owner");live=true;
        invalid=pristine;invalid["epoch"]="2";reject(invalid,"receipt generation mismatch");
        QFile f(assets.at(2).toObject()["path"].toString());check(f.open(QIODevice::WriteOnly|QIODevice::Truncate)&&f.write("changed source bytes")==20,"changed source");f.close();check(!run(),"physical source hash changed despite preserved row");
        check(doc==before,"final document identical");
        std::cout<<count<<" assertions passed\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
