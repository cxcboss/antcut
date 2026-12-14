// Unregistered source-only test; no provider, Store or media execution.
#define main recognized_creative_pure_fixture_main
#include "recognized_creative_contract_unit.cpp"
#undef main
#include "recognizedcreativeowner.h"
#include "recognizedcreativewire.h"
#include "assistant/windows/recognizedcreativecodec.h"
namespace O=RecognizedCreativeOwner;
namespace W=RecognizedCreativeCodec;
int main(){
    try{
        const QString text="把这些素材剪成一条短片，分别选择入口、街巷各2秒的镜头，入口在街巷之前，成片时长4秒，不添加字幕，不导出";
        QJsonObject owner{{"id","fixture-owner"},{"role","user"},{"text",text}};
        const auto d=doc(),certificate=O::compile(owner,d,sha(u'a'));
        check(!O::enabled(),"new semantic routing remains disabled");
        check(ProviderWholeScope::recognizedSemanticAttempt(text),"semantic claim reserved");
        check(ProviderWholeScope::recognizedSemanticAttempt(QStringLiteral("删除原片，")+text),
            "malformed mixed claim remains deny-only reserved");
        check(!certificate.isEmpty()&&O::current(certificate,owner,d,sha(u'a')),"parsed semantic slot owner certificate");
        const auto brief=certificate.value("brief").toObject();
        check(brief.value("slots").toArray().size()==2&&brief.value("before").toArray().size()==1,"actual parsed order");
        auto changed=d;changed["revision"]=5;check(!O::current(certificate,owner,changed,sha(u'a')),"revision exact");
        check(!O::current(certificate,owner,d,sha(u'b')),"destination exact");
        for(const auto&s:QStringList{"，再添加配乐","，导出","，删除原片","，修改分辨率"}){
            auto bad=owner;bad["text"]=text+s;check(O::compile(bad,d,sha(u'a')).isEmpty(),"unbound requested action cannot vanish");
        }
        const auto candidate=plan(true),review=reviewResult(false);
        check(W::validate(candidate,planNonce,false)==candidate,"planner worker shape");
        check(W::validate(review,reviewNonce,true)==review,"review worker shape");
        check(W::validate(candidate,reviewNonce,false).isEmpty(),"dispatch nonce");
        check(W::validate(mutate(candidate,0,"unknown","export"),planNonce,false).isEmpty(),"extra output");
        check(W::validate(mutate(candidate,0,"durationMs",2.5),planNonce,false).isEmpty(),"fractional time");
        check(W::validate(mutate(candidate,0,"evidenceUses",QJsonArray{}),planNonce,false).isEmpty(),"empty evidence");
        const QJsonObject route{{"version",1},{"kind","api"},{"endpoint","https://example.invalid/v1"},{"model","synthetic-model"}};
        const QJsonObject conn{{"kind","api"},{"endpoint","https://example.invalid/v1"},{"model","synthetic-model"},{"sessionId",planNonce}};
        const auto wireCert=O::compile(owner,d,SourceUnderstandingCatalog::hash(route));
        check(!wireCert.isEmpty(),"wire owner proof");
        owner["recognizedCreativeOwner"]=wireCert;
        const auto f=C::Frozen::freeze(d,wireCert.value("hard").toObject(),wireCert.value("brief").toObject(),projection(),
            {{sourceA,sha(u'a')},{sourceB,sha(u'b')}},sourceProofs(),planNonce,{});
        QJsonObject job{{"projectId",d.value("id")},{"scope",d.value("id")},{"messageId",owner.value("id")},
            {"id","fixture-job"},{"status","running"},{"stage","plan"},{"wantsExport",false},{"recognizedCreativeOwner",wireCert}};
        const auto live=[](){return true;};const auto stale=[](){return false;};
        const auto request=RecognizedCreativeWire::planner(f,wireCert,owner,d,job,route,conn,live);
        check(request.value("op")=="recognizedCreativePlan"&&!request.contains("prompt"),"opaque distinct production envelope");
        check(RecognizedCreativeWire::planner(f,wireCert,owner,d,job,route,conn,stale).isEmpty(),"no stale launch");
        auto wrongSession=conn;wrongSession["sessionId"]=reviewNonce;
        check(RecognizedCreativeWire::planner(f,wireCert,owner,d,job,route,wrongSession,live).isEmpty(),"no reused review session");
        auto wrong=job;wrong["recognizedCreativeOwner"]=QJsonObject{};
        check(RecognizedCreativeWire::planner(f,wireCert,owner,d,wrong,route,conn,live).isEmpty(),"no forged marker launch");
        return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
