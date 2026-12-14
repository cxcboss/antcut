#define main unused_provider_rebuild_fixture_main
#include "provider_rebuild_actual.cpp"
#undef main
#include "legacyscoped.h"
#include <QCryptographicHash>
namespace {
QByteArray digest(const QString&p){QFile f(p);require(f.open(QIODevice::ReadOnly),"synthetic source");return QCryptographicHash::hash(f.readAll(),QCryptographicHash::Sha256).toHex();}
QString soundFixture(const QTemporaryDir&t,const QString&n,const QString&col,int hz){
 const auto p=t.filePath(n);
#ifdef Q_OS_WIN
 constexpr auto encoder="libopenh264";
#else
 constexpr auto encoder="libx264";
#endif
 require(QProcess::execute("ffmpeg",{"-nostdin","-v","error","-y","-f","lavfi","-i","color="+col+":s=320x180:r=25:d=3","-f","lavfi","-i",QString("sine=frequency=%1:sample_rate=48000:duration=3").arg(hz),"-t","3","-threads","1","-c:v",encoder,"-pix_fmt","yuv420p","-c:a","aac",p})==0,"real AV");
 return p;
}
void record(const QString&n,const QJsonObject&v){const auto dir=qEnvironmentVariable("ANTCUT_CAPTION_ENDPOINT_CAPTURE");if(dir.isEmpty())return;QFile f(QDir(dir).filePath(n));require(f.open(QIODevice::WriteOnly),"capture");f.write(QJsonDocument(v).toJson(QJsonDocument::Indented));}
QJsonObject plain(QJsonObject o){for(auto k:{"revision","updatedAt","openedAt"})o.remove(k);return o;}
QJsonObject runTurn(Studio&s,Store&db,const QString&pid,const QString&owner){require(s.send(owner),s.error());waitFor([&]{return terminal(jobFor(db,pid,owner));},"actual owner terminal");return jobFor(db,pid,owner);}
void actual(){
 QTemporaryDir t;require(t.isValid(),"isolated test");const auto a=soundFixture(t,"a.mp4","red",315),b=soundFixture(t,"b.mp4","blue",625);const auto ha=digest(a),hb=digest(b);const auto store=t.filePath("store");QString pid;QJsonObject final;
 {
 MediaEngine m;Studio s(store,&m);Store db(store);s.newProject("Independent text endpoint");pid=s.projectId();s.setActiveConnectionId("local");
 s.importUrls({QUrl::fromLocalFile(a),QUrl::fromLocalFile(b)});waitFor([&]{return s.timelineClips().size()==2&&!s.busy();},"real originals");
 s.perform("subtitle",{{"text","第一份资料"},{"startMs",300},{"durationMs",1100}});require(s.error().isEmpty(),"first actual manual subtitle");
 s.perform("subtitle",{{"text","旧编号"},{"startMs",3600},{"durationMs",1100}});require(s.error().isEmpty(),"second actual manual subtitle");
 auto current=[&]{return db.get("documents",pid);};const auto initial=current();
 QList<QString> captions;for(auto v:initial.value("clips").toArray())if(v.toObject().value("track")=="subtitle")captions.append(v.toObject().value("id").toString());require(captions.size()==2,"actual two native captions");
 auto exportTo=[&](const QString&n){const auto cap=qEnvironmentVariable("ANTCUT_CAPTION_ENDPOINT_CAPTURE");const auto p=cap.isEmpty()?t.filePath(n):QDir(cap).filePath(n);s.exportTo(QUrl::fromLocalFile(p));waitFor([&]{return QFileInfo(p).size()>0&&!m.exporting();},"actual A/V render");return p;};exportTo("before.mp4");
 const auto positive=[&](const QString&owner,const QString&id,const QString&literal,const QString&name){
  const auto before=current(),j=runTurn(s,db,pid,owner),after=current();record(name+".json",{{"owner",owner},{"before",before},{"after",after},{"job",j}});
  require(j.value("status")=="completed"&&j.value("outcomeVerified").toBool()&&j.value("analysis").toArray().isEmpty()&&after.value("revision").toInteger()==before.value("revision").toInteger()+1,"actual complete exact caption without source study");
  auto expected=before;QJsonArray rows;bool found=false;for(auto v:before.value("clips").toArray()){auto row=v.toObject();if(row.value("id")==id){require(!found,"target unique");found=true;row["text"]=literal;}rows.append(row);}expected["clips"]=rows;
  require(found&&plain(expected)==plain(after),"exact text only, both endpoints and all peers/format/assets");
  const auto steps=j.value("scopeBoundSteps").toArray();require(steps.size()==1&&db.hasRoundEdits(pid,j.value("id").toString()),"native single receipt");
  const auto step=steps.first().toObject(),receipt=db.get("scopedWriteReceipts",j.value("id").toString()+"/"+step.value("stepId").toString());
  require(step.value("command")==QJsonObject{{"type","subtitle"},{"clipId",id},{"text",literal}}&&receipt.value("targetId")==id&&receipt.value("beforeHash")==ScopeEvidence::snapshotHash(before)&&receipt.value("afterHash")==ScopeEvidence::snapshotHash(after),"true native row receipt");
 };
 positive("把第一条字幕文字变为「下午两点取件」，起始时刻和结束时刻保持不变。",captions[0],"下午两点取件","positive1");
 auto after1=current();
 positive("将第二行字幕更新为「核对编号42」，保持起点和终点，不重新转录原声。",captions[1],"核对编号42","positive2");
 auto after2=current();exportTo("after.mp4");
 s.undoRound();require(current().value("clips")==after1.value("clips"),"second exact undo");s.undoRound();require(current().value("clips")==initial.value("clips"),"first exact undo");s.redo();s.redo();require(current().value("clips")==after2.value("clips"),"exact redo");
 const auto badBefore=current();const auto bad=runTurn(s,db,pid,"第一条字幕变成「冲突文字」，第一条字幕保持原样。");require(bad.value("status")!="completed"&&!db.hasRoundEdits(pid,bad.value("id").toString())&&ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(badBefore),"contradictory hold zero write");record("negative.json",{{"job",bad},{"before",badBefore},{"after",current()}});
 // Existing auto reading duration remains automatic; an explicit incompatible
 // timing hold cannot silently change duration or materialize a new marker.
 s.perform("subtitle",{{"text","旧文"},{"startMs",5000}});require(s.error().isEmpty(),"actual automatic caption");
 const auto autoBefore=current();const auto aj=runTurn(s,db,pid,"第三条字幕变为「这是一个更长的自动阅读时间字幕」，起点和终点保持。");
 require(aj.value("status")!="completed"&&!db.hasRoundEdits(pid,aj.value("id").toString())&&ScopeEvidence::snapshotHash(current())==ScopeEvidence::snapshotHash(autoBefore),"automatic timing protected; no hidden marker write");
 record("auto-negative.json",{{"job",aj},{"before",autoBefore},{"after",current()}});s.undo();require(current().value("clips")==after2.value("clips"),"remove only test-added auto caption");final=current();
 }
 {MediaEngine m;Studio s(store,&m);Store db(store);s.openProject(pid);s.resumeAfterOpen();require(db.get("documents",pid).value("clips")==final.value("clips"),"cold exact retained texts");}
 require(digest(a)==ha&&digest(b)==hb,"source bytes unchanged");
 std::cout<<"FINITE_CAPTION_ENDPOINT_ACTUAL two exact native text-only receipts, original endpoints, real export, undo/redo, cold, negative automatic timing\n";
}
}
int main(int argc,char**argv){QGuiApplication app(argc,argv);app.setQuitOnLastWindowClosed(false);for(auto f:{"ANTCUT_TYPED_INTENT_ENABLE","ANTCUT_STRUCTURED_INTENT_ENABLE","ANTCUT_OWNER_ROUTE_ENABLE","ANTCUT_CLAUSE_AUTHORITY_ENABLE","ANTCUT_CREATIVE_DRAFT_ENABLE","ANTCUT_TARGET_ENABLE","ANTCUT_TYPED_SESSION_ENABLE"})qputenv(f,"0");try{actual();return 0;}catch(const std::exception&e){std::cerr<<"finite_caption_endpoint_actual: "<<e.what()<<"\n";return 1;}}
