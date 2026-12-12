/* Reads log records. Nothing here decides anything: the engine and the checker both read through it. */

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include "se_log.h"
#include "crc32c.h"

uint16_t se_get_u16(const unsigned char *p)
{
    return (uint16_t)(p[0] | (p[1] << 8));
}

uint32_t se_get_u32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

uint64_t se_get_u64(const unsigned char *p)
{
    return (uint64_t)se_get_u32(p) | ((uint64_t)se_get_u32(p + 4) << 32);
}

int64_t se_get_i64(const unsigned char *p)
{
    return (int64_t)se_get_u64(p);
}

void se_put_u16(unsigned char *p, uint16_t v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
}

void se_put_u32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)v;
    p[1] = (unsigned char)(v >> 8);
    p[2] = (unsigned char)(v >> 16);
    p[3] = (unsigned char)(v >> 24);
}

void se_put_u64(unsigned char *p, uint64_t v)
{
    se_put_u32(p, (uint32_t)v);
    se_put_u32(p + 4, (uint32_t)(v >> 32));
}

void se_put_i64(unsigned char *p, int64_t v)
{
    se_put_u64(p, (uint64_t)v);
}

int se_log_body_size(unsigned kind)
{
    switch (kind) {
    case SE_K_HEADER: return (int)SE_B_HEADER;
    case SE_K_SESSION_ADD: return (int)SE_B_SESSION_ADD;
    case SE_K_PASS_ISSUE: return (int)SE_B_PASS_ISSUE;
    case SE_K_PASS_CANCEL: return (int)SE_B_PASS_CANCEL;
    case SE_K_SCAN: return (int)SE_B_SCAN;
    case SE_K_MARK: return -2;
    default: return -1;
    }
}

const char *se_reason_name(unsigned reason)
{
    static const char *const names[SE_R_COUNT] = {
        "", "forged", "unknown_pass", "cancelled", "zone", "unknown_gate", "full"
    };

    return reason < SE_R_COUNT ? names[reason] : "";
}

void se_log_reader_init(se_log_reader *r, const unsigned char *buf, size_t size)
{
    r->buf = buf;
    r->size = size;
    r->off = 0;
    r->next_seq = 1;
    r->err[0] = 0;
}

int se_log_next(se_log_reader *r, se_log_rec *rec)
{
    const unsigned char *p = r->buf + r->off;
    size_t left = r->size - r->off;
    uint32_t length, crc, zero, sum;
    uint16_t kind, flags;
    uint64_t seq;
    int fixed;
    unsigned long want = (unsigned long)r->next_seq;

    if (left == 0) return SE_LR_END;
    if (left < SE_LOG_HEAD) {
        snprintf(r->err, sizeof r->err, "record %lu is cut short in its head", want);
        return SE_LR_TORN;
    }
    length = se_get_u32(p);
    kind = se_get_u16(p + 4);
    flags = se_get_u16(p + 6);
    seq = se_get_u64(p + 8);
    crc = se_get_u32(p + 16);
    zero = se_get_u32(p + 20);
    fixed = se_log_body_size(kind);

    if (length > SE_LOG_MAX_BODY || zero != 0 || (fixed >= 0 && length != (uint32_t)fixed)) {
        snprintf(r->err, sizeof r->err, "record %lu has a head that does not fit its kind", want);
        return SE_LR_CORRUPT;
    }
    if (left < SE_LOG_HEAD + length) {
        snprintf(r->err, sizeof r->err, "record %lu is cut short in its body", want);
        return SE_LR_TORN;
    }
    sum = se_crc32c(0, p + 4, 12);
    sum = se_crc32c(sum, p + SE_LOG_HEAD, length);
    if (sum != crc) {
        if (left == SE_LOG_HEAD + length) {
            snprintf(r->err, sizeof r->err, "record %lu, the last, fails its checksum", want);
            return SE_LR_TORN;
        }
        snprintf(r->err, sizeof r->err, "record %lu fails its checksum", want);
        return SE_LR_CORRUPT;
    }
    if (seq != r->next_seq) {
        snprintf(r->err, sizeof r->err, "sequence %lu follows %lu, a gap", (unsigned long)seq, want - 1);
        return SE_LR_GAP;
    }
    if (fixed == -1) {
        snprintf(r->err, sizeof r->err, "record %lu is of kind %u, which this layout does not know", want,
                 (unsigned)kind);
        return SE_LR_KIND;
    }
    if (seq == 1 && kind != SE_K_HEADER) {
        snprintf(r->err, sizeof r->err, "record 1 is not the header");
        return SE_LR_HEADER;
    }
    if (seq != 1 && kind == SE_K_HEADER) {
        snprintf(r->err, sizeof r->err, "record %lu is a second header", want);
        return SE_LR_HEADER;
    }
    rec->length = length;
    rec->kind = kind;
    rec->flags = flags;
    rec->seq = seq;
    rec->body = p + SE_LOG_HEAD;
    r->off += SE_LOG_HEAD + length;
    r->next_seq++;
    return SE_LR_OK;
}

int se_log_slurp(int fd, unsigned char **buf, size_t *size)
{
    struct stat st;
    unsigned char *mem;
    size_t have = 0;
    size_t total;

    if (fstat(fd, &st) != 0) return -1;
    total = (size_t)st.st_size;
    mem = (unsigned char *)malloc(total ? total : 1);
    if (!mem) {
        errno = ENOMEM;
        return -1;
    }
    while (have < total) {
        ssize_t got = pread(fd, mem + have, total - have, (off_t)have);
        if (got < 0) {
            if (errno == EINTR) continue;
            free(mem);
            return -1;
        }
        if (got == 0) break;
        have += (size_t)got;
    }
    *buf = mem;
    *size = have;
    return 0;
}
