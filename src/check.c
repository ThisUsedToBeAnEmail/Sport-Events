/* sport-events-check LOG DATA

   Reads a log and the data it was made from, and says whether the rules held. It keeps state of its
   own and shares no decision with the engine: only the record reader and the data reader. */

#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "se_log.h"
#include "se_data.h"

#define CK_RULES 4
#define CK_C1 0
#define CK_C3 1
#define CK_C4 2
#define CK_C5 3

typedef struct ck_session {
    uint32_t id;
    uint32_t venue;
    int64_t start;
    int64_t end;
} ck_session;

typedef struct ck_pass {
    uint32_t id;
    int cancelled;
    uint64_t zones;
    int64_t cancel_at;
    uint64_t cancel_seq;
    int opened;
    int64_t last_open_at;
    uint64_t last_open_seq;
    uint32_t last_open_gate;
} ck_pass;

typedef struct ck_slot {
    uint64_t a;
    uint64_t b;
    uint64_t value;
    int used;
} ck_slot;

typedef struct ck_map {
    ck_slot *slots;
    size_t room;
    size_t count;
} ck_map;

typedef struct ck_rule {
    unsigned long failures;
    char first[400];
} ck_rule;

static const char *const ck_names[CK_RULES] = { "C1", "C3", "C4", "C5" };

static ck_rule ck_rules[CK_RULES];
static ck_session *ck_sessions;
static size_t ck_n_sessions, ck_room_sessions;
static ck_pass *ck_passes;
static size_t ck_n_passes, ck_room_passes;
static ck_map ck_pass_index;
static ck_map ck_scan_index;

static void ck_die(const char *fmt, ...)
{
    va_list ap;

    fputs("sport-events-check: ", stderr);
    va_start(ap, fmt);
    vfprintf(stderr, fmt, ap);
    va_end(ap);
    fputc('\n', stderr);
    exit(2);
}

static void ck_fail(int rule, uint64_t seq, const char *fmt, ...)
{
    ck_rule *r = &ck_rules[rule];
    va_list ap;
    int n;

    if (r->failures++) return;
    n = snprintf(r->first, sizeof r->first, "seq %lu: ", (unsigned long)seq);
    va_start(ap, fmt);
    vsnprintf(r->first + n, sizeof r->first - (size_t)n, fmt, ap);
    va_end(ap);
}

static size_t ck_home(const ck_map *m, uint64_t a, uint64_t b)
{
    uint64_t x = a * 0x9E3779B97F4A7C15ULL;

    x ^= b * 0xC2B2AE3D27D4EB4FULL;
    x ^= x >> 31;
    x *= 0xD6E8FEB86659FD93ULL;
    x ^= x >> 32;
    return (size_t)x & (m->room - 1);
}

static ck_slot *ck_map_slot(const ck_map *m, uint64_t a, uint64_t b)
{
    size_t at = ck_home(m, a, b);

    while (m->slots[at].used && (m->slots[at].a != a || m->slots[at].b != b)) at = (at + 1) & (m->room - 1);
    return m->slots + at;
}

static void ck_map_grow(ck_map *m)
{
    ck_map bigger;
    size_t i;

    bigger.room = m->room ? m->room * 2 : 1024;
    bigger.count = m->count;
    bigger.slots = (ck_slot *)calloc(bigger.room, sizeof(ck_slot));
    if (!bigger.slots) ck_die("out of memory");
    for (i = 0; i < m->room; i++) {
        if (m->slots[i].used) *ck_map_slot(&bigger, m->slots[i].a, m->slots[i].b) = m->slots[i];
    }
    free(m->slots);
    *m = bigger;
}

static ck_slot *ck_map_get(const ck_map *m, uint64_t a, uint64_t b)
{
    ck_slot *slot;

    if (!m->room) return NULL;
    slot = ck_map_slot(m, a, b);
    return slot->used ? slot : NULL;
}

static void ck_map_put(ck_map *m, uint64_t a, uint64_t b, uint64_t value)
{
    ck_slot *slot;

    if ((m->count + 1) * 2 > m->room) ck_map_grow(m);
    slot = ck_map_slot(m, a, b);
    if (!slot->used) m->count++;
    slot->used = 1;
    slot->a = a;
    slot->b = b;
    slot->value = value;
}

static ck_pass *ck_pass_of(uint32_t id)
{
    ck_slot *slot = ck_map_get(&ck_pass_index, id, 0);

    return slot ? ck_passes + slot->value : NULL;
}

static void ck_zone_text(uint64_t zones, char *out, size_t room)
{
    size_t n = 0;
    unsigned zone;

    out[0] = 0;
    for (zone = 1; zone <= SE_ZONE_MAX && n + 4 < room; zone++) {
        if ((zones >> (zone - 1)) & 1) n += (size_t)snprintf(out + n, room - n, n ? " %u" : "%u", zone);
    }
    if (!n) snprintf(out, room, "none");
}

