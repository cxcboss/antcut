# W40 long-source B1a native owner and worker boundary (source only)

Exact source base W39 1a2b78404949f21cb25193446737a3bb81658d80,
tree bca62254cb0a9ff3df3c3611933dbcb99459e3df. Stage A actual
pure queue contract already passed independently. This tranche only
adds host-private source boundary and synthetic Store fixture,
no production UI, live dispatch, worker, CMake, media reads, or network.
Both ANTCUT_LONG_SOURCE_RECOGNITION_ENABLE and
ANTCUT_LONG_SOURCE_NATIVE_B1_ENABLE must be 1 even for this boundary.
Do not expose a user start action until B1b is complete and qualified.

## B1 contract and scope
- Explicit separate owner action, visual-only, exactly one video stream,
  no audio or other streams, zero clock origin; attached picture,
  unknown offsets, duration mismatch, multi-audio/video, etc. explicitly
  unsupported. Audio/48k/multistream producer is a distinct B2 follow-up;
  never label no-audio based on import metadata or guessed track selection.
- Bounded opt-in default policy, not a blanket duration cap increase:
  30s chunks, nonoverlap 5s sample windows midpoint, single worker/decoder
  thread, <=660s per video/720s aggregate, <=24 chunks, <=144 actual planned
  sample points, <=96 reserved worst-case POSTs and <=1GiB aggregate video
  bytes, <=8 imported rows. Non-video counted unsupported separately.
  Owner preview shows exact real aggregate planned counts and provider
  host/vision model; no hidden asset names, IDs, digests or file paths.
  Unqualified actual video stream is unsupported, not processed.
- Existing SourceRecognitionView legacy eligible() still <=600s and
  currentQueue fallback can find any owner sourceUnderstandingQueue. B1b
  must explicitly reject native-long marker in legacy load/fallback and
  route native-long job ahead of legacy beginning. Preserve <=600s legacy
  route and old flags unchanged. New separate pointer/progress namespace,
  no call to old SourceRecognitionView::remember. Existing source compose
  and W37 material-read/whole-plan consumers cannot borrow long evidence
  until their own independently qualified current pointer/profile integration.

## Native owner boundary
Studio preview action should:
1. Require actual current project, no busy/legacy or long active owner,
   actual saved selected recognition route. Build metadata-only inventory
   for all imported video rows, exact row hashes, actual file sizes,
   strong physical stamps and analysis signatures (local background
   worker; no media decode, hash, provider at preview).
2. Mint process-local random token; invoke prepare with actual inventory.
   Show explicit visual/no-audio scope and exact aggregate capacity.
   Confirm requires second fresh actual metadata inventory, same doc,
   route, exact preview/token/generation, no busy switch. Discard preview
   at any UI change/close; no retry without new owner action.
3. Native recordMessage(ownerRecord) and freeze private proof together
   in same Store transaction. Then createQueue uses validated Stage A
   atomic original/owner envelope. Link message+separate pointer inside
   next Store transaction, via existing recordMessage and rememberLinked;
   crash gap uses existing generic recovery for not_committed marker,
   never reconstruct a live owner. No bare model-created marker accepted.
4. Resume only latest paused native-long queue, new explicit owner ID,
   current same doc/revision/stamps/route/budget and original immutable
   native + Stage A proof, exact queue generation, retained budget;
   fresh physical file SHA at worker start. Progress uses only recorded
   durable header/pointer/coverage counts and explicitly labels sample
   points/recorded_not_rechecked. Show total predicted chunk count,
   complete/partial/unknown/queued/running/failed/interrupted/unbound/
   unsupported, captured vs planned points, unsupported non-video,
   consumed/cap POSTs. Never miscount terminal unknown or unsupported
   as semantic evidence or all source complete. Resume enabled only
   when next pending ordinal worst-case reservation fits remaining budget,
   still independent real owner/worker check.

