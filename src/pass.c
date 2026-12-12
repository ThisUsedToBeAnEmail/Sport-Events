/* Passes: issued with a signed token that lists their zones, and cancelled at once. */

#include <stdio.h>
#include <string.h>
#include "se.h"
#include "sha256.h"

static void se_token_tag(const se *s, uint32_t pass, uint32_t person, uint64_t zones, unsigned char tag[32])
{
    unsigned char msg[19];

    memcpy(msg, "SE1", 3);
    se_put_u32(msg + 3, pass);
    se_put_u32(msg + 7, person);
    se_put_u64(msg + 11, zones);
    se_hmac_sha256(s->key, s->key_len, msg, sizeof msg, tag);
}

static char se_hex_digit(unsigned v)
{
    return (char)(v < 10 ? '0' + v : 'a' + v - 10);
}

void se_token(const se *s, const se_pass *pass, char out[SE_TOKEN_MAX])
{
    unsigned char tag[32];
    int n, i;

    se_token_tag(s, pass->id, pass->person, pass->zones, tag);
    n = snprintf(out, SE_TOKEN_MAX, "SE1.%lu.%lu.", (unsigned long)pass->id, (unsigned long)pass->person);
    for (i = 15; i >= 0; i--) out[n++] = se_hex_digit((unsigned)((pass->zones >> (4 * i)) & 15));
    out[n++] = '.';
    for (i = 0; i < 32; i++) {
        out[n++] = se_hex_digit(tag[i] >> 4);
        out[n++] = se_hex_digit(tag[i] & 15);
    }
    out[n] = 0;
}

int se_issue_pass(se *s, int64_t at, uint32_t person, uint64_t zones, se_result *r, char token[SE_TOKEN_MAX])
{
    unsigned char body[SE_B_PASS_ISSUE];
    const se_region_head *h;
    uint64_t seq = 0;
    uint32_t id, zone;

    token[0] = 0;
    if (se_begin(s, 1) != 0) return -1;
    h = s->h;
    if (!se_data_find(SE_PEOPLE(h), h->n_people, sizeof(se_person), person)) {
        se_end(s);
        return se_refuse(r, "unknown_person", 0);
    }
    if (zones == 0) {
        se_end(s);
        return se_refuse(r, "no_zones", 0);
    }
    for (zone = 1; zone <= SE_ZONE_MAX; zone++) {
        if (((zones >> (zone - 1)) & 1) && !se_data_find(SE_ZONES(h), h->n_zones, sizeof(se_zone), zone)) {
            se_end(s);
            return se_refuse(r, "unknown_zone", zone);
        }
    }
    if (h->n_passes == h->cap_passes) {
        se_end(s);
        return se_refuse(r, "full", 0);
    }
    id = h->n_passes + 1;
    se_put_u32(body, id);
    se_put_u32(body + 4, person);
    se_put_u64(body + 8, zones);
    se_put_i64(body + 16, at);
    if (se_commit(s, SE_K_PASS_ISSUE, body, sizeof body, &seq) != 0) {
        se_end(s);
        return -1;
    }
    se_token(s, SE_PASSES(h) + (id - 1), token);
    se_end(s);
    r->ok = 1;
    r->reason = "";
    r->seq = seq;
    r->id = id;
    r->with = 0;
    return 0;
}

int se_cancel_pass(se *s, int64_t at, uint32_t pass, se_result *r)
{
    unsigned char body[SE_B_PASS_CANCEL];
    const se_region_head *h;
    uint64_t seq = 0;

    if (se_begin(s, 1) != 0) return -1;
    h = s->h;
    if (pass == 0 || pass > h->n_passes) {
        se_end(s);
        return se_refuse(r, "unknown_pass", 0);
    }
    if (SE_PASSES(h)[pass - 1].cancelled) {
        se_end(s);
        return se_refuse(r, "already_cancelled", 0);
    }
    se_put_u32(body, pass);
    se_put_u32(body + 4, 0);
    se_put_i64(body + 8, at);
    if (se_commit(s, SE_K_PASS_CANCEL, body, sizeof body, &seq) != 0) {
        se_end(s);
        return -1;
    }
    se_end(s);
    r->ok = 1;
    r->reason = "";
    r->seq = seq;
    r->id = pass;
    r->with = 0;
    return 0;
}

int se_apply_pass_issue(se *s, const se_log_rec *rec)
{
    se_region_head *h = s->h;
    uint32_t id = se_get_u32(rec->body);
    se_pass *row;

    if (h->n_passes == h->cap_passes) {
        snprintf(s->err, sizeof s->err, "log.bin: record %lu is one pass more than limits.txt allows",
                 (unsigned long)rec->seq);
        return -1;
    }
    if (id != h->n_passes + 1) {
        snprintf(s->err, sizeof s->err, "log.bin: record %lu issues pass %lu where pass %lu comes next",
                 (unsigned long)rec->seq, (unsigned long)id, (unsigned long)h->n_passes + 1);
        return -1;
    }
    row = SE_PASSES(h) + h->n_passes;
    memset(row, 0, sizeof *row);
    row->id = id;
    row->person = se_get_u32(rec->body + 4);
    row->zones = se_get_u64(rec->body + 8);
    row->issued_at = se_get_i64(rec->body + 16);
    row->seq = rec->seq;
    h->n_passes++;
    return 0;
}

int se_apply_pass_cancel(se *s, const se_log_rec *rec)
{
    se_region_head *h = s->h;
    uint32_t id = se_get_u32(rec->body);
    se_pass *row;

    if (id == 0 || id > h->n_passes) {
        snprintf(s->err, sizeof s->err, "log.bin: record %lu cancels pass %lu, which was never issued",
                 (unsigned long)rec->seq, (unsigned long)id);
        return -1;
    }
    row = SE_PASSES(h) + (id - 1);
    if (!row->cancelled) {
        row->cancelled = 1;
        row->cancelled_at = se_get_i64(rec->body + 8);
    }
    return 0;
}