static void ck_session_add(const se_data *data, const se_log_rec *rec)
{
    uint32_t id = se_get_u32(rec->body);
    uint32_t venue = se_get_u32(rec->body + 8);
    int64_t start = se_get_i64(rec->body + 24);
    int64_t end = se_get_i64(rec->body + 32);
    const se_venue *place = (const se_venue *)se_data_find(data->venues, data->n_venues, sizeof(se_venue), venue);
    size_t i;

    if (!place) {
        ck_fail(CK_C1, rec->seq, "session %lu is at venue %lu, which the data does not define", (unsigned long)id,
                (unsigned long)venue);
    }
    for (i = 0; place && i < ck_n_sessions; i++) {
        const ck_session *other = ck_sessions + i;
        uint64_t gap;
        if (other->venue != venue) continue;
        if (start < other->end && other->start < end) {
            ck_fail(CK_C1, rec->seq, "venue %lu session %lu (%ld to %ld) overlaps session %lu (%ld to %ld)",
                    (unsigned long)venue, (unsigned long)id, (long)start, (long)end, (unsigned long)other->id,
                    (long)other->start, (long)other->end);
            continue;
        }
        if (start >= other->end) {
            gap = (uint64_t)start - (uint64_t)other->end;
            if (gap < place->changeover) {
                ck_fail(CK_C1, rec->seq, "venue %lu session %lu starts %lu s after session %lu ends, changeover %lu s",
                        (unsigned long)venue, (unsigned long)id, (unsigned long)gap, (unsigned long)other->id,
                        (unsigned long)place->changeover);
            }
        }
        else {
            gap = (uint64_t)other->start - (uint64_t)end;
            if (gap < place->changeover) {
                ck_fail(CK_C1, rec->seq, "venue %lu session %lu ends %lu s before session %lu starts, changeover %lu s",
                        (unsigned long)venue, (unsigned long)id, (unsigned long)gap, (unsigned long)other->id,
                        (unsigned long)place->changeover);
            }
        }
    }
    if (ck_n_sessions == ck_room_sessions) {
        ck_room_sessions = ck_room_sessions ? ck_room_sessions * 2 : 256;
        ck_sessions = (ck_session *)realloc(ck_sessions, ck_room_sessions * sizeof(ck_session));
        if (!ck_sessions) ck_die("out of memory");
    }
    ck_sessions[ck_n_sessions].id = id;
    ck_sessions[ck_n_sessions].venue = venue;
    ck_sessions[ck_n_sessions].start = start;
    ck_sessions[ck_n_sessions].end = end;
    ck_n_sessions++;
}

static void ck_pass_issue(const se_log_rec *rec)
{
    uint32_t id = se_get_u32(rec->body);
    ck_pass *pass;

    if (ck_pass_of(id)) return;
    if (ck_n_passes == ck_room_passes) {
        ck_room_passes = ck_room_passes ? ck_room_passes * 2 : 256;
        ck_passes = (ck_pass *)realloc(ck_passes, ck_room_passes * sizeof(ck_pass));
        if (!ck_passes) ck_die("out of memory");
    }
    pass = ck_passes + ck_n_passes;
    memset(pass, 0, sizeof *pass);
    pass->id = id;
    pass->zones = se_get_u64(rec->body + 8);
    ck_map_put(&ck_pass_index, id, 0, ck_n_passes);
    ck_n_passes++;
}

static void ck_pass_cancel(const se_log_rec *rec)
{
    ck_pass *pass = ck_pass_of(se_get_u32(rec->body));
    int64_t at = se_get_i64(rec->body + 8);

    if (!pass || pass->cancelled) return;
    pass->cancelled = 1;
    pass->cancel_at = at;
    pass->cancel_seq = rec->seq;
    if (pass->opened && pass->last_open_at > at) {
        ck_fail(CK_C4, pass->last_open_seq, "gate %lu opened for pass %lu at %ld, after its cancel at %ld (seq %lu)",
                (unsigned long)pass->last_open_gate, (unsigned long)pass->id, (long)pass->last_open_at, (long)at,
                (unsigned long)rec->seq);
    }
}

