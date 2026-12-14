# Semantic role host pilot (source-only)
Default OFF, enabled only with ANTCUT_ROLE_COMPOSITION_SEMANTIC_ENABLE=1 and existing
Universe/V2/recognition/local kinds flags. Helper enforces separate opt-in.
No runtime claims follow from this patch.

First narrow affirmative literal owner grammar:

请按素材内容编排草稿：使用当前全部已导入视频素材、由模型选择片段和顺序、共2段。完整使用旁白《voice.wav》从零秒开始音量100%。保留字幕《captions.srt》全部原文和原时码。总时长等于旁白。保持当前画布和帧率。保留原视频音频。不生成素材、不加音乐、不导出。

Native visible bin labels resolve exactly by owner parser; only imported
current recognized videos (1–8), fixed 1–8 slots, all video source clock
ranges granted, total exact full voice, authored existing SRT at offset
zero, current canvas/FPS, no added materials/export/music. Unsupported
or ambiguous pilot attempts are questions without provider dispatch.
No raw owner text or labels in candidate egress. Explicit current selected API
connection and chosen model route + native key fingerprint bound in-memory.
Voice and SRT are exclusively local placement and native receipt facts:
no voice transcript or authored text is exposed to model. Native 48k partial
audio evidence remains partial. This is a visual semantic choice pilot; it
does not establish understanding of continuous video or alignment to narration.
Additional natural grammar, separately authorized timed speech/SRT semantic
read, criteria/goals, flexible bounded slot count, partial range selection
and independent multi-round semantics for nonblank drafts are future work.

Host semantic marker owns role_skeleton_prepare; persisted authority, explicit
route and matching owner/job, current revision, queue/generation and all
eligible source receipts and bytes prove selection. No job replay without
in-memory run. Candidate-only helper validates strict scoped schema and
makes one request, returns original content, never executes. Host freezes
nonce and aliases, one-shot consumes raw candidate, lowers only exact
authorized source/time/visual observations then independently qualifies
native V2 grant. Atomic owner/job transition records private accepted binding
and exact derived draft in separate DB namespace. RoleCompositionCommit
unchanged; selected native proof bound to original all-universe verified
held closure, including unselected sources. Post-revision checks use exact
stored historical queue, receipt rows and actual physical source identity;
old recognition revision cannot falsely be called current for arbitrary
new timeline. Native public receipt additionally contains combined guard hash,
and finish verifies actual receipt/readback, one active AI round and held
currentness. All source paths/IDs/owner route and private evidence are local.
No automatic export; test uses manual native export only after receipt.

Central integration is a separate one-hunk jobs.cpp patch; never apply the
semantic role marker to a generic planner or resume cold persisted jobs as
a new request. Existing V2 exact local schedule stays locally executable.
Run with the supervisor's sole Mac lane:
- role_semantic_host_actual ok: 4 real JPEG-recognized videos, true original
  WAV and authored SRT, loopback actual candidate-only helper, actual native
  edit and manual export, RGB/PCM/caption, one receipt/undo/redo/cold.
- bad_candidate: injected unauthorized command; no native change.
- pre_drift, post_drift: mutate an allowed unselected clip while its real
  source is held. POSIX actual mutation must revoke; Windows held replacement
  may be denied by OS and test explicitly records no mutation, never claims
  successful stale detection from denied replacement. Postwrite drift must
  leave saved exact receipt and report unverified partial, no retry.
- cancel: cancel while actual provider request outstanding, no edit or replay.
- Existing role_composition_v2_host_actual and role_universe_semantic_actual
  remain required controls and no production capability/release is claimed.
