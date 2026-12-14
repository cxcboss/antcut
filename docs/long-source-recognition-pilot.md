# W38 Step A: opt-in long-source recognition orchestration
Status: new independent source-only contract. No product routing, CMake,
runtime, media reads, model calls, or test execution. Default disabled.

## Current limitation
The existing native manual recognition worker explicitly rejects durations
above 600000 ms; its queue consent chunkMs is 600000, and it binds just one
work.plan and reserves ordinal0. Consequently merely enlarging a limit
does not make a long-video producer. Existing catalogue already admits
deterministic half-open nonoverlapping multi-chunk plans and durable
current receipts, and retains consumed post budgets across interruption.
This candidate leaves all existing source/short routes unchanged.

## Consent and process-local authority
An independently authorized native owner action must persist outer versioned
long-source consent and exact video asset -> qualified byte-size inventory
on the user message. It wraps the existing v1 catalogue consent with
distinct sampling policy fingerprint; neither importing a file nor a
model-provided field grants recognition. All imported videos must fit the
explicit per-source and aggregate size, duration, chunk, frame and
worst-case remote reservation budgets, no silently truncated subset.
Non-video kinds remain handled/unsupported as current v1, not silently
claimed recognized. Initial policy admits explicit 30/60/120-second
partitions and 2.5/5-second sample windows, one source staged at a time.
No uncontrolled increase of whole-video decoder cap. Initial production
trial should choose a modest declared budget based on actual measurement.

A source owner must supply live job/epoch/project/owner/route callback and
actual independent source/staging/runtime bytes + stream profile callback.
The session is non-copyable, non-movable, process-local and never a
durable permission. It verifies actual imported source contentId against
qualified digest, source-size equality, manifest owner's persisted outer
consent, current generation, stable independently qualified profile, and
all exact plans. Binding uses native catalogue CAS. Existing committed
receipts must be hash-verified against actual current pointers; later
reused completed intervals may be skipped, never charged/replayed.

Deterministic ordered leasing: only the first uncommitted queued ordinal
is reservable; earlier failed/interrupted ordinal blocks continuation of
this source. One active lease (catalogue additionally enforces one source
for a queue), only current phase/plan/token, debit worst-case remote budget
before POST. Existing C::commit verifies actual raw/derived, producer seal
and exact interval; this isolated orchestration is NOT an authentic media
producer. Partial/unknown with a committed receipt is terminal for that
attempt; no implicit refresh/retry. Cold recovery only retires old lease,
does not restore process-local grant or refund budget. New explicit owner
must use C::resume generation with identical old manifest/outer consent
and byte inventory; subsequent native worker independently requalifies
source and runtime before next uncommitted ordinal. If budget cannot pay
for uncertain retry, stop, don't leapfrog or refill.

Configured expected producer profile is independent of chunk recognition
outcome. Exact helper/probe/visual decoder/platform/OS/architecture and
AudioTiming runtime identity are inputs, not raw ASR transcript or
status. Missing runtime files are explicitly pinned as missing and never
a promise of completed ASR. Unavailable local speech, silence, partial
coverage or failure is chunk receipt state, not a different profile.
Separate no-audio/not-requested stable markers describe configured
scope. Stream descriptors/timebase/offset remain independently built by
SourceProfileProbe; no inferred frame or cue outside planned half-open
interval. Actual sample identity can be unavailable; an unobserved point
or cue gap is unknown. A boundary-crossing cue must remain unknown unless
a future independently authorized overlap/context and canonical dedup
rule verifies it.

## Step B native worker integration (not implemented)
- New explicit UI action/flag for long-source recognition with bounded
  owner consent shown before processing; retain existing short queue
  creation/dispatch paths off. Persist immutable long owner envelope,
  draft/asset row basis, byte inventory, physical stamps, chosen saved
  recognition route, modal scope, current generation. Separate UI progress
  counts chunks, actual completed/partial/unknown and budget remaining.
- Stage one actual source in private read-only directory, verify held
  original SHA and staged SHA, pin helper/probe/runtime actual bytes and
  current stream/timebase with trusted local probe. Unsupported stream,
  attached picture/nonzero offsets not yet handled -> explicit unsupported.
  Durations must satisfy actual qualified stream clocks and policy, no
  guessing. Keep live handles and cancellation token across chunks.
- Compute stable configured runtime identity before any per-chunk speech
  attempt; bind all plan windows once. Session reserves only next ordinal;
  helper visual request contains that plan's bounded actual frame samples,
  verify JPEG identity and rational PTS via existing helper receipts.
  Speech uses same staged source and exact original-source ranges,
  preserving ASR source offsets, no cue stretching or wrong speaker.
  No provider call when visual is not authorized. Commit actual receipt
  only after worker proves selected chunk local producer output,
  audio receipt and current held source/runtime; repeat at next ordinal
  without staging/copying source again. Explicit stop on stale/cancelled
  scope; cold resumes always fresh SHA and owner/route.
