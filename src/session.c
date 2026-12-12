/* Sessions: a venue holds one at a time, with its changeover time between them. */

#include <stdio.h>
#include <string.h>
#include "se.h"

static int se_time_ok(int64_t t)
{
    return t >= -SE_TIME_MAX && t <= SE_TIME_MAX;
}

int se_schedule(se *s, int64_t at, uint32_t session, uint32_t sport, uint32_t venue, int64_t start, int64_t end,
                int64_t call, se_result *r)
{
    unsigned char body[SE_B_SESSION_ADD];
    const se_region_head *h;
    const se_venue *place;
    const se_session *held;
    uint64_t seq = 0;
    uint32_t i;

    if (se_begin(s, 1) != 0) return -1;
    h = s->h;
    held = SE_SESSIONS(h);
    place = (const se_venue *)se_data_find(SE_VENUES(h), h->n_venues, sizeof(se_venue), venue);
    if (!place) {
        se_end(s);
        return se_refuse(r, "unknown_venue", 0);
    }
    if (!se_data_find(SE_SPORTS(h), h->n_sports, sizeof(se_sport), sport)) {
        se_end(s);
        return se_refuse(r, "unknown_sport", 0);
    }
    for (i = 0; i < h->n_sessions; i++) {
        if (held[i].id == session) {
            se_end(s);
            return se_refuse(r, "session_exists", session);
        }
    }
    if (session == 0 || !se_time_ok(at) || !se_time_ok(start) || !se_time_ok(end) || !se_time_ok(call)
        || end <= start) {
        se_end(s);
        return se_refuse(r, "times", 0);
    }
    if (call >= start) {
        se_end(s);
        return se_refuse(r, "call", 0);
    }
    for (i = 0; i < h->n_sessions; i++) {
        if (held[i].venue == venue && start < held[i].end && held[i].start < end) {
            se_end(s);
            return se_refuse(r, "overlap", held[i].id);
        }
    }
    for (i = 0; i < h->n_sessions; i++) {
        if (held[i].venue != venue) continue;
        if ((start >= held[i].end && start - held[i].end < (int64_t)place->changeover)
            || (end <= held[i].start && held[i].start - end < (int64_t)place->changeover)) {
            se_end(s);
            return se_refuse(r, "changeover", held[i].id);
        }
    }
    if (h->n_sessions == h->cap_sessions) {
        se_end(s);
        return se_refuse(r, "full", 0);
    }

    se_put_u32(body, session);
    se_put_u32(body + 4, sport);
    se_put_u32(body + 8, venue);
    se_put_u32(body + 12, 0);
    se_put_i64(body + 16, at);
    se_put_i64(body + 24, start);
    se_put_i64(body + 32, end);
    se_put_i64(body + 40, call);
    if (se_commit(s, SE_K_SESSION_ADD, body, sizeof body, &seq) != 0) {
        se_end(s);
        return -1;
    }
    se_end(s);
    r->ok = 1;
    r->reason = "";
    r->seq = seq;
    r->id = session;
    r->with = 0;
    return 0;
}

int se_apply_session(se *s, const se_log_rec *rec)
{
    se_region_head *h = s->h;
    se_session *row;

    if (h->n_sessions == h->cap_sessions) {
        snprintf(s->err, sizeof s->err, "log.bin: record %lu is one session more than limits.txt allows",
                 (unsigned long)rec->seq);
        return -1;
    }
    row = SE_SESSIONS(h) + h->n_sessions;
    memset(row, 0, sizeof *row);
    row->id = se_get_u32(rec->body);
    row->sport = se_get_u32(rec->body + 4);
    row->venue = se_get_u32(rec->body + 8);
    row->at = se_get_i64(rec->body + 16);
    row->start = se_get_i64(rec->body + 24);
    row->end = se_get_i64(rec->body + 32);
    row->call = se_get_i64(rec->body + 40);
    row->seq = rec->seq;
    h->n_sessions++;
    return 0;
}
