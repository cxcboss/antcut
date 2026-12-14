# Per-dispatch provider identity codec (source-only first tranche)

## Problem and boundaries
In exact source 13c9db5, ProviderRequest filters owner scope and source ranges,
but ordinary editor payloads still contain durable project, clip, asset and
lane IDs, selected references, caption/voice relationships, analysis source
IDs, source order and continuation/repair command references. The external
helper checks only broad payload keys and forbidden text/keys. It may still
receive the original native request and use it for validation; parsing can
collapse duplicate raw keys; EditPlan::resolveReferences permits unknown/raw
fallback and case-folded legacy refs. These are separate from native edit
authority and must not be solved by broadening or replacing that authority.

The new host-private ProviderTurnAliasCodec leaves the existing native
projection and execution paths unchanged. It has one typed, explicit field
schema, not recursive heuristics for fields ending in Id or UUID-like text.
It validates actual emitted entity declarations in the independently scoped
projection against the frozen actual document; uses a new random namespace
per live dispatch; emits only synthetic project/clip/asset/lane/marker/export
segment/guide/pair aliases and actual authorized cross-reference aliases.
Existing clip-specific style/voice/sticker/transition or asset-library
references are metadata-only identities, not newly granted selection
resources. A source or clip outside the emitted authorization cannot get a
new alias. Non-ID scalar/structured content remains unchanged; unsupported
fields/routes fail closed without silently weakening requirements. The old
A1/C1 ordinals are not accepted identity inputs; an explicitly mentioned
such token can be shown as displayRef only, to avoid losing the owner's
ordinary short-label locator. Other private names/paths/IDs are blocked in
free text; a user-authorized visible name from the native projection is
preserved. If duplicated labels or ambiguous metadata conflict, host should
narrow or clarify rather than send private peer data.

First tranche: ordinary generic editor project/timeline, basic picture/audio/
caption/graphic commands and existing protected source/marker/selection
geometry, analysis observations, continuation and technical status fields.
It does NOT cover typed contract, creative read-evidence, dialogue, Home,
editor review, library/style/editor skill selection or semantic slot plans.
Workspace/path commands, custom/library resource selection and unsupported
native operations explicitly fail closed. Static public catalog tokens
(e.g. effect enum, transition preset) are not equivalent to a user-owned
resource identity: later catalog support should preserve documented public
semantic enum and independently alias only private resource handles. The
metadata-only aliases in this tranche must never decode as executable
resource selections. Speaker labels in source observation data must remain
source-local estimates, not inferred identity across sources.

## Native call shape and future integration
1. Keep existing ProviderRequest scope/owner/evidence qualification and
   obtain its exact authorized payload, not raw worker request. Capture
   Binding(project,owner,job,snapshot,revision,epoch) and independently
   recheck current authoritative owner, route/destination, job lifecycle,
   document/source grants on every Live invocation. A callback returning
   cached/request data is insufficient.
2. Construct Codec::freeze(authorizedPayload,actualDocument,binding,live).
   If ready, transport only providerPayload(), including version + dispatch.
   Do not put native mapping, full original worker request, snapshot hash,
   stable sessionId or native proof in the helper. The helper can receive
   local route credentials separately, sending none in body.
3. Add a distinct v2 generic helper protocol, requiring dispatch echo.
   Swift and Windows independently validate exact nested field schema and
   reference-token closure in the outbound payload before a single request.
   Make raw model content available unchanged; validate duplicate-key-free
   bounded raw response before any normalization, not after checkedPlan or
   EditPlan::resolveReferences. Host calls Codec::decode(raw) once; exact
   typed references decode through the same private map and native owner
   binding, invalid/unknown/foreign/old/wrong-domain aliases fail.
4. The result is a native proposal only. Reuse all existing per-purpose
   command/intent/owner/source restrictions and atomic native commit/undo/
   result proof. Normalizer may adjust non-identity formatting under existing
   rules; no post-decode raw ID fallback. Alias codec cannot approve export,
   delete, source read, changes beyond owner scope or noncurrent jobs.