## B1b worker integration plan
- Studio copies exact native owner marker+preview fingerprint to job in
  analysisOnly dispatcher; native long marker on either job or owner
  claims this isolated route exclusively, invalid marker/flag fails,
  no fallback to legacy analysis/AI edit. Retain current queue crash
  recovery and cancellation epoch/token; source-only worker current
  callback also verifies ProjectRoute::jobValid, exact activeJobs/epoch,
  project/selected connection/model, helper/probe identity, no generic
  commands/attachments/source paths, no export/edit. Set exact
  analysisAssetId per source in saved job before worker admission.
- One actual staged read-only source for all chunks of that asset.
  Reuse existing ManualUnderstandingWork/copyUnderstandingSource
  logic (5GiB disk reserve, bounded bytes, strong stamps) plus held
  native original and stage object handles; retain across chunk tasks,
  cancels and posthash thread, destroy private staging only after worker
  completion. Actual SHA original + stage and actual helper/probe/
  optional Windows visual decoder runtime digests/stamps before
  first lease. Use trusted local SourceProfileProbe::inspect once
  on staged bytes, independently reconstruct profile (the actual probe
  binary hash must match report fingerprint and observed version);
  exact stream/timebase/zero-origin, no claim CFR or VFR from declared
  container rates. If probe unsupported, call C::unsupported before
  any reservation/post, advance independent source with truthful state.
- admitWorker derives source profile independently from report/pins,
  not self-certification. Session binds all exact plans and owns only
  next missing ordinal. Reserve/debit before any provider operation.
  Existing launchWorker helper request op analyze, multimodalEvidenceVersion1,
  staged path, assetKind video, sourceRanges=exact leased half-open range,
  durationMs=actual whole source duration, sampling=exact activePlan
  sampling, opaque source/profile key, private staging cache. No raw
  other source, ASR or asset/project IDs to visual model; rely on existing
  helper request projection and native receipt verification, not new
  generic adapter. B1 may keep path only in private helper as existing.
- Call existing understoodVisualCurrent (same helper/provenance/schema/
  decoded JPEG identity/rational PTS/sample windows) and existing
  MultimodalEvidence::build on exact actual range. No audio returns
  exact no_audio_track receipt; never claim semantic coverage across
  unsampled time. Independent actual helper output partial/no samples
  remains partial/unknown; failed POST/invalid schema no auto retry
  except already existing bounded admitted helper retry. Mark failed
  and pause owner; subsequent new owner only missing uncommitted
  ordinal with retained budget.
- Before *every* actual chunk publication run full original+staged SHA
  and actual runtime byte proof on worker, compare FinalProof against
  initial held proof and check held stamps/current owner/epoch again.
  Keep full hash correctness even if expensive; optimize separately
  only after actual measured resource proof. Save immutable raw ref
  via existing SourceAnalysis::save, canonical U::publish, C::ProducerProof
  exact lease token/source/profile/config/plan/helper/probe actual;
  Session phase fusion and commit with final current callback. Staged
  bytes never restaged between chunks. At final source completion do
  final actual held proof then release staging and advance next asset;
  no dangling worker callback on cold/open/cancel. Generic pause/interrupt
  retires only matching lease and never refunds untrusted POST.
- Do not change existing source audio cache or legacy runtime proof to
  enable this. Separate B2 independently qualifies configured ASR,
  actual exact chunk original PCM/PTS ranges and runtime receipt;
  48k/local kinds/multiple streams not qualified in B1.

## Synthetic boundary fixture (not run)
Real Store + pure parser metadata fixture only: exact 65s preview plan
(3 chunks, 13 points, 10 reserved POSTs), default flags, stale token and
byte stamps, actual native immutable owner envelope and Stage A queue,
active-owner exclusion, exact reconstructed profile with qualified parser
shape, audio/multi/attached/nonzero/probe drift denied; separate native
job marker, staged SHA mismatch and post-SHA/runtime pin mismatch,
first synthetic visual receipt and exact recorded progress, second
interruption, no refund, fresh owner resume only missing ordinal,
foreign/route/epoch drift denied, >600s bounded metadata plan and cap+1.
No actual FFprobe, media or native host claim. Source test registration
and execution only after separate supervisor approval.

