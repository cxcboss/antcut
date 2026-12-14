#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <iostream>
#include <iterator>
#include "localplan.h"
int main(){
    std::string s((std::istreambuf_iterator<char>(std::cin)), {});
    auto r=QJsonDocument::fromJson(QByteArray::fromStdString(s)).object();
    if(r.value("op")!="plan" || r.value("connection").toObject().value("kind")!="local")return 2;
    const auto cmds=WindowsLocalPlan::clipCommands(r["prompt"].toString(),r);
    std::cout<<QJsonDocument(QJsonObject{{"commands",cmds}}).toJson(QJsonDocument::Compact).constData()<<"\n";
}
