# W48 bounded visual request correction and Stop authority (source-only)

## Observed issue and established source facts

The supervisor reported an actual isolated Windows W45 material-manager
Stop while source B's request was held: source A had its durable receipt;
a third POST repeated B's JPEGs. The retry prompt had the strict-frame
suffix. That is a genuine extra-send failure in the synthetic fixture,
not a claim of user media transmission or a complete causal trace.

In cdbf40e, Windows analyze wrapped both chat transport and visual
schema checks in one broad exception handler. A disconnect, timeout,
HTTP/auth failure, or invalid provider envelope could therefore enter
that handler. Swift already fetched outside its format-validation retry
but its generic API decoder could reconstruct content from SSE without
proof of a completed direct envelope. Native stopJob retired epochs and
then requested a graceful process termination, with a 500ms delayed
kill. Windows QProcess::terminate is not sufficient for console helpers
without handling the close message; this supports the risk assessment
but does not timestamp the exact W45 failure.

## Source changes and deliberately reduced behavior

The Windows first transport call is now outside the schema validation
catch. On both implementations only an unambiguous complete direct JSON
HTTP completion, with one candidate and valid textual content, no error,
refusal, incomplete status or explicit abnormal finish reason, can
qualify the existing **standalone** format correction. Older direct API
fixtures omit the finish field; a successful full JSON completion
envelope with a missing optional finish field is accepted for this
compatibility case, but a present finish field must be normal stop.
Reconstructed SSE and CLI content do not qualify an additional send.
The second format call, if allowed, is outside the first transport
failure path and cannot recurse. Existing result schema validation
and bounded frame projections are unchanged.

Native Studio puts the private nativeManagedVisualRequest marker on its
analyze worker request. Presence (not a user/model value) disables all
autonomous schema retries in that helper. This is an intentional
fail-closed behavior change for host-managed malformed model replies:
the job must surface its existing incomplete/result failure path; a
fresh explicit user action is needed. Do not claim production automatic
schema correction preserved. A future native-owned per-attempt
authorization/replay of only the failed batch is required to restore it.
The marker is not copied into any provider projection. A known failed
batch prevents additional newly scheduled remote calls; the original
parallel bound is retained, so already admitted in-flight siblings
cannot be unsent.

Studio identifies owned actual HTTP vision workers (API or Gemini API)
when launching the native analyze operation. Stop/fail first makes
their epoch inactive and removes the owned worker before requesting an
immediate kill, rather than keeping the 500ms grace. A retired Windows
HTTP process still starting receives no request bytes. On close,
before draft flushing or other teardown, Studio first retires its marked
owners from the actual workers map and disconnects the marked child and
its named deadline. The early AssistantProcess-specific child sweep
covers both the custom Mac QObject child and the Windows QProcess,
including marked children already removed from the live map. No new
marked HTTP worker may launch during shutdown. Other worker, CLI, ASR
and local recognition termination paths are unchanged.
This does not imply that already sent bytes are retractable, nor that
click time is a network linearization point, nor a confirmed kill before
all callbacks. Existing late-result and commit-time checks still apply.
A separate serialized native egress broker with a live owner/attempt
grant and cancellation acknowledgment would provide stronger per-send
authority for a general multi-batch/CLI workflow. This patch does not
implement that broker or establish per-send consent for arbitrarily
changed settings during a live child.

Relevant official Qt references: QProcess terminate/kill
https://doc.qt.io/qt-6.8/qprocess.html and QNetworkReply abort
https://doc.qt.io/qt-6.8/qnetworkreply.html. Apple cancel callbacks:
https://developer.apple.com/documentation/foundation/urlsessiontask/cancel().

## Exact actual qualification required (not executed here)

On both real platforms using the exact paired host/helper binaries,
start the existing multimodal_visual_helper_protocol.py with its
unchanged normal CLI. Then separately run it with
--retry-authority-extra. The companion includes:
- complete explicit normal-stop malformed model -> one correction ->
  valid response, with exact same captured JPEGs/time IDs;
- native marker with complete malformed/valid result -> exactly one
  POST each, private marker excluded from wire;
- both modes: truncated body, 401, 503, 200 error envelope, missing
  completion envelope, incomplete SSE, explicit length/content-filter
  -> exactly one POST, honest error, no analysis;
- both modes held full synthetic POST then disconnect actual socket ->
  exactly one POST, error, no analysis, source hash unchanged.
Never relax the original exact 2-POST malformed geometry controls.

Run the original native source_recognition_manager_ui_actual unchanged
default oracle on actual Windows and Mac. It includes A receipt,
held B, real GUI Stop, disconnect, no additional POST/receipt, no
timeline write, cold no replay and fresh user resume only B. Preserve
its existing hard failures and non-run conditions. Then separately
run the same exact actual binary with
ANTCUT_SOURCE_RECOGNITION_RETRY_AUTHORITY_EXTRA=1 using an otherwise
identical pinned synthetic WAV/proxy-isolated environment and fresh
capture root. It provides monotonic Stop checkpoints and an additional
fresh independent real native library: A committed, B has a complete
explicit-stop but malformed frame result, no autonomous B correction,
no B receipt/completed source or timeline write, A/peer source bytes
unchanged. The same companion adds a genuinely separate native library:
A durably saved; B's actual live socket held; real Window/Studio
destruction without a server-side disconnect; wait for the transport
to actually close, verify exact POST count, cold reopen with no replay,
unchanged sources/documents and no B receipt. This supplements rather
than replaces the original GUI Stop oracle.

The new helper protocol controls exercise the API route; Gemini-key
actual provider-envelope parity, CLI/Ollama shutdown, and general
serialized per-send authorization remain separate HOLD items. All
test inputs are synthetic. No new CMake registration or production
flags; no real provider, user files, credentials or network traffic
beyond the existing isolated loopback gate. No compile or execution
has been done for this source-only patch. Qualification and publication
remain HOLD until exact actual results independently verified.