- Existing AudioTiming::sourceEvidenceCandidate and current receipt check
  hash complete source before/after each call. Do NOT weaken those legacy
  checks or claim repeated full-file hashes removed. First *safe* host
  integration can preserve these checks and measure cost. A separate
  opt-in held-stage producer/receipt version is needed for genuine long
  performance: independently qualify immutable stage/held original
  before session and again at final/cold resume, per-chunk strong stamp
  and lease nonce+range/stream/PCM identity with current runtime binding.
  Reuse the already qualified speech runtime only within that actual
  process-local lease; a versioned receipt verifier must verify exact
  range/stream and independently compare final original+stage bytes.
  Keep legacy receipt/hash semantics, no best-effort cache or guessed
  source equality. Qualify before enabling performance optimization.
- Catalogue raw/derived namespaces remain unchanged and new policy
  fingerprint separates long and legacy short index/catalogue identity.
  Existing SourceUnderstandingPlanProof::receiptCurrent is single
  complete full-source receipt only; composition must not treat partial
  multi-chunk as complete or silently widen. Separate multi-chunk
  consumer qualification required before editing. The W37 read candidate
  handles multiple current pointers but its old-profile host qualification
  must recognize this explicit new versioned profile using exact long
  owner envelope and actual current runtime before reuse; no compatibility
  by ignoring fingerprints.

## Pure isolated Store fixture (unrun)
Source fixture self-contained synthetic Store writes. Verifies explicit
opt-in, legacy rejection, whole-source byte/size/duration/frame/post budget,
deterministic 30s partitions and explicit >600s plan with six intervals,
short final sample, runtime change and outcome exclusion; real catalogue
first partial due unavailable speech retains same profile; subsequent
successful speech same profile, one lease, ordinal/order, phase replay,
wrong plan receipt, cold retirement/no refund, explicit fresh owner
resume, old ordinal skipped, stale owner and source before phase, final
partial with exactly three disjoint pointers, foreign project denied;
budget starvation after interrupted lease cannot retry or leapfrog.
Fixture uses synthetic raw observations only, not real media/ASR.

## Planned actual native tests (not run)
New default-off owner action on two/three independently actual source
partitions with distinct synthetic visible text/scenes and spoken cues,
verify exact real helper requests, sample PTS/in-scope PCM windows and
native original bytes before/after. Deliberate abort after first receipt,
resume only uncommitted, actual cancellation/runtime/route/source drift,
budget terminal, identity/lease/foreign rejection, cold restart and
partial/unknown UI coverage. Preserve first failure evidence; do not
count simulated producer fixture as real native evidence. Actual source
duration above prior 600s gate separately test after small-pilot producer
quality, memory/disk/time/cost guard and real Windows + Mac qualification.

