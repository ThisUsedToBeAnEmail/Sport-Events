/* SHA-256 and HMAC-SHA256, written for this distribution from FIPS 180-4 and RFC 2104. */

#include <string.h>
#include "sha256.h"

static const uint32_t se_sha256_k[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

#define SE_ROTR(x, n) (((x) >> (n)) | ((x) << (32 - (n))))

static void se_sha256_block(se_sha256 *ctx, const unsigned char *p)
{
    uint32_t w[64];
    uint32_t a, b, c, d, e, f, g, h, t1, t2;
    int i;

    for (i = 0; i < 16; i++) {
        w[i] = ((uint32_t)p[i * 4] << 24) | ((uint32_t)p[i * 4 + 1] << 16) | ((uint32_t)p[i * 4 + 2] << 8)
             | (uint32_t)p[i * 4 + 3];
    }
    for (i = 16; i < 64; i++) {
        uint32_t s0 = SE_ROTR(w[i - 15], 7) ^ SE_ROTR(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = SE_ROTR(w[i - 2], 17) ^ SE_ROTR(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    a = ctx->state[0]; b = ctx->state[1]; c = ctx->state[2]; d = ctx->state[3];
    e = ctx->state[4]; f = ctx->state[5]; g = ctx->state[6]; h = ctx->state[7];
    for (i = 0; i < 64; i++) {
        t1 = h + (SE_ROTR(e, 6) ^ SE_ROTR(e, 11) ^ SE_ROTR(e, 25)) + ((e & f) ^ (~e & g)) + se_sha256_k[i] + w[i];
        t2 = (SE_ROTR(a, 2) ^ SE_ROTR(a, 13) ^ SE_ROTR(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    ctx->state[0] += a; ctx->state[1] += b; ctx->state[2] += c; ctx->state[3] += d;
    ctx->state[4] += e; ctx->state[5] += f; ctx->state[6] += g; ctx->state[7] += h;
}

void se_sha256_init(se_sha256 *ctx)
{
    ctx->state[0] = 0x6a09e667u; ctx->state[1] = 0xbb67ae85u; ctx->state[2] = 0x3c6ef372u; ctx->state[3] = 0xa54ff53au;
    ctx->state[4] = 0x510e527fu; ctx->state[5] = 0x9b05688cu; ctx->state[6] = 0x1f83d9abu; ctx->state[7] = 0x5be0cd19u;
    ctx->bytes = 0;
    ctx->held = 0;
}

void se_sha256_update(se_sha256 *ctx, const void *data, size_t len)
{
    const unsigned char *p = (const unsigned char *)data;

    ctx->bytes += len;
    if (ctx->held) {
        size_t room = 64 - ctx->held;
        size_t take = len < room ? len : room;
        memcpy(ctx->block + ctx->held, p, take);
        ctx->held += take;
        p += take;
        len -= take;
        if (ctx->held < 64) return;
        se_sha256_block(ctx, ctx->block);
        ctx->held = 0;
    }
    while (len >= 64) {
        se_sha256_block(ctx, p);
        p += 64;
        len -= 64;
    }
    if (len) {
        memcpy(ctx->block, p, len);
        ctx->held = len;
    }
}

void se_sha256_final(se_sha256 *ctx, unsigned char out[32])
{
    uint64_t bits = ctx->bytes * 8;
    unsigned char tail[72];
    size_t pad = ctx->held < 56 ? 56 - ctx->held : 120 - ctx->held;
    int i;

    memset(tail, 0, sizeof tail);
    tail[0] = 0x80;
    for (i = 0; i < 8; i++) tail[pad + i] = (unsigned char)(bits >> (56 - 8 * i));
    se_sha256_update(ctx, tail, pad + 8);
    for (i = 0; i < 8; i++) {
        out[i * 4] = (unsigned char)(ctx->state[i] >> 24);
        out[i * 4 + 1] = (unsigned char)(ctx->state[i] >> 16);
        out[i * 4 + 2] = (unsigned char)(ctx->state[i] >> 8);
        out[i * 4 + 3] = (unsigned char)ctx->state[i];
    }
}

void se_sha256_once(const void *data, size_t len, unsigned char out[32])
{
    se_sha256 ctx;

    se_sha256_init(&ctx);
    se_sha256_update(&ctx, data, len);
    se_sha256_final(&ctx, out);
}

void se_hmac_sha256(const unsigned char *key, size_t key_len, const unsigned char *msg, size_t msg_len,
                    unsigned char out[32])
{
    unsigned char block[64];
    unsigned char pad[64];
    unsigned char inner[32];
    se_sha256 ctx;
    int i;

    memset(block, 0, sizeof block);
    if (key_len > 64) se_sha256_once(key, key_len, block);
    else memcpy(block, key, key_len);

    for (i = 0; i < 64; i++) pad[i] = block[i] ^ 0x36;
    se_sha256_init(&ctx);
    se_sha256_update(&ctx, pad, 64);
    se_sha256_update(&ctx, msg, msg_len);
    se_sha256_final(&ctx, inner);

    for (i = 0; i < 64; i++) pad[i] = block[i] ^ 0x5c;
    se_sha256_init(&ctx);
    se_sha256_update(&ctx, pad, 64);
    se_sha256_update(&ctx, inner, 32);
    se_sha256_final(&ctx, out);

    memset(block, 0, sizeof block);
    memset(pad, 0, sizeof pad);
}

int se_same_bytes(const unsigned char *a, const unsigned char *b, size_t len)
{
    unsigned char diff = 0;
    size_t i;

    for (i = 0; i < len; i++) diff |= (unsigned char)(a[i] ^ b[i]);
    return diff == 0;
}
