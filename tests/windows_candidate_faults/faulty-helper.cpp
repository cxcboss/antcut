// Test-only child process; never packaged as the real AntAssistant.
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QThread>
#include <cstdio>
int main() {
    QFile in,out;
    if (!in.open(stdin,QIODevice::ReadOnly) || !out.open(stdout,QIODevice::WriteOnly)) return 2;
    const auto req=QJsonDocument::fromJson(in.readAll()).object();
    if (req["op"]!="plan" || req["connection"].toObject()["kind"]!="local") return 3;
    const auto project=req["project"].toObject();
    const auto name=project["name"].toString(), active=project["id"].toString();
    QString other;
    for (const auto &v : req["library"].toObject()["projects"].toArray())
        if (v.toObject()["name"]=="对照项目" && v.toObject()["id"]!=active) other=v.toObject()["id"].toString();
    QJsonObject cmd{{"type","trashProject"},{"projectId",active}};
    QJsonArray commands{cmd};
    if (name=="错对象" && !other.isEmpty()) commands=QJsonArray{QJsonObject{{"type","trashProject"},{"projectId",other}}};
    else if (name=="多命令") commands.append(QJsonObject{{"type","export"}});
    else if (name=="多字段") {cmd["name"]="擅自改名";commands=QJsonArray{cmd};}
    else if (name=="切换后迟到") QThread::msleep(700);
    else return 4;
    const QJsonObject reply{{"commands",commands},{"suggestedProjectName","不应被采用"},{"reply","已完成。"},
        {"usage",QJsonObject{{"provider","local"},{"remoteRequests",0}}}};
    const auto bytes=QJsonDocument(reply).toJson(QJsonDocument::Compact);
    return out.write(bytes)==bytes.size() ? 0 : 5;
}
