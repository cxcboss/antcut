#pragma once
#include "manualsavedoutputmac.h"

#ifdef Q_OS_MACOS
namespace ManualSavedOutputMac {
// A fresh, isolated pair per decision. No file path, owned media, or UI crosses
// this boundary. consume runs on the capture worker (borrow rules above).
// matches runs once on the GUI thread after Studio's SnapshotObserved claim;
// compare only this run's finalized digest/size, decoded audio and picture
// samples and timing. No I/O, event pumping, or asynchronous work here.
// Empty functions mean unavailable; they must not prevent ordinary export.
struct Inspection {
    Consumer consume;
    std::function<bool(const Result &)> matches;
};
Inspection makeInspection() noexcept;
} // namespace ManualSavedOutputMac
#endif
