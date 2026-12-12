#ifndef SE_SHA256_H
#define SE_SHA256_H

#include <stddef.h>
#include <stdint.h>

typedef struct se_sha256 {
    uint32_t state[8];
    uint64_t bytes;
    unsigned char block[64];
    size_t held;
} se_sha256;

void se_sha256_init(se_sha256 *ctx);
void se_sha256_update(se_sha256 *ctx, const void *data, size_t len);
void se_sha256_final(se_sha256 *ctx, unsigned char out[32]);
void se_sha256_once(const void *data, size_t len, unsigned char out[32]);

void se_hmac_sha256(const unsigned char *key, size_t key_len, const unsigned char *msg, size_t msg_len,
                    unsigned char out[32]);

/* 1 when the two buffers hold the same bytes. The time taken does not depend on where they differ. */
int se_same_bytes(const unsigned char *a, const unsigned char *b, size_t len);

#endif
