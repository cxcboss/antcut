# Thin native qualification plan — not executed

Candidate base: W35 `ca32f36018585f058d2ec330fc7956cb391015fb`,
tree `aac1616d9a783f49838ca46d709e9fe1c1e5b41d`. Source changes are the
one execution translation unit, new inline profile header, and a new test TU.
No Rust/Qt/assistant implementation changes.

**Exclusive compute-lane approval required before any action below.**
Do not mutate the sealed W35 archive, build directory, environment or
original tests. No CI, network, credentials, user media, blind fixtures,
or paid service.

## One-compile core, two native links (Mac only)

1. Use the independently hash-sealed W35 `build/build.ninja`,
   `CMakeFiles/rules.ninja`, `libantcore.a`, original test/moc objects,
   exact Rust static libraries, and actual bundled AntAssistant. Record
   all expected hashes from the existing seal; verify exact source tree and
   each input. Use a fresh dedicated staging root and no earlier helper
   resolution candidate. All outputs are isolated.
2. Read the execution.cpp.o build stanza. Use identical `DEFINES`,
   `INCLUDES`, `FLAGS`, `/usr/bin/c++` from the frozen Ninja rules;
   replace only the old source prefix with candidate worktree, and add the
   candidate path to prefix-map equivalently. Keep frozen generated Qt
   include and dependency paths. Compile exactly once to staging
   `execution.cpp.o` (same basename). Mac compiler flags observed:
   Release `-O3 -DNDEBUG -std=gnu++20 -arch arm64
   -mmacosx-version-min=15.0`, typed pilot define 1, same Qt 6.9.3 SDK.
3. Copy the original archive, confirm `ar -t` has exactly one member
   `execution.cpp.o` (source inspection observed one). Replace that member
   in the **copy** with `/usr/bin/ar -r`; rebuild its table of contents with
   `ranlib`. Confirm old non-execution members are unmodified and exactly
   one replacement object exists, hash every output. Never link against an
   archive whose execution TU provenance is ambiguous.
4. Read the original generic test object stanza. Compile only new
   `tests/product_profile_egress_actual.cpp` to staging
   `profile-egress-test.o`, same flags/defines/source-prefix substitution.
   No regeneration of the original test source or test object; original
   generic fixture is included only in the new test.
5. Read the exact `provider_generic_alias_actual` link stanza. With the
   same link flags, library ordering, Qt frameworks/Rust libraries and
   frozen empty moc object, create two staging binaries (absolute paths
   for all other inputs; staged archive instead of frozen libantcore):
   - generic actual: use untouched original test object
   - profile actual: use new test object
   Never confuse an old generic binary with the newly linked candidate.
6. Place verified original `AntAssistant` next to the two executables;
   ensure no earlier `../Helpers/AntAssistant` wins resolution. Use the
   existing effective-native-helper provenance assertion, record its exact
   hash, then seal both binaries + staged archive + helper before running.
   On completion reverify W35 input hashes and that the worktree is clean.
   Preserve logs, exit codes, hashes, wall times; clean only staging
   artifacts when instructed. On failure retain original outcome, no
   opportunistic rerun/fixture weakening.

This is a native thin-link candidate, **not** a full clean build or a
Windows qualification. Windows requires a separate targeted real OS build
with exactly matched C++ helper/archive and test registrations.

## Separate process-mode qualification

Spawn each in a fresh local process environment (never change shell-wide
environment, user settings, global keychain or persistent service).
Use explicit absolute binary + verified bundled helper. Strip all
`ANTCUT_*` controls; preserve normal tool paths and offscreen Qt; isolate
test-run temporary roots. Never use `ANTCUT_GENERIC_ALIAS_CAPTURE` pointing
to an old evidence tree.

* Original `provider_generic_alias_actual`: same candidate-linked binary
  with audit genuinely absent (original fixture sets its own existing
  switches, including alias ON).
* Same original candidate binary as
  `provider_generic_alias_final_egress_actual` with audit=1; separate
  audit=0 run as extra control.
* New binary `baseline`: no inherited ANTCUT controls. Captures existing
  default legacy raw synthetic stable-ID wire and cancels without a native
  write. This proves the exact debt stays visible, not a release pass.
* New binary `audit-unset`, `audit-0`, `audit-1`: alias=1, diagnostic
  truly absent/0/1 respectively; no other ANTCUT controls inherited.
  Each must prove independent scoped action admission with a synthetic
  foreign UUID in otherwise actionable owner text, exact host
  `providerFinalEgressRefused==StableIdentity`, zero HTTP model POST,
  zero edit/receipt, no change to other project or original bytes.
  Then the untouched generic fixture must complete full seven negatives,
  native two-action success, real rendered AV checks, undo/redo/cold
  reopen and protected peer/source verification.
* Existing final-guard host and helper actual controls remain their own
  old tests. Do not change expected old route or count original red as
  repaired merely by succeeding here.

Run unchanged registrations and the four new registrations on the next
full clean build. Tests reject unexpected inherited control variables.
If foreign UUID is refused earlier by another native admission check,
the new test **fails**; that does not falsify earlier guard benefits but
it also does not prove this exact host assertion. Independently inspect
the actual rejection reason and report as new red.

## First Standard activation dependency / failure contract

The owner speech certificate is not a paid/experimental writer feature:
`jobs.cpp:973–978` freezes it from the actual owner prompt/document when
not management/Home/project switch/retry/path/media/style/credential/foreign
source; `jobs.cpp:1741+` persists the owner-turn certificate into the job.
The existing current/no-media branch in `execution.cpp:1035+` requires no
typed/creative/whole/retry/guide/accepted handling; later the alias pilot
requires current scope binding, actual connection, no current source ranges,
no earlier round receipt, and independently authorized remove/mute/trim
allowances. The host response remains strict alias decoding + per-command
authority + existing native validation/receipt.

For an actual Standard activation after passing the new Mac and true Win
controls, replace the broad generic-alias boolean gate with a *claimed*
narrow capability, not a fallback heuristic:

- Purpose ownership candidate = current no-media non-exact, non-whole,
  ordinary API owner turn, bounded scope/verb family and independently
  present current immutable owner certificate, with no competing route.
- Claim that class before projection/dispatch. Missing owner/target/scope,
  source obligation, connection proof, revoked consent, stale/cancelled
  binding, codec/transport failure or final-guard refusal must complete
  an honest local clarification/hold (zero remote calls, zero new edits),
  not fall back to legacy raw transmission.
- Local editing stays on the local branch. Exact finite/whole, typed,
  creative, read, selected-style, Home, guidance, retries/completion and
  source/recognition remain distinct owners; do not route them through
  generic no-media schema or infer source permission.
- A Standard capability not covered by migrated per-purpose schema remains
  release HOLD. If an installed Standard later claims safe egress, remove
  legacy raw fallback globally after independently qualifying or visibly
  disabling each unavailable remote operation. Preview is no bypass.
