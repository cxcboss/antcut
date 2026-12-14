#include "common.h"
#include "normaldraftintentdispatch.h"
#include <QCoreApplication>
#include <iostream>
namespace P=NormalDraftIntentProposal;
namespace D=NormalDraftIntentDispatch;
int main(int argc,char**argv){
    QCoreApplication app(argc,argv);try{
        const QJsonObject row{{"id","fixture-native-video-id"},{"kind","video"},{"durationMs",4000},
            {"imported",true},{"name","fixture-native-video-name"},{"path","/tmp/fixture-video.mp4"}};
        const QJsonObject doc{{"id","fixture-private-project-id"},{"name","fixture-private-project-name"},{"revision",1},
            {"assets",QJsonArray{row}},{"clips",QJsonArray{}}};
        const QJsonObject job{{"id","fixture-private-job-id"},{"messageId","fixture-private-owner-id"}};
        const QJsonObject config{{"kind","api"},{"endpoint","http://127.0.0.1:17777/v1"},{"model","fixture"}};
        const QString approved="Arrange a short editable sequence.";
        auto projected=SelectionIntentProposal::freeze(approved,doc,{"fixture-native-video-id"});
        auto wire=NormalDraftIntentWire::project(projected.wire);
        bool live=true;auto current=[&]{return live;};
        auto packet=D::packet(wire,approved,doc,job,config,current);
        require(packet.value("op")=="normalDraftIntentProposal"&&packet.value("projectionApproval").isObject(),"exact private envelope adapter");
        const auto envelope=packet.value("providerEnvelope").toObject(),approval=packet.value("projectionApproval").toObject();
        require(approval.value("payloadSha256")==envelope.value("sha256")&&approval.value("writeAuthority")==false&&
            approval.value("projectedTextSha256")==QString::fromLatin1(QCryptographicHash::hash(approved.toUtf8(),QCryptographicHash::Sha256).toHex()),
            "exact approved projected bytes, not original raw native owner turn");
        require(D::packet(wire,"Changed text.",doc,job,config,current).isEmpty(),"not independently approved");
        require(D::packet(wire,approved,doc,job,QJsonObject{{"kind","api"},{"endpoint","https://example.invalid"},{"model","fixture"}},current).isEmpty(),"local only");
        // A native stale/private identity may exist only in the later job,
        // independent of the original private-prompt projection. Final
        // host marker validation still rejects it.
        auto privateWire=wire;auto privateText=QStringLiteral("Arrange fixture-private-job-id.");
        privateWire["intentText"]=privateText;
        require(D::packet(privateWire,privateText,doc,job,config,current).isEmpty(),"final native job marker rejected");
        live=false;require(D::packet(wire,approved,doc,job,config,current).isEmpty(),"revoked host");
        std::cout<<"NORMAL_DRAFT_INTENT_DISPATCH_PURE_ONLY\n";return 0;
    }catch(const std::exception&e){std::cerr<<e.what()<<"\n";return 1;}
}
