/* Gates: a scan opens for a pass that covers the gate's zone and has not been cancelled, and a scan that
   arrives twice gets its first answer. */

#include <stdio.h>
#include <string.h>
#include "se.h"
#include "sha256.h"

static uint32_t se_scan_home(const se_region_head *h, uint32_t scanner, uint64_t scan_seq)
{
    uint64_t x = scan_seq * 0x9E3779B97F4A7C15ULL;

    x ^= (uint64_t)scanner * 0xC2B2AE3D27D4EB4FULL;
    x ^= x >> 29;
    x *= 0xBF58476D1CE4E5B9ULL;
    x ^= x >> 32;
    return (uint32_t)x & (h->scan_slots - 1);
}

static se_scan *se_scan_slot(const se_region_head *h, uint32_t scanner, uint64_t scan_seq)
{
    se_scan *slots = SE_SCANS(h);
    uint32_t at = se_scan_home(h, scanner, scan_seq);

    while (slots[at].used && (slots[at].scanner != scanner || slots[at].scan_seq != scan_seq)) {
        at = (at + 1) & (h->scan_slots - 1);
    }
    return slots + at;
}

const se_scan *se_scan_find(const se_region_head *h, uint32_t scanner, uint64_t scan_seq)
{
    const se_scan *slot = se_scan_slot(h, scanner, scan_seq);

    return slot->used ? slot : NULL;
}

static int se_digits(const char **p, const char *end, int max_digits, uint64_t *out)
{
    const char *q = *p;
    uint64_t n = 0;
    int digits = 0;

    while (q < end && *q >= '0' && *q <= '9') {
        if (++digits > max_digits) return -1;
        n = n * 10 + (uint64_t)(*q - '0');
        q++;
    }
    if (!digits || (digits > 1 && **p == '0') || n > 0xffffffffULL) return -1;
    *out = n;
    *p = q;
    return 0;
}

static int se_hex(const char **p, const char *end, unsigned char *out, int bytes)
{
    const char *q = *p;
    int i;

    if (end - q < bytes * 2) return -1;
    for (i = 0; i < bytes * 2; i++) {
        int c = q[i];
        int v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (v < 0) return -1;
        if (i & 1) out[i / 2] = (unsigned char)(out[i / 2] | v);
        else out[i / 2] = (unsigned char)(v << 4);
    }
    *p = q + bytes * 2;
    return 0;
}

/* Takes a token apart. 0 when it is in the one form a token is written in. */
static int se_token_parse(const char *text, size_t len, uint32_t *pass, uint32_t *person, uint64_t *zones,
                          unsigned char tag[32])
{
    const char *p = text;
    const char *end = text + len;
    unsigned char set[8];
    uint64_t n = 0;
    int i;

    if (len < 4 || memcmp(p, "SE1.", 4) != 0) return -1;
    p += 4;
    if (se_digits(&p, end, 10, &n) != 0 || p == end || *p++ != '.') return -1;
    *pass = (uint32_t)n;
    if (se_digits(&p, end, 10, &n) != 0 || p == end || *p++ != '.') return -1;
    *person = (uint32_t)n;
    if (se_hex(&p, end, set, 8) != 0 || p == end || *p++ != '.') return -1;
    *zones = 0;
    for (i = 0; i < 8; i++) *zones = (*zones << 8) | set[i];
    if (se_hex(&p, end, tag, 32) != 0 || p != end) return -1;
    return 0;
}

static unsigned se_decide(const se *s, uint32_t gate, const char *token, size_t token_len, uint32_t *pass_out)
{
    const se_region_head *h = s->h;
    unsigned char tag[32];
    unsigned char want[32];
    unsigned char msg[19];
    const se_pass *pass;
    const se_gate *door;
    uint32_t id = 0;
    uint32_t person = 0;
    uint64_t zones = 0;

    *pass_out = 0;
    if (se_token_parse(token, token_len, &id, &person, &zones, tag) != 0) return SE_R_FORGED;
    memcpy(msg, "SE1", 3);
    se_put_u32(msg + 3, id);
    se_put_u32(msg + 7, person);
    se_put_u64(msg + 11, zones);
    se_hmac_sha256(s->key, s->key_len, msg, sizeof msg, want);
    if (!se_same_bytes(tag, want, 32)) return SE_R_FORGED;
    if (id == 0 || id > h->n_passes) return SE_R_UNKNOWN_PASS;
    pass = SE_PASSES(h) + (id - 1);
    if (pass->person != person || pass->zones != zones) return SE_R_FORGED;
    *pass_out = id;
    if (pass->cancelled) return SE_R_CANCELLED;
    door = (const se_gate *)se_data_find(SE_GATES(h), h->n_gates, sizeof(se_gate), gate);
    if (!door) return SE_R_UNKNOWN_GATE;
    if (!((pass->zones >> (door->zone - 1)) & 1)) return SE_R_ZONE;
    return SE_R_NONE;
}

int se_scan_gate(se *s, int64_t at, uint32_t scanner, uint64_t scan_seq, uint32_t gate, const char *token,
                 size_t token_len, se_scan_result *r)
{
    unsigned char body[SE_B_SCAN];
    const se_region_head *h;
    const se_scan *first;
    uint32_t pass = 0;
    unsigned reason;
    uint64_t seq = 0;

    if (se_begin(s, 1) != 0) return -1;
    h = s->h;
    first = se_scan_find(h, scanner, scan_seq);
    if (first) {
        r->open = first->outcome;
        r->reason = first->reason;
        r->duplicate = 1;
        r->pass = first->pass;
        r->seq = first->seq;
        r->at = first->at;
        se_end(s);
        return 0;
    }
    if (h->n_scans == h->cap_scans) reason = SE_R_FULL;
    else reason = se_decide(s, gate, token, token_len, &pass);

    se_put_u32(body, scanner);
    se_put_u32(body + 4, gate);
    se_put_u64(body + 8, scan_seq);
    se_put_u32(body + 16, pass);
    body[20] = (unsigned char)(reason == SE_R_NONE);
    body[21] = (unsigned char)reason;
    se_put_u16(body + 22, 0);
    se_put_i64(body + 24, at);
    if (se_commit(s, SE_K_SCAN, body, sizeof body, &seq) != 0) {
        se_end(s);
        return -1;
    }
    se_end(s);
    r->open = reason == SE_R_NONE;
    r->reason = reason;
    r->duplicate = 0;
    r->pass = pass;
    r->seq = seq;
    r->at = at;
    return 0;
}

int se_apply_scan(se *s, const se_log_rec *rec)
{
    se_region_head *h = s->h;
    uint32_t scanner = se_get_u32(rec->body);
    uint64_t scan_seq = se_get_u64(rec->body + 8);
    unsigned reason = rec->body[21];
    se_scan *slot;

    if (reason == SE_R_FULL) return 0;
    slot = se_scan_slot(h, scanner, scan_seq);
    if (slot->used) return 0;
    if (h->n_scans == h->cap_scans) {
        snprintf(s->err, sizeof s->err, "log.bin: record %lu is one scan more than limits.txt allows",
                 (unsigned long)rec->seq);
        return -1;
    }
    memset(slot, 0, sizeof *slot);
    slot->used = 1;
    slot->scanner = scanner;
    slot->scan_seq = scan_seq;
    slot->gate = se_get_u32(rec->body + 4);
    slot->pass = se_get_u32(rec->body + 16);
    slot->outcome = rec->body[20];
    slot->reason = (uint8_t)reason;
    slot->at = se_get_i64(rec->body + 24);
    slot->seq = rec->seq;
    h->n_scans++;
    return 0;
}
