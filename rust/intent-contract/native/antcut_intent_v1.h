#ifndef ANTCUT_INTENT_V1_H
#define ANTCUT_INTENT_V1_H
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct AntCutIntentReplyV1 AntCutIntentReplyV1;
/* Trusted host route only. Request uses protocol v1 JSON UTF-8 bytes.
 * Args valid for call; len<=32 MiB; null only with len=0.
 * Opaque result: null=ABI/internal failure, JSON ok:false=validation failure.
 * Borrow bytes until free, no NUL sentinel; free exactly once, never host-free.
 * No database, file, network, UI or GPU calls from the Rust implementation. */
AntCutIntentReplyV1 *antcut_intent_request_v1(const uint8_t *input,size_t len,bool fingerprint_only);
/* Host-only, independent geometry proof; same handle ownership. */
AntCutIntentReplyV1 *antcut_bin_geometry_prove_v1(const uint8_t *input,size_t len);
const uint8_t *antcut_intent_reply_bytes_v1(const AntCutIntentReplyV1 *reply,size_t *len);
void antcut_intent_reply_free_v1(AntCutIntentReplyV1 *reply);
#ifdef __cplusplus
}
#endif
#endif
