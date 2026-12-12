#ifndef SE_LOG_H
#define SE_LOG_H

#include <stddef.h>
#include <stdint.h>

/* The log as it sits on disk: a 24 byte head and a body, little-endian. This header and log_read.c know
   how a record is laid out and nothing about what the engine decides. */

#define SE_LOG_MAGIC "SEVLOG01"
#define SE_LOG_LAYOUT 1u
#define SE_LOG_HEAD 24u
#define SE_LOG_MAX_BODY 4096u

#define SE_K_HEADER 1u
#define SE_K_SESSION_ADD 2u
#define SE_K_PASS_ISSUE 3u
#define SE_K_PASS_CANCEL 4u
#define SE_K_SCAN 5u
#define SE_K_MARK 255u

#define SE_B_HEADER 64u
#define SE_B_SESSION_ADD 48u
#define SE_B_PASS_ISSUE 24u
#define SE_B_PASS_CANCEL 16u
#define SE_B_SCAN 32u

#define SE_R_NONE 0u
#define SE_R_FORGED 1u
#define SE_R_UNKNOWN_PASS 2u
#define SE_R_CANCELLED 3u
#define SE_R_ZONE 4u
#define SE_R_UNKNOWN_GATE 5u
#define SE_R_FULL 6u
#define SE_R_COUNT 7u

#define SE_LR_OK 0
#define SE_LR_END 1
#define SE_LR_TORN 2
#define SE_LR_CORRUPT 3
#define SE_LR_GAP 4
#define SE_LR_KIND 5
#define SE_LR_HEADER 6

typedef struct se_log_rec {
    uint32_t length;
    uint16_t kind;
    uint16_t flags;
    uint64_t seq;
    const unsigned char *body;
} se_log_rec;

typedef struct se_log_reader {
    const unsigned char *buf;
    size_t size;
    size_t off;
    uint64_t next_seq;
    char err[200];
} se_log_reader;

void se_log_reader_init(se_log_reader *r, const unsigned char *buf, size_t size);

/* The next record. SE_LR_OK fills rec and moves on. SE_LR_END is the end of a whole log. SE_LR_TORN is
   a last record that is short or fails its checksum: r->off is where the whole records end. Anything
   else is a log that cannot be read, with the reason in r->err. */
int se_log_next(se_log_reader *r, se_log_rec *rec);

/* The body length a kind must have, -1 for a kind this layout does not know, -2 where any length goes. */
int se_log_body_size(unsigned kind);

/* Reads the whole file behind fd into memory the caller frees. 0, or -1 with errno set. */
int se_log_slurp(int fd, unsigned char **buf, size_t *size);

const char *se_reason_name(unsigned reason);

uint16_t se_get_u16(const unsigned char *p);
uint32_t se_get_u32(const unsigned char *p);
uint64_t se_get_u64(const unsigned char *p);
int64_t se_get_i64(const unsigned char *p);
void se_put_u16(unsigned char *p, uint16_t v);
void se_put_u32(unsigned char *p, uint32_t v);
void se_put_u64(unsigned char *p, uint64_t v);
void se_put_i64(unsigned char *p, int64_t v);

#endif