5. For a legitimate continuation/retry, freeze a new dispatch namespace.
   Native saved command references are projected anew; no cached alias can
   survive between rounds, cold reopen, guide, review, retries or child job.

## Route migration map
- Finite legacy and opt-in whole currently use bespoke random alias grants.
  Keep their narrow native validation (exact command/whole scope), replace
  only common identity transport once generic closure is proven. Mixed
  already has separate raw one-shot, nonce, evidence schema; keep its strict
  role/audio/cue semantics; share parser/nonce/binding primitives later.
- Generic editor: start with bounded local timeline commands under normal
  owner gate; recover lawful multi-clip nested arrays, caption content and
  source selection. Add actual current resource catalog rows + typed
  declaration/command schemas for user-owned styles, learned voices and
  local library; fixed public enum labels remain typed constants. Do not
  route unsupported legacy families through migrated alias path with
  permissive fallback. Keep local-only planner untouched. Separate native
  action can handle unsupported task locally or transparently ask.
- Typed intent: project_id, turn_id, verifiedReferenceTargetId, target_ids,
  commands.clip_id, postconditions.clip_id and nativeCommands must share
  typed domains. Native snapshotHash/ticket/proof remains private; expose
  independent echo token and reconstruct exact private accepted binding
  after raw validation. Existing typed exact-native diff checks still run
  on decoded original structures. Do not alias hashes as ordinary text
  or loosen typed equality.
- Creative read: current readEvidence.turnId is native; observation IDs
  (O1 etc) are per-contract ordinals, not durable assets. Give these per-
  dispatch aliases and independent source-display labels; decode exact
  selected observation identity before ReadEvidence::answer, require exact
  literal/time/modality. No commands; no broader content/history access.
- Read-only dialogue: already projects only requested metadata, omits raw
  native IDs and creates deterministic clip-ref-N labels. Give display rows
  fresh per-dispatch references; enforce strict answer-only raw response.
  Do not make dialogue alias a write authority.
- Home ordinary: focusProjects.id, library.styles.id; decode only exact
  permitted delegateEdits projects and style selection; preserve HomeScope
  owner/child/focus validation. Organization: authorized unfiled project
  names are needed, replace library.projects.id and decode
  organizeProjects.groups[].projects. Title route has no entity IDs in body,
  retain no unrelated data and remove stable job sessionId from provider
  header.
- Editor review is distinct request: review timeline rows id/assetId/asset,
  cut left/right IDs, crossrefs, availableSourceObservations.asset,
  fact/slot selectedClipIds, slot assignments clipId, detail frame clipId
  and comparison pairs. Add dedicated closed review schema, aliases only
  from actual review scoped rows, raw result decode before native review
  assignment/repair receipt checks. Image payload only within existing
  independently authorized review sample scope.
- All remote paths (incl opencode API session header, official CLI) must
  use per-dispatch ephemeral remote session, not native job id. Never
  re-send raw provider error text/IDs in repair feedback; use safe codes.
  Disable cross-turn cache or bind to ephemeral namespace and actual owner.

## Test plan and risks
Source-only provider_turn_alias_codec_pilot uses independent synthetic
documents and tests roundtrip geometry/captions, multi-reference mappings,
authorized display labels, omitted-peer data, stable/raw/unknown/foreign/
old/case-variant aliases, duplicate keys, stale epoch and unsupported routes.
No build/run is asserted here.

Next integration slot: run the source-only target first. Then real loopback
Swift helper and Windows-source helper protocol parity with adversarial
raw duplicate keys and nested fields in both input/output; inspect actual
HTTP request body/header for absence of all native markers/digests and raw
worker extras; exact alias closure and single bounded request. Assert valid
multi-clip/asset/lane/caption operations still reach existing lawful native
transaction. Independent real Store no-write on stale/foreign/malicious
candidate, exact one native history round on valid edit, undo/redo/reopen
same actual clips preserved; no model success claim accepted. Windows-source
helper on Mac proves protocol parity only, actual native Windows release
still needs its own run. Keep baseline failures and per-route differential
fixtures. Distinguish permission currentness vs identity aliases vs actual
rendered output and do not claim whole-application privacy until all routes
are migrated and independently verified.