## Stage A independent review correction (source-only)
The durable catalogue budget.sourceBytes is now also a strict total of
authorized video bytes in this opt-in lane (in addition to its existing
per-source bound and the outer policy's separate maximum). Check sum
before queue creation and resume; no implicit extra capacity. Isolated
two-source fixture covers exact-limit and +1, and late persisted manifest
mutation. Original recognition owner envelope, native consent and basis
must remain exact alongside current owner/queue. Session rejects off
owner thread before accessing Store; the Store must outlive every session
and callback. A final failed live admission clears only in-memory
binding, never undoes durable plans or receipts. Synthetic controls are
explicit for final-live revocation, late owner/source publication
rollback, verified later cached pointers reused without debit, explicit
partial retry exact pointer replacement, old pointer re-acquisition
denied, and explicit refresh not claiming cache hits. No execution claim.

Current global SourceUnderstanding index retains multiple immutable
snapshots on exact-range refresh by design. Current catalogue pointers
and exact receipt-granted refs are authority; do not delete historical
chunks to achieve the projection. W37 recognized read's extra
conservative overlapping-index guard needs explicit compatible
current-pointer proof for a refresh/multi-chunk long catalogue before
shipping. Stage B must reconstruct expected fingerprints independently
from selected actual runtime/stream pins (not pass the profile itself as
its own proof); its source worker remains unimplemented.

## Atomic long owner envelope correction (source-only, no runtime)
The original chat owner row is mutable and cannot be the durable
authority. Long create now atomically seals a private original envelope
by exact catalogue queue ID (project, original owner, revision, native
asset basis, exact long consent and byte manifest) and a per-project
owner grant pointing to that immutable original fingerprint. A same-ID
caller may obtain an existing queue only if both immutable records are
exact. Even a new matching mutable Owner object cannot change bytes;
changing consent to produce a new catalogue key also cannot reuse the
initial owner ID. A preexisting catalogue without both long seals is
not retroactively adopted. No seal is overwritten.

Explicit fresh resume creates its separate immutable per-owner grant in
the same actual catalogue generation CAS, binding exact original
fingerprint and original resume generation. Current owner and original
chat rows must still match the durable proof. Initial/renewed grants
must be exact and are rechecked on all session authority; mutable
resume markers cannot rebuild authority. Both create and resume repeat
the actual owner/grant checks before COMMIT. Post-seal owner or source
revocation rolls back its private seal and tentative queue changes.

Store transactions are not nested; the narrowly optional default-empty
private seal hooks in C::createAllImported / C::resume run *inside* their
existing transactions. Hook denial throws a dedicated rejection to roll
back any tentative private writes. No old call site passes a hook and
legacy source catalogue behavior remains unchanged from source review.
However, this header signature/inline body change means old W36b compiled
object linkage is NOT an automatically qualified thin mixed build.
Rebuild the entire affected header consumer closure (including native
host, MOC and all relevant tests) from exact fresh source, or separately
prove an exact ODR-safe isolated Store/link closure. Do not mix
dependent old W35/W36b object code. First register/run isolated long
pure fixture and unchanged source_understanding_catalog_pilot /
source_understanding_local_catalog_pilot; native existing queue/host/
recognize-compose actual regressions remain separately required before
real native integration. Stage B still prohibited until independent pure
qualification.

Additional synthetic tests: fresh changed Owner same ID after another
SQLite connection mutates the original chat row, new same-ID consent
attempt, exact idempotent original, concurrent independent owner
cannot borrow active lease, foreign project same-ID cannot resume/admit,
cold exact original+new owner atomic resume, resume marker generation
mutation, missing original seal refuses old catalogue, and real
transaction rollback after initial or renewed seal insertion before
commit. All prior bounds/order/partial/refresh/rollback assertions
remain. No builds, execution or actual media qualification claim.

## Exact registration and expected fresh dependency closure

The long_source_recognition_pilot is registered as an ordinary isolated
Store contract CTest, serial, 120-sec timeout, explicit
ANTCUT_LONG_SOURCE_RECOGNITION_ENABLE=0. Its process verifies default OFF
before toggling the isolated fixture on. No product startup/registration
change and no native Stage B executable. Every predicate result is
printed and flushed; the synthetic fixture prints complete before/after
queue/catalog/envelope/grant snapshots and counts prior to late atomic
publication/create/resume/mutated-owner assertions. Preserve stdout,
stderr, return code, exact source/tree/artifact hashes and user/sys
CPU/RSS (no first red overwrite). These are synthetic Store operations,
not actual media tests.

Read-only inspection of the retained fresh W37 deferred targeted build
graph (source5309fe1e/treefa6a133d) via ninja -t deps found 42 retained
records with sourceunderstandingcatalog.h: 21 already compiled antcore TUs,
17 already compiled test TUs and four generated MOC/timestamp graph
records (relative+absolute duplicates for the same MOC/timestamp).
This is a known lower bound, not all possible registry targets.

Core observed consumer TUs:
dialogue, currenttimelineevidenceworkbench, editorloop, editorfinish,
editorreview, editreview, finiteartifact, finitesourcefresh, finitetiming,
homeassistant, execution, legacycompoundworkbench, jobs, projectorganization,
rolecompositionworkbench, sourceunderstandingmixedworkbench,
sourceunderstandingmultirolediscovery, sourceunderstandingrecognitionview,
sourceunderstandingplanworkbench, sourceunderstandingworkbench, studio.

Existing compiled target consumers:
owner_turn_arbitration_unit, owner_discussion_contract,
provider_read_alias_actual, provider_directional_alias_actual,
owner_turn_arbitration_actual, owner_turn_arbitration_breadth_actual,
editorial_advice_actual, source_understanding_recognize_compose_actual,
recognized_whole_visual_route_actual, guidance_lifecycle_actual,
provider_opaque_finite_actual, standard_consultation_actual,
provider_generic_alias_actual, product_profile_egress_actual,
projectroute_native, provider_final_egress_host_actual,
projectroute_gain_flow. Additional unbuilt source-understanding/app/test
consumers need fresh closure as dictated by final build dependency graph.

Recommendation: integrate reviewed isolated Step A source into the next
single W39 fresh semantic/core build (after W38 qualification sequencing),
not a redundant partial rebuild or old W36b static archive. Stage A must
run with its exact final product header body and both old catalogue
pure tests in that fresh build. Baseline expected source selection:
W36b574b74a + all Step A commits; if combined with independently reviewed
semantic source, explicitly prove conflict resolution and exact final
tree, no silent test/source replacement. Reconfigure pristine source
and build roots using approved Qt6.9.3 Release arm64 OSX15/Rust options,
MOC and all dependency consumers, then seal compile graph/depfiles,
library, executable, Rust artifacts. Register and run long pure,
source_understanding_catalog_pilot, source_understanding_local_catalog_pilot
as separate actual terminal results; default-off native old route controls
source_understanding_host_actual, source_understanding_queue_host_actual,
source_understanding_recognize_compose_actual and
recognized_whole_visual_route_actual remain expected with their
approved original synthetic fixtures. No hidden use of old mixed ODR
objects; no media/native execution or Stage B authorized by this note.