## B1b actual native fixture plan (not run)
Make independent local synthetic 65s H.264 video with single zero-origin
video stream, no audio, distinct colored/lettered scenes at each
30s boundary and a 5s final section. Independent actual FFprobe frame
PTS inventory and original SHA known before native action. Use actual
loopback vision helper receiving real JPEGs, independently inspect
distinct color/letters and requested source ranges/timing; exact native
receipt records frame PTS (rational) and identity hashes. Show 3 true
chunks and source coverage/progress, distinct actual captured frames,
no extra source POST, whole original/staged bytes and actual lease
identity pre/post, no timeline/export/other asset writes.
Cancel after first committed receipt (test must observe actual first
receipt then cancel while second lease active, preserve actual precondition
raw before assert). Cold reopen, new explicit owner same proof; resume
only remaining uncommitted, preserve first receipt and consumed budget,
no stale/replayed active lease. Additional actual second project identical
bytes and peer source negative, actual same-size/mtime changed source,
route/model drift, missing helper/probe bytes, deliberate invalid sample
schema/PTS, no audio vs actual audio stream unsupported, budget exhaustion
and cancellation during staging/rehash/model reply. No automatic retries
or manufactured actual receipts. Capture raw before each assertion.

Separate true >600s fixture at 610–620s low-resolution variable-frame-rate
single video, independent frame timestamp inventory proves VFR (do not
infer from declared frame rates), bounded at 21 chunks / <=124 samples,
verify every actual lease sampling interval and actual native receipt
scope. Guard actual CPU/RSS/bytes/staging and wall time, previous raw red
retained. It uses synthetic media only, no real user videos, no CI.
Keep old <=600s source recognition actual tests with B1 flags explicitly
OFF, then separately qualify Windows true runtime before release.

## B1b native adapter source freeze (not actual qualification)

The separate long-video dialog requires a fresh process-local confirmation
token (consumed before asynchronous inventory recheck). A durable owner
grant and separate project pointer keep this route outside the legacy
short-source recognition dispatcher. Confirmation binds the actual document,
selected route, connection, and imported inventory. The producer stages one
read-only copy per admitted source in the current run, retains original and
stage file handles, checks actual stream inventory and pinned helper/probe/
decoder, and performs fresh full original and stage SHA verification before
and after each chunk. The Store/session stays on its owner thread.

Each actual helper request contains only the leased half-open source range
and its planned point windows, with the conservative request budget reserved
first. Raw frame rational timestamps and actual visual receipt identities
must be accepted by existing native evidence publication and catalogue
producer-proof gates. Missing or invalid timestamp/sample evidence fails
that chunk without guessing; already committed receipts remain. Reopening
does not replay an interrupted lease: a new explicit owner can resume exact
missing ordinals subject to the remaining budget, original sealed inventory
and current route. Unsupported audio/multiple streams are not treated as
silence or complete evidence. B1b has no ASR, subtitle synthesis, timeline
edit or export; sampled observations are not continuous scene coverage.

Qualification source added: long_source_native_boundary_pilot and
long_source_native_host_actual (short 65s, long 610s VFR, unsupported audio).
The native target is built normally; its three CTest registrations require
an explicit ANTCUT_LONG_NATIVE_CAPTURE_ROOT at configure time. Use a fresh
absolute isolated root with empty short/long/audio capture subdirectories,
a fresh integrated core build (not mixed older objects), existing real
helper and independently pinned ffmpeg/ffprobe, offscreen serial native
execution and resource monitoring. Preserve raw first failure; no automatic
retry. The actual test creates only synthetic fixtures at runtime; its
wire image SHA, independent frame PTS inventory and catalogue receipts
must agree. The short mode exercises one completed receipt, cancellation
while the second request is pending, cold resume only missing ordinals,
foreign project isolation and actual same-size/mtime source drift.
Long mode checks >600s, 21 chunks, VFR through independent frame PTS
deltas, one staged copy and unchanged document/source. Audio mode checks
actual unsupported stream with zero POST and no false receipt. Test
registration and source only; none has been configured, compiled or run.

