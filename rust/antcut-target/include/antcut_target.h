#ifndef ANTCUT_TARGET_H
#define ANTCUT_TARGET_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* A call borrows immutable contiguous inputs; never retains pointers. One output index is only
   valid for the exact passed timeline snapshot; map to its opaque id, then revalidate on commit.
   Output tags are terminal except NOT_APPLICABLE, which denotes other, unrelated intent.
   PROJECT_MANAGER never grants a clip edit: hand off only to the typed, validated project manager.
   Kinds: 1 video, 2 standalone audio/music, 3 subtitle, 4 narration/voice, 0 other.
   Clip flags: selected=1, disabled/unavailable=2, matches explicit source=4.
   Context flags: source scoped=1, stale/dangling selection=2, explicit marked range=4.
   Null pointers valid only at zero lengths. Strings UTF-8; count <= 131072; prompt <= 8192.
   Callers validate duplicate/missing opaque clip IDs. public structs are C-compatible fixed-width. */
typedef struct { int64_t start_ms, end_ms; uint32_t kind, flags; } AntTargetClipV1;
typedef struct { int64_t playhead_ms, mark_start_ms, mark_end_ms; uint32_t flags, reserved; } AntTargetContextV1;
enum { ANT_TARGET_NOT_APPLICABLE=0, ANT_TARGET_RESOLVED=1, ANT_TARGET_MISSING=2, ANT_TARGET_AMBIGUOUS=3,
       ANT_TARGET_OUT_OF_RANGE=4, ANT_TARGET_UNSUPPORTED=5, ANT_TARGET_NON_EDIT=6, ANT_TARGET_INVALID=7, ANT_TARGET_INELIGIBLE=8, ANT_TARGET_PROJECT_MANAGER=9 };
typedef struct { int32_t tag, index; uint32_t anchor, lane; } AntTargetResultV1;
/* anchor: 0 none, 1 ordinal, 2 reverse, 3 next, 4 previous, 5 selection,
   6 source, 7 range, 8 playhead, 9 sole. No indices are returned on refusal. */
AntTargetResultV1 antcut_resolve_target_v1(const uint8_t *text, size_t bytes,
  const AntTargetClipV1 *clips, size_t count, AntTargetContextV1 context);
#ifdef __cplusplus
}
#endif
#endif
