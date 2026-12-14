#include "provideropaquefinite.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QFile>
#include <iostream>
int main(int argc,char **argv){
    QCoreApplication app(argc,argv);
    try{
        QTemporaryDir dir;require(dir.isValid(),"fixture");
        QFile f(dir.filePath("synthetic-source.mov"));require(f.open(QIODevice::WriteOnly)&&f.write("synthetic identity")==18,"fixture bytes");f.close();
        const QString p="062646a7-f9f9-4d23-8ade-6939fcae28bb", a="fe668529-1e2a-4ad7-862d-bd72aae69da7",
          b="afea7add-f059-4da3-9fcc-c73188ebfd22", c="801baed8-67d7-4af2-af81-1350948fd8fe",
          d="6293898c-9fc0-4413-a07e-87089b6f381e";
        const QJsonObject asset{{"id",a},{"kind","video"},{"path",f.fileName()},{"durationMs",5000},{"hasAudio",true},{"contentSignature",analysisFileSignature(f.fileName())}};
        const QJsonObject peerAsset{{"id",b},{"kind","video"},{"path",f.fileName()},{"durationMs",7000},{"name","PEER_PRIVATE"}};
        const QJsonObject row{{"id",c},{"track","video"},{"assetId",a},{"startMs",0},{"inMs",0},{"durationMs",3000},{"sourceDurationMs",3000},{"speed",1},{"volume",1}};
        const QJsonObject peer{{"id",d},{"track","video"},{"assetId",b},{"startMs",3000},{"inMs",0},{"durationMs",3000},{"sourceDurationMs",3000},{"speed",1}};
        const QString unrelated="8ab2c395-b8cb-4a74-9b58-c7e01486bd29";
        const QJsonObject subtitle{{"id","subtitle-fixture"},{"track","subtitle"},{"startMs",0},{"durationMs",1000},{"text","OLD_CAPTION_PRIVATE"}};
        const QJsonObject doc{{"id",p},{"revision",1},{"assets",QJsonArray{asset,peerAsset}},{"clips",QJsonArray{row,peer,subtitle}}};
        for(const QString prompt:{QString("把第1段视频开头剪掉1秒"),QString("把第1段视频的音量设置为50%"),QString("把第一行字幕改成“")+unrelated+"”"}){
            const QString mid="turn-fixture",jid="job-fixture";
            auto bind=ScopeEvidence::bind(p,mid,prompt,doc);
            bind["exactLegacyPlan"]=LegacyScoped::compile(doc,prompt);bind["exactLegacyRequired"]=true;
            require(LegacyScoped::beforeMatches(bind,doc,prompt),"independent exact plan: "+prompt);
            QJsonObject job{{"id",jid},{"scope",p},{"projectId",p},{"messageId",mid},{"stage","plan"},{"prompt",prompt},{"scopeAtSend",bind}};
            QJsonObject req{{"prompt",prompt},{"project",doc},{"history","PRIVATE_HISTORY"},{"library","PRIVATE_LIBRARY"}};
            ProviderRequest::Context ctx{job,doc,{},false,true,false};ctx.ownerProjectVerified=true;
            const auto dispatch=ProviderOpaqueFinite::prepare(req,ctx,7);
            require(bool(dispatch.wire),"opaque dispatch");
            require(!ProviderRequest::project(req,ctx),"no generic fallback");
            const auto raw=dispatch.wire.envelope.value("payloadJson").toString();
            for(const auto &s:{p,a,b,c,d,f.fileName(),QString("PRIVATE_HISTORY"),QString("PRIVATE_LIBRARY"),QString("PEER_PRIVATE"),QString("OLD_CAPTION_PRIVATE")})
                require(!raw.contains(s),"no raw identity or private data");
            const auto payload=QJsonDocument::fromJson(raw.toUtf8()).object();
            require(payload.value("prompt")==prompt,"literal owner content unchanged");
            const auto wire=payload.value("project").toObject();
            const auto target=wire.value("clips").toArray().first().toObject();
            const auto alias=target.value("id").toString();
            require(wire.value("id").toString().startsWith("P")&&alias.startsWith("C")&&wire.value("clips").toArray().size()==1,"minimal rows");
            const auto again=ProviderOpaqueFinite::prepare(req,ctx,9);
            require(again.wire&&again.grant.alias!=alias,"distinct request aliases");
            auto proposal=bind.value("exactLegacyPlan").toObject().value("command").toObject();
            const auto expected=proposal;proposal["clipId"]=alias;QJsonArray resolved;
            auto grant=dispatch.grant;
            require(ProviderOpaqueFinite::resolve(grant,job,doc,7,QJsonArray{proposal},resolved)&&resolved==QJsonArray{expected},"strict alias to native exact command");
            require(!ProviderOpaqueFinite::resolve(grant,job,doc,7,QJsonArray{proposal},resolved)&&resolved.isEmpty(),"one-use grant");
            for(const auto &id:{c,d,QString("C2"),QString("A1"),QString("P1"),again.grant.alias}){
                auto wrong=proposal;wrong["clipId"]=id;grant=dispatch.grant;
                require(!ProviderOpaqueFinite::resolve(grant,job,doc,7,QJsonArray{wrong},resolved)&&resolved.isEmpty(),"unknown/raw/foreign no native command");
            }
            auto changed=doc;changed["revision"]=2;grant=dispatch.grant;
            require(!ProviderOpaqueFinite::resolve(grant,job,changed,7,QJsonArray{proposal},resolved)&&resolved.isEmpty(),"stale reconstruction zero native command");
            auto foreign=job;foreign["scope"]="foreign-project";grant=dispatch.grant;
            require(!ProviderOpaqueFinite::resolve(grant,foreign,doc,7,QJsonArray{proposal},resolved)&&resolved.isEmpty(),"foreign scope");
            grant=dispatch.grant;require(!ProviderOpaqueFinite::resolve(grant,job,doc,8,QJsonArray{proposal},resolved),"foreign epoch");
            auto wrong=proposal;wrong["type"]="setSpeed";grant=dispatch.grant;
            require(!ProviderOpaqueFinite::resolve(grant,job,doc,7,QJsonArray{wrong},resolved)&&resolved.isEmpty(),"unsupported type");
            wrong=proposal;wrong["assetId"]=again.grant.assetAlias;grant=dispatch.grant;
            require(!ProviderOpaqueFinite::resolve(grant,job,doc,7,QJsonArray{wrong},resolved),"extra structural field");
            grant=dispatch.grant;
            require(!ProviderOpaqueFinite::resolve(grant,job,doc,7,QJsonArray{proposal,proposal},resolved),"duplicate command");
            wrong=proposal;
            if(wrong.contains("volume"))wrong["volume"]=0.8;
            else if(wrong.contains("inMs"))wrong["inMs"]=999;
            else wrong["text"]="wrong";
            grant=dispatch.grant;require(!ProviderOpaqueFinite::resolve(grant,job,doc,7,QJsonArray{wrong},resolved),"semantic mismatch");
            auto invalid=ctx;invalid.currentBinding=false;
            require(!ProviderOpaqueFinite::prepare(req,invalid,7).wire,"unbound no send");
        }
        require(ProviderOpaqueFinite::containsPrivateIdentity(c,doc)&&!ProviderOpaqueFinite::containsPrivateIdentity(unrelated,doc),"actual identity only, no unrelated UUID rule");
        std::cout<<"opaque finite host contract passed\n";return 0;
    }catch(const std::exception &e){std::cerr<<e.what()<<"\n";return 1;}
}
