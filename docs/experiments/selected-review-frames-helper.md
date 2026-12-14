# Selected review local frame extraction (source-only pilot)

Default off: ANTCUT_SELECTED_REVIEW_FRAMES_ENABLE=1 in the private helper
process only. No product routing/host/Store change. Reuses Mac SourceFrames
and Windows scopedVideoJpeg (the previous scopedJpeg body extracted with
unchanged default arguments). Existing analyze/provider behavior retained.
No provider/OCR/ASR/cache write/remote observation or review. One process
per batch; this is local IPC, never a provider envelope.

Exact input keys:
`{"op":"selectedReviewFrames","version":1,"path":"<local staged MP4>","selectedRange":{"startMs":1000,"endMs":3000},"cells":[{"startMs":1000,"endMs":1500,"targetMs":1120}]}`.
Strict duplicate-key input parser; no connection, prompt, source/project ID,
credentials or arbitrary fields. Absolute regular non-symlink MP4 only, one
video stream and zero-origin. Ordered non-overlapping cells fully inside the
250–30000ms selected half-open range; 1–8 per process. Targets are integer
millisecond seek requests, not observations. The host must supply an actual
held self-contained local MP4, no external media references, and qualify
original and staged bytes/profile/stream/receipt/current owner independently.
Helper is not authority to open a path.

Response strictly `{version:1,coverage:"sample_points_only",frames:[...]}`,
one ordered row for every cell. Missing row is exactly {index,cell,status:
"missing"}; no generated timestamp or image. Exact row adds sampleMs,
timestamp (native rational pts/numerator/denominator and Mac epoch zero),
jpegSha256, jpegBase64. The bytes are locally encoded actual decoded images
(max edge448, max512KiB each); not semantic frame observations and JPEG digest
is not canonical raw pixel digest. Mac native time scale may differ from the
source profile: host must compare exact rational equality through bounded
integer math or mark missing, never infer from fps or round times. Windows
FFmpeg showinfo native rational parse reused, exact required, relative clock
requires zero origin and independently verified stream. No continuous action,
speech, sound or rendered-timeline claims.

Host requirements before integration: one monotonic owner/job/revision/source
receipt/held-source/profile/config lease, no ABA, actual original and stage
full-byte hashes before+after; exact cell membership and batch result parser,
strict base64/JPEG decoder/hash and raw pixel identity, independently verified
stream/timebase/native point, aggregate maximum 16 newly acquired cells and
two batches, single-use issuance and late callbacks discarded. This helper batch is one
source/range only; if the selected missing cells span more than two distinct
source/range groups the current pilot must stay uncertain rather than broaden
the budget or silently omit a selected clip. Never project
raw JPEG/path/digest or nested request/response into a remote payload without
separate explicitly authorized opaque projection. Already filled cells are not
requested. Only host decides eligibility and uncertain results. No provider
fallback or automatic retry/export.

Mac synchronous AV generation is bounded between points by elapsed time;
host must use an isolated disposable process with cancellation/deadline
(75s or smaller original stage deadline), kill and discard bytes on timeout.
Windows local command timeout <=10s each, total soft60s plus host hard cap;
host must terminate the process tree (including FFmpeg child) on cancel, not
merely ignore callback or leave child running. Windows local protocol whitelist
file,pipe. Require physically offline guard for both platforms and trusted
self-contained staged MP4. No claim of native cancellation qualification yet.

Standalone source fixture tests/selected_review_frames_helper_actual.py
accepts sealed helper, ffmpeg, ffprobe and fresh output path. Generates one
synthetic silent source, retains actual raw response and JPEGs; compares
all exact rational times to independently probed source frame PTS, checks
missing/off and strict malformed request denial, bytes/clock and source SHA.
Run separately on Mac and true Windows with independent process-tree and
network guard; for Windows use supported encoder e.g. libopenh264. The
fixture is not registered, compiled or run. Follow-up actual tests must
include VFR/long GOP, cells with no possible frame, multi-stream/invalid
container, cancellation/timeout/leak/no network, old provider protocol
regression. No product runtime qualification or claim of semantic truth.

## Narrow hardened source revision

The selected-only source is restricted before decoder/probe to a local regular
non-symlink MP4 with 0 < file bytes <= 1 GiB, consistent with W39 source
catalogue bounds. Mac uses AVURLAsset reference restrictions forbidAll and
precise duration/timing only for the new selected operation; original asset
initialization remains unchanged. Windows forces MOV demuxer, disables data
references and absolute reference paths, limits protocols to file/pipe and
accepts a fixed local drive path (no UNC/network drive). Its probe rejects
multiple video streams and attached pictures; both require a zero-origin
single video track and an exact actual track duration not exceeding the W39
600s limit. Selected end is compared to actual duration using rational
arithmetic. Actual output dimensions are positive and <=448 pixels per edge.
No source clock is reconstructed from nominal FPS.

Windows selected-only bounded subprocess runner shares startup and execution
deadline, preserves strict exit status, caps captured stdout 512KiB and stderr
256KiB, and kills unfinished child on exit. It uses the existing Windows
process-lifetime kill-on-job-close pattern: helper owns its JobObject handle
until process exit; assignment failure fails closed. The old general runner
and scoped legacy call defaults are unchanged. No actual Windows cancellation
or process-tree qualification has occurred. Mac synchronous AVFoundation can
block within one decode; only the future independent host hard process deadline
and real termination proof can close that gap. Physical offline guard and
path/reference access trace remain mandatory on both platforms.

The standalone fixture now retains exact stdin/stdout/stderr/exit per helper
invocation before parsing, including available partial timeout output. It
rejects duplicate JSON keys, validates schema and JPEG SHA/bytes, independently
decodes JPEG RGB and matches the independently decoded source frame at the
reported actual rational PTS (lossy color MAE bound, not raw pixel equality).
It includes CFR, VFR long-GOP, no actual frame, wrong container, empty/oversize,
multi-video, selected end beyond real duration and synthetic external MOV
data-reference negative. The latter removes local mdat and redirects the dref
to a separate synthetic peer; reference-access trace/independent fixture
validation are required before claiming actual external-ref refusal. A separate
guarded process-tree cancellation test must observe active decoder then cancel
and attest no surviving children and no response replay; the fixture does not
pretend a fast completed tiny media task proves cancellation. Future host
must independently cap raw local IPC at 6MiB and validate duplicate-free JSON,
full exact schema and image decode. Generic 15-minute unbounded launchWorker
is not an acceptable transport. No actual test has been run.

Windows selected-only container-origin hardening: because the reused
`-copyts -start_at_zero` accounts for the aggregate input/container clock,
zero video start_pts alone is insufficient. Require the actual ffprobe
format.start_time string to be exactly decimal zero (missing, malformed,
nonzero or rounded-to-zero nonzero text fails). Old helper modes unchanged.
The independent standalone fixture saves the raw CFR and JPEG probe outputs.
For Windows (or explicit --windows-helper on a source qualification host)
it attempts independently probed actual MP4 variants with original zero-video
PTS and offset audio. The negative is valid only if ffprobe confirms exactly
one zero-start video stream and a nonzero container origin; otherwise it
fails honestly after all preceding protocol cases, retaining each variant and
raw probe/mux output. An actual offset variant must be refused with no frame
response. This fixture has not been executed.
