# Mixed-source private proposal contract v1 (experimental, not wired)
The model sees an isolated dispatch nonce, authorized video observations and
half-open source ranges, and exactly two explicitly authorized local roles.
No general-bin scan, paths, owner/draft IDs, raw/producer receipts, histories,
or associations are exported. Text is evidence data, never instructions.
Only bounded video selection is negotiable; exact audio and authored cue
placement/time/gain must be echoed without text or other new fields.

The host must separately obtain explicit user editing authority, freeze
project/owner/job/epoch/document hash/revision, role, exact source scope and
gain. Native persisted owner and job `sourceUnderstandingMultiRoleGrant`
must exactly agree with current independent authority. Existing analysis-only
queue consent is not an editing permit. The current callback must also enforce
current owner route/destination permission and cancellation. No model creates
or refreshes this grant. The host independently reads and revalidates actual
local producer receipts against current physical bytes (canonical WAV full
clock/PCM windows and actual original SRT parse) using LocalFreshness; the
adapter checks exact immutable record, active pointer, queue item, row hash
and modality binding. A callback merely echoing a receipt digest without
native checks is insufficient. Synthetic tests deliberately stand in for those
native checks; no media qualification is asserted.

Swift/Windows helpers need an opt-in independent versioned transport schema,
not the existing video-only v1 route. The host must recheck currentness at
actual dispatch; send only `providerProjection()`, then deliver raw UTF-8
response bytes directly to the same Frozen instance. Duplicate keys, extra
fields, foreign aliases, stale snapshots and repeated answers fail closed.
Responses use {version,dispatch,segments,roles}; each video segment contains
{sourceAlias,inMs,durationMs,evidenceUses}; each use contains {kind,ordinal}.
Echo each role exactly without the projected evidence object; the entire
external WAV is placed from source zero at timeline zero; authored SRT cue
scope is explicitly zero-origin and full cues only. Audio/ASR estimates are
not authored captions; no inferred alignment, speaker identity, full speech
coverage, or rendered result. Version 1 admits one audio and one caption,
one or more videos, max 8 contiguous video selections / 120 s. Caption clock and complete audio duration must exactly equal the video duration; all authored cues must fit.

The native result is a proposal, **not** an Edit command. Atomic host native
preflight, current byte/owner checks, allowed edit-affect scope, generated
clip/track provenance, undo/reopen, native transaction/receipt and rendered
validation remain separate gates; this source-only change implements none
of them. No helper transport or normal route is enabled.

## Private host/worker dispatch seam

The first workflow is picture selection for an explicitly paired narration WAV
and authored SRT with full zero-origin clocks. Its optional `Authority.goal`
is a separately approved artistic selection goal, max 600 characters,
privacy-vetted by native owner metadata and lexical checks; it is never the
general conversation prompt or authorization to alter roles. Empty goal means
fixed-purpose picture assembly, not arbitrary creative task support. The
video duration must equal the complete audio interval exactly. The SRT scope
is [0,total], every actual authored cue must fit; omission or clipping fails.

Native caller sequence (owner thread; not wired to regular jobs here):

1. Explicit native user action chooses exact authorized videos, WAV, SRT,
   zero-origin placement, gain, and optional artistic goal. Independently
   verify that source pairing is explicitly requested if required; the model
   cannot make this association. Stage the actual native owner row with
   `sourceUnderstandingMultiRoleSelection = Dispatch::selection(authority)`,
   `sourceUnderstandingMultiRoleRoute = SourceUnderstandingPlanProof::route(savedConnection, selectedModel)`.
2. For the running owner job and real nonnegative epoch (including zero),
   inside a Store transaction call
   `SourceUnderstandingMultiRoleDispatch::persistExplicitGrant(db,authority,nativeApproval)`.
   The approval callback is the independently authorized native route, actual
   owner/job/epoch/active selection. On success the durable job/owner grant
   copies are exact, and the job carries the matching private route.
3. Acquire actual video/local receipt evidence using the independent native
   discovery adapter. Construct
   `Frozen::freeze(db, Dispatch::currentAuthority(db,authority,hostApproval), localFreshness, videoProofs)`.
   Store the move-only Frozen and a Dispatch instance in the live host run.
4. Immediately before launching the helper,
   `dispatch.request(db,frozen,proofs,connectionConfig(cid))` returns the
   exact versioned request or empty. It sends one bounded projection only;
   transport envelope/hash, credentials and route stay in the helper's local
   request. There is no native job ID passed as session ID.
5. Call existing `launchWorker` once. Swift and Windows dispatch the distinct
   `sourceUnderstandingMultiRolePlan` operation and make exactly one
   structured API request; no retry, no fallback, no arbitrary tools. The
   API body contains only fixed system rules and the verified projection.
   Output `{rawCandidate:string,usage:object}` carries unparsed model text
   exactly, including duplicate JSON keys.
6. `dispatch.rawCandidate(db,frozen,workerResult)` accepts the exact bounded
   result envelope once. Pass its original bytes to
   `frozen.validate(db,raw,proofs)` through native commit preflight; invalid,
   unknown or duplicate fields/aliases and any stale authority fail closed.
   After consumption, `frozen.basisCurrent` / `basisCurrentGuarded` still
   independently recheck the frozen authority/receipt projection; guarded
   native commit must hold exact previously verified inputs and fast native
   file identity guards, not merely return cached digests.

The native helper protocol harness is
`source_understanding_multirole_helper_protocol.py --helper <binary> --kind swift|windows`.
It verifies exact loopback request shape, no unrelated metadata, no second
POST, unchanged raw malformed/duplicate candidates, bounded response, strict
sealed projection validation, and fixed/optional purpose cases. It performs
no native writes or media qualification. Windows-source helper on Mac is
only protocol parity, never an actual Windows runtime qualification.