Still needed: independent actual same-project peer mutation, native budget
exhaustion after uncertain retries, route/model and helper/probe drift,
pre/post stage mutation and cancel during staging; do not treat Stage A
pure actual budget controls as substitutes. Run existing <=600s old-route
controls with both long flags OFF. No native runtime promise before these
gates, no Windows claim; B2 actual speech, multi-stream, and long-source
material read / whole-source composition consumers require independent
compatibility and native qualification. The 660s per-source policy bound
is an explicit pilot cap, not general long-video support.

### B1b source-review hardening (separate freeze)

The explicit preview binds the effective local connection config in process
memory. Confirmation consumes the token and validates that same config again
before creating the owner. Each active owner retains its own private config
snapshot across assets; dispatch uses that snapshot, and current actual
config equality gates worker admission, pre-dispatch and post-return/receipt
commit. Terminal release drops the owner snapshot; cold resume needs a new
explicit confirmation. No new persisted API key, fingerprint of the key,
or credential-derived identity is introduced. Normal local connection
credential storage is unchanged. Changes to any effective config field
fail closed; a subsequent owner must explicitly consent anew.

The independent native fixture now reads integer best_effort_timestamp
and video-stream time_base from FFprobe. Each actual receipt raw timestamp
must reduce to exactly the same rational point under checked qint64/gcd
arithmetic, independent of timescale; floor-ms membership alone is
insufficient. Nonzero equal-time cross-timescale and same-ms unequal
rational checks are included. Existing actual color, JPEG wire hash and
exact half-open-range gates remain.

Add the optional fourth native registration `credentials` (create its
own empty capture directory too). This isolated synthetic local-only mode
rotates a fixture-only credential with unchanged actual route before
confirmation (no new owner/queue/POST), then during a real pending first
visual response (no new receipt or subsequent POST, reserved budget retained).
Capture only numeric/boolean status, raw public job/queue and visual wire
body, not the fixture key; assert keys absent from persisted recognition
records and body. All credential files are in the synthetic temporary
library and cleaned. This still does not qualify same-project peer
changes, cancellation during staging/rehash, helper/probe drift,
or native exhausted-budget retry. No configure, compilation, synthetic
media generation, execution, user data, or external provider occurred in
this source-only patch.

### Native authority change event / ABA hardening

B1 now captures a process-only monotonically advancing authority generation
from the first asynchronous preview preparation through confirmation and
the owner run. Relevant actual native mutations are observed synchronously:
effective API key write/removal (including a later failed registry write),
connection registry and visual-model catalogue updates, active editor
connection/model selection, project activation or return home. Native
settings/project signals supplement those mutation-point checks. Equality
of effective route/configuration for the bound active project is required;
ordinary no-op writes and unrelated connection/project settings do not
invalidate a currently valid preview. A→B→A does not restore its authority.
A revoked preview disposes its token/binding and never creates an owner;
a revoked run cannot start another ordinal or accept late receipts. Owner
cleanup covers dispatch/job creation rejection, terminal/stop/error,
and Studio destruction. No generation or credential binding is durable.
The observer does not stop a worker synchronously. A previously dispatched
helper can still drain/retry requests using its frozen configuration within
the already reserved ordinal; no claim of immediate in-flight interruption.
An external writer directly changing Store or key files A→B→A between
native checks is outside native mutation observation; direct current-state
checks still fail closed on a mismatch at admission/dispatch/return.

