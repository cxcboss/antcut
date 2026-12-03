#pragma once
#include <functional>

class QObject;
void observeReducedMotion(QObject *owner, std::function<void(bool)> changed);
