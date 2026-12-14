// Independent actual native import + split + typed ordinal gain parity.
// Uses synthetic local sources only; no live provider, no existing user data.
#define main previous_chat_routing_main
#include "chat_routing.cpp"
#undef main
#include "typedintent.h"
#include "core/store.h"
#include "core/edits.h"
#include <QCryptographicHash>
#include <QFile>
#include <QDir>
#include <iostream>

namespace {
QString formatFixtureHash(const QString &p){
    QFile f(p);require(f.open(QIODevice::ReadOnly),"source file unavailable");
    QCryptographicHash h(QCryptographicHash::Sha256);require(h.addData(&f),"source hash failed");
    return QString::fromLatin1(h.result().toHex());
}
QJsonObject formatFixtureRow(const QJsonObject &d,int i){return d.value("clips").toArray().at(i).toObject();}
}
int main(int argc,char **argv){
    QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);
    qputenv("ANTCUT_TYPED_INTENT_ENABLE","1");qputenv("ANTCUT_STRUCTURED_INTENT_ENABLE","1");
    qputenv("ANTCUT_CLAUSE_AUTHORITY_ENABLE","1");qputenv("ANTCUT_OWNER_ROUTE_ENABLE","1");
    qputenv("ANTCUT_CREATIVE_DRAFT_ENABLE","0");qputenv("ANTCUT_TARGET_ENABLE","0");
    qputenv("ANTCUT_READ_EVIDENCE_SELECTION_ENABLE","0");qputenv("ANTCUT_TYPED_SESSION_ENABLE","0");
    try{
        require(TypedIntent::enabled(),"typed host pilot missing");
        QTemporaryDir tmp;require(tmp.isValid(),"private scratch unavailable");
        QStringList paths,hashes;
#ifdef Q_OS_WIN
        constexpr auto encoder="libopenh264";
#else
        constexpr auto encoder="libx264";
#endif
        for(int i=0;i<2;++i){
            const auto p=tmp.filePath(QString("format-native-%1.mp4").arg(i));
            require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-f","lavfi","-i",
                QString("color=%1:s=160x90:r=25:d=2").arg(i?"blue":"cyan"),"-f","lavfi","-i",
                QString("sine=frequency=%1:sample_rate=48000:duration=2").arg(350+100*i),
                "-threads","1","-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac","-t","2",p})==0,"synthetic MP4 creation failed");
            paths.append(p);hashes.append(formatFixtureHash(p));
        }
        const auto root=tmp.filePath("studio");QDir().mkpath(root);
        MediaEngine media;Studio studio(root,&media);Store db(root);
        studio.newProject("native optional format defaults");studio.setActiveConnectionId("local");
        QVariantList urls;for(const auto &p:paths)urls.append(QUrl::fromLocalFile(p));
        studio.importUrls(urls);
        const auto pid=studio.projectId();
        awaitCondition(studio,[&]{return db.get("documents",pid).value("clips").toArray().size()==2&&!studio.busy();});
        const auto imported=db.get("documents",pid);
        require(imported.contains("formatManual")&&imported.value("formatManual").isNull()&&
                !imported.contains("fpsAutomatic")&&imported.value("fps")==25,"fixture must preserve native first-import null/default shape");
        const auto second=formatFixtureRow(imported,1);const auto id=second.value("id").toString();
        const auto length=second.value("durationMs").toInteger();
        require(length>1000&&second.value("volume")==1,"native source range/gain missing");
        studio.perform("split",{{"clipId",id},{"atMs",second.value("startMs").toInteger()+1000}});
        const auto before=db.get("documents",pid);
        require(before.value("clips").toArray().size()==3&&formatFixtureRow(before,1).value("id")==id&&
            formatFixtureRow(before,2).value("inMs").toInteger()==second.value("inMs").toInteger()+1000,"native split did not retain exact target ordinal");
        require(before.value("formatManual").isNull()&&before.value("fps")==25,"native split altered format defaults");
        studio.setSelectedClipId(formatFixtureRow(before,0).value("id").toString());
        const auto prompt=QStringLiteral("把第2个视频静音");
        const auto preflight=TypedIntent::freeze(prompt,before,"independent-format-native-preflight",{},0,{},false);
        require(preflight.value("state")=="bound","typed ordinal native null preflight refused: "+preflight.value("reason").toString());
        const auto nReceipts=db.count("typedIntentReceipts");
        require(studio.send(prompt),studio.error());
        QJsonObject job;
        awaitCondition(studio,[&]{
            for(auto v:db.list("jobs")){
                const auto j=v.toObject();
                if(j.value("projectId")==pid&&j.value("prompt")==prompt){job=j;break;}
            }
            return QStringList{"completed","awaiting_input","failed","cancelled"}.contains(job.value("status").toString());
        });
        require(job.value("status")=="completed"&&job.value("typedIntentKey").isString()&&
            job.value("scopeBoundSteps").toArray().isEmpty(),"lawful exact mute must use typed native proof, not legacy fallback");
        const auto after=db.get("documents",pid);
        auto expectedClips=before.value("clips").toArray();auto expected=formatFixtureRow(before,1);
        expected["volume"]=0; // same native explicit gain command
        expectedClips[1]=expected;
        require(after.value("clips")==expectedClips&&after.value("assets")==before.value("assets")&&
            after.value("formatManual")==before.value("formatManual")&&
            after.value("fpsAutomatic")==before.value("fpsAutomatic")&&after.value("fps")==before.value("fps")&&
            after.value("revision").toInteger()==before.value("revision").toInteger()+1,"typed mute changed protected native state");
        const auto commands=job.value("commands").toArray();require(commands.size()==1,"expected single typed step");
        const auto c=commands.first().toObject();const auto sid=job.value("id").toString()+"/"+c.value("stepId").toString();
        const auto r=db.get("typedIntentReceipts",sid);
        require(c.value("type")=="volume"&&c.value("clipId")==id&&c.value("volume")==0&&
            db.count("typedIntentReceipts")==nReceipts+1&&db.applied(sid)&&db.applied("delta/"+pid+"/"+sid)&&
            r.value("before_hash")==TypedIntent::fingerprint(before)&&r.value("after_hash")==TypedIntent::fingerprint(after)&&
            db.hasRoundEdits(pid,job.value("id").toString()),"typed atomic native receipt mismatch");
        studio.undo();require(db.get("documents",pid).value("clips")==before.value("clips"),"native undo failed");
        studio.redo();require(db.get("documents",pid).value("clips")==after.value("clips"),"native redo failed");
        for(qsizetype i=0;i<paths.size();++i)require(formatFixtureHash(paths[i])==hashes[i],"source bytes changed");
        std::cout<<"native first-import null format flags / exact typed ordinal mute / receipt / undo redo PASS\n";return 0;
    }catch(const std::exception&e){std::cerr<<"typed_native_format_flags_flow: "<<e.what()<<"\n";return 1;}
}
