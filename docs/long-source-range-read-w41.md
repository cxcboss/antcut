# W41 local long-source range read (default off)

Exact source base b82b36b3b4c629d0024aec5d870f1b31138158e7.
Source-only implementation; this change has not been compiled or run.

Enable the existing native long/source-understanding gates plus
ANTCUT_LONG_SOURCE_RANGE_READ_ENABLE=1. The narrow native operator entry is
Studio::queryLongSourceRange(assetId, startMs, endMs), then observe
sourceRecognitionChanged and Studio::longSourceRangeView(). Explicit
cancelLongSourceRange() invalidates the pending or retained result.
No QML control has been added; no chat routing, provider, planning or
native edit authority is implemented. This is a callable local query seam,
not yet an end-user GUI.

One imported current video asset and one exact original half-open 1–120000 ms
interval, anywhere inside real source duration. The historical native
recognition must be a successful finished run with exact owner/route,
sealed original/resume grant, unchanged historical document (except openedAt),
partition and current selected receipts. A new invocation independently
uses the selected row's current native object, asynchronous full held SHA,
current native project/route/effective configuration and exact selected range.
No historical producer authority is restarted. No database writes, chat
records or jobs. Current slice uses the existing catalogue reference query
and BP/Slice projection, only selected receipt raw refs. Result is local
in memory, carries no native file or receipt IDs, no write authority, no
speech, no continuous/global coverage assertion. Result rechecks current
doc/route/catalog/state/index/held object and immutable selected receipts.
Cancellation, replaced reads and route/project changes revoke it; cold open
requires explicit new invocation.

New actual companion CTest: long_source_native_range_actual, same isolated
real 610s VFR native recognition fixture as existing long mode; new local
query checks cross-chunk 595000–608000, late 600000–610000, no-sample
interval, invalid/path selection, missing selected receipt, cancel, cold
read, same-byte foreign project, route ABA and selected same-size/mtime
source drift. Model route is local fixture only, as in existing long native
tests; no new actual provider queries. Existing long test stays separate.
No compile or actual run requested during this source-only assignment.