The original credentials native fixture still checks a true one-way key
change before confirmation and during a pending actual request. Two
additional opt-in modes, `credentials_aba` and `route_aba`, each require an
independent empty capture directory. They separately exercise a native
key change-and-restore with unchanged route, and a real native editor model
selection change-and-restore, before confirmation and during an actually
pending owned first reservation. Same-key/no-op and unrelated connection
save must preserve the preview. Local fixture endpoint checks each actual
POST Authorization against the expected fake frozen credential, retains
only booleans (not headers/keys), and gates captures on absence of the key.
The actual SQLite database and sidecars, plus all new capture files, are
scanned for fixture credential/header strings and only boolean results are
recorded. The ordinary pre-existing private credential file is not included
in that scan and is removed with the isolated temporary fixture. No late
receipt, new ordinal, excess reserved POST, timeline edit or budget refund
is accepted. The original single-change case remains distinct from the
two ABA cases. The actual wire/receipt rational PTS gate is unchanged;
a more varied fractional non-ms VFR native fixture remains a future
qualification gap. Same-project peer, cancellation during staging or
rehash, and exhaustive budget stress remain separate unqualified controls.

This delta is source-only. Do not configure/build/run it before independent
review, fresh unified core/helper compilation and explicit isolated actual
lane. CTest capture directories now include short, long, audio, credentials,
credentials_aba and route_aba.

### Test-only diagnostic and native switch coverage

All eight opt-in native modes now establish a real Diagnostics::Session
in the isolated per-mode capture/diagnostics directory before synthetic
media generation and native Studio work. After Studio/Store destruction
and diagnostic session closure the fixture requires actual nonempty
parseable diagnostic event logs including project.opened, scans the entire
SQLite database and extant sidecars and all capture files (including the
diagnostics directory) for synthetic credential/header values, and records
only boolean scan results. Credential modes additionally retain the prior
live-database/sidecar scan and per-POST in-memory Authorization booleans.
If a pre-existing fixture assertion failed, the final scan cannot turn
that original failure green. The source only uses the existing fake
loopback keys; it does not access any real user credentials or material.

Two additional preview-only actual modes are registered: connection_aba
and project_aba. Each first creates a distinct synthetic peer project and
loopback connection, then creates a native preview for the original.
A real native rename of the other project (with the original still current)
must preserve that preview/token. Then actual active connection ID
A→B→A or actual project A→B→A must leave the old preview stale, with
zero owner, queue, job or provider POST and unchanged original source.
These tests do not assert in-flight cancellation of those two switch
types; the existing key/model pending-lease negatives retain that scope.

The capture root now requires eight fresh empty subdirectories: short,
long, audio, credentials, credentials_aba, route_aba, connection_aba,
project_aba. The original independent exact rational gate is unchanged;
existing low-res VFR fixture uses integer/half-second frame intervals.
Fractional non-ms true VFR qualification remains explicitly unrun.
This is a tests/documentation-only source change. No native product
source, compile, CMake configure, media, provider, or execution occurred.

### First integrated native admission RED and narrow repair

W40a integrated exact b9912 first native audio gate produced actual imported
one-asset revision 1, no timeline round writes or model POST. Its real job
failed the beginLongSourceNativeQueue admission gate; durable queue item
remained queued then paused, so this was not a verified unsupported audio
result. The original raw evidence is retained outside this source tree.
The persisted job omitted commands entirely, while the strict worker
requires an explicit empty array. The native-only builder now emits
commands=[] and manager=false; existing nonempty attachment/source-path
checks and no-write guard stay unchanged. Ordinary non-native builders are
untouched. An absent ownerProjectRoute on the original job was allowed by
legacy ProjectRoute fallback, not an independently established cause of
that failure. The native owner now explicitly binds the confirmed active
project, fixed native request, owner turn and sealed preview revision in
the normal ProjectRoute certificate, verified in freeze/ownerPreview and
copied unchanged into the job. Native worker/live admission requires that
exact certificate, not generic route fallback. Old pre-certificate
experimental native owner rows cannot mint a new run under this stricter
pilot; the original general catalogue routes remain unchanged.

On rejected native admission record only named boolean predicates, not
owner IDs, prompt, paths, bytes, hash or credential config. The actual
native fixture captures the production-generated strict no-write job
shape and active project certificate before asserting; its existing
unsupported-audio and other actual gates are not weakened. Pure native
boundary fixture adds missing job/mutated owner certificate controls.
Source-only correction; no compile/configure/runtime/media or network
performed here. Requalify the exact repaired candidate, beginning with
the first previously red audio gate, preserve every new failure.
