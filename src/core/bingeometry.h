#pragma once
#include <QJsonObject>
#include <QJsonArray>
namespace Edit {
bool binGeometryAvailable();
// Independent full-document postcondition check; does not construct IDs or write.
bool proveBinGeometry(const QJsonObject &before,const QJsonArray &segments,const QJsonObject &geometry,const QJsonObject &actual);
// Host-internal, no raw command dispatch. The caller must independently bind
// owner authority, source bytes, job/project/revision and commit via one CAS.
// A successful return is only a validated in-memory shadow, not a write receipt.
QJsonObject prepareBinGeometry(const QJsonObject &before,const QJsonArray &segments,const QJsonObject &geometry);
}
