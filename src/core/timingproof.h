#pragma once
#include <QJsonObject>

// Internal shadow planner. This is deliberately NOT an Edit::apply command,
// model tool, authority grant, or commit. The future host must bind the exact
// owner/current document and source evidence, then independently validate and
// publish the complete shadow via its existing atomic CAS/receipt mechanism.
namespace TimingProof {
QJsonObject prepare(const QJsonObject &before, const QJsonObject &ownerRequest);
bool verify(const QJsonObject &before, const QJsonObject &ownerRequest, const QJsonObject &after);
}
