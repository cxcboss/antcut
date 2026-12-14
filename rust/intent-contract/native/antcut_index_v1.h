#pragma once
// EXPERIMENTAL host-only, NOT connected to the production dispatcher.
// The caller owns opaque handles, with no concurrent free; a cancel handle
// may be signalled across workers (must live until they join). Release replies
// via existing antcut_intent_reply_free_v1, never free with the host allocator.
#include "antcut_intent_v1.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct AntCutIndexCancelV1 AntCutIndexCancelV1;
typedef struct AntCutIndexSnapshotV1 AntCutIndexSnapshotV1;
typedef struct AntCutIndexSessionV1 AntCutIndexSessionV1;
AntCutIndexCancelV1 *antcut_index_cancel_new_v1(void);
void antcut_index_cancel_signal_v1(const AntCutIndexCancelV1 *);
void antcut_index_cancel_free_v1(AntCutIndexCancelV1 *);
AntCutIndexSnapshotV1 *antcut_index_snapshot_new_v1(const uint8_t *,size_t,const AntCutIndexCancelV1 *);
AntCutIntentReplyV1 *antcut_index_project_v1(const AntCutIndexSnapshotV1 *,const uint8_t *,size_t);
AntCutIndexSessionV1 *antcut_index_prepare_v1(const AntCutIndexSnapshotV1 *,const uint8_t *,size_t,const AntCutIndexCancelV1 *);
AntCutIntentReplyV1 *antcut_index_describe_v1(const AntCutIndexSessionV1 *);
AntCutIntentReplyV1 *antcut_index_action_v1(const AntCutIndexSessionV1 *,const uint8_t *,size_t,const AntCutIndexCancelV1 *);
void antcut_index_snapshot_free_v1(AntCutIndexSnapshotV1 *);
void antcut_index_session_free_v1(AntCutIndexSessionV1 *);
#ifdef __cplusplus
}
#endif