static void ck_scan(const se_data *data, const se_log_rec *rec)
{
    uint32_t scanner = se_get_u32(rec->body);
    uint32_t gate = se_get_u32(rec->body + 4);
    uint64_t scan_seq = se_get_u64(rec->body + 8);
    uint32_t pass_id = se_get_u32(rec->body + 16);
    unsigned outcome = rec->body[20];
    unsigned reason = rec->body[21];
    int64_t at = se_get_i64(rec->body + 24);
    const se_gate *door;
    ck_slot *seen;
    ck_pass *pass;
    char zones[200];

    if (reason != SE_R_FULL) {
        seen = ck_map_get(&ck_scan_index, scanner, scan_seq);
        if (seen) {
            ck_fail(CK_C5, rec->seq, "scanner %lu scan %lu was counted before, at seq %lu", (unsigned long)scanner,
                    (unsigned long)scan_seq, (unsigned long)seen->value);
        }
        else ck_map_put(&ck_scan_index, scanner, scan_seq, rec->seq);
    }
    if (!outcome) return;

    pass = ck_pass_of(pass_id);
    door = (const se_gate *)se_data_find(data->gates, data->n_gates, sizeof(se_gate), gate);
    if (!pass) {
        ck_fail(CK_C3, rec->seq, "gate %lu opened for pass %lu, which was never issued", (unsigned long)gate,
                (unsigned long)pass_id);
        return;
    }
    if (!door) {
        ck_fail(CK_C3, rec->seq, "gate %lu opened for pass %lu, and the data does not define that gate",
                (unsigned long)gate, (unsigned long)pass_id);
    }
    else if (!((pass->zones >> (door->zone - 1)) & 1)) {
        ck_zone_text(pass->zones, zones, sizeof zones);
        ck_fail(CK_C3, rec->seq, "gate %lu in zone %lu opened for pass %lu, whose zones are %s", (unsigned long)gate,
                (unsigned long)door->zone, (unsigned long)pass_id, zones);
    }
    if (pass->cancelled) {
        ck_fail(CK_C4, rec->seq, "gate %lu opened for pass %lu at %ld, after its cancel at %ld (seq %lu)",
                (unsigned long)gate, (unsigned long)pass_id, (long)at, (long)pass->cancel_at,
                (unsigned long)pass->cancel_seq);
    }
    if (!pass->opened || at > pass->last_open_at) {
        pass->opened = 1;
        pass->last_open_at = at;
        pass->last_open_seq = rec->seq;
        pass->last_open_gate = gate;
    }
}

int main(int argc, char **argv)
{
    se_data data;
    se_log_reader reader;
    se_log_rec rec;
    unsigned char *buf = NULL;
    size_t size = 0;
    unsigned long records = 0, scans = 0, marks = 0;
    char err[320];
    int fd, rc, i;
    int failed = 0;
    int torn = 0;

    if (argc != 3) {
        fputs("usage: sport-events-check LOG DATA\n", stderr);
        return 2;
    }
    if (se_data_load(argv[2], &data, err, sizeof err) != 0) ck_die("%s", err);
    fd = open(argv[1], O_RDONLY);
    if (fd < 0) ck_die("cannot open %s: %s", argv[1], strerror(errno));
    if (se_log_slurp(fd, &buf, &size) != 0) ck_die("cannot read %s: %s", argv[1], strerror(errno));
    close(fd);
    if (size == 0) ck_die("%s is empty", argv[1]);

    se_log_reader_init(&reader, buf, size);
    for (;;) {
        rc = se_log_next(&reader, &rec);
        if (rc == SE_LR_END) break;
        if (rc == SE_LR_TORN) {
            torn = 1;
            break;
        }
        if (rc != SE_LR_OK) ck_die("%s: %s", argv[1], reader.err);
        records++;
        switch (rec.kind) {
        case SE_K_HEADER:
            if (memcmp(rec.body, SE_LOG_MAGIC, 8) != 0 || se_get_u32(rec.body + 8) != SE_LOG_LAYOUT) {
                ck_die("%s: layout version %lu, this checker reads version %lu", argv[1],
                       (unsigned long)se_get_u32(rec.body + 8), (unsigned long)SE_LOG_LAYOUT);
            }
            if (memcmp(rec.body + 16, data.digest, 32) != 0) {
                ck_die("%s: made from other data, the data digest differs", argv[1]);
            }
            break;
        case SE_K_SESSION_ADD: ck_session_add(&data, &rec); break;
        case SE_K_PASS_ISSUE: ck_pass_issue(&rec); break;
        case SE_K_PASS_CANCEL: ck_pass_cancel(&rec); break;
        case SE_K_SCAN:
            scans++;
            ck_scan(&data, &rec);
            break;
        case SE_K_MARK: marks++; break;
        default: ck_die("%s: record %lu is of kind %u", argv[1], (unsigned long)rec.seq, (unsigned)rec.kind);
        }
    }
    if (records == 0) ck_die("%s: %s", argv[1], torn ? reader.err : "no records");

    for (i = 0; i < CK_RULES; i++) {
        const ck_rule *r = &ck_rules[i];
        if (!r->failures) printf("%s ok\n", ck_names[i]);
        else if (r->failures == 1) printf("%s FAIL %s\n", ck_names[i], r->first);
        else printf("%s FAIL %s (and %lu more)\n", ck_names[i], r->first, r->failures - 1);
        if (r->failures) failed = 1;
    }
    printf("read %lu records: %lu sessions, %lu passes, %lu scans\n", records, (unsigned long)ck_n_sessions,
           (unsigned long)ck_n_passes, scans);
    if (marks) printf("ignored %lu test marks\n", marks);
    if (torn) printf("ignored a torn last record at byte %lu: %s\n", (unsigned long)reader.off, reader.err);

    free(buf);
    free(ck_sessions);
    free(ck_passes);
    free(ck_pass_index.slots);
    free(ck_scan_index.slots);
    se_data_free(&data);
    return failed;
}
