/* Reads a city and its sports from plain text, one record a line: a kind, then key=value pairs. */

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "se_data.h"
#include "sha256.h"

#define SE_MAX_PAIRS 12

typedef struct se_pair {
    const char *key;
    const char *value;
    int used;
} se_pair;

typedef struct se_line {
    const char *file;
    int number;
    const char *kind;
    se_pair pairs[SE_MAX_PAIRS];
    int n_pairs;
    char *err;
    size_t err_len;
} se_line;

typedef struct se_table {
    void *rows;
    int *lines;
    uint32_t count;
    uint32_t room;
    size_t row_size;
    const char *kind;
    const char *file;
} se_table;

typedef struct se_seen {
    uint32_t id;
    int line;
} se_seen;

static int se_fail(se_line *ln, const char *fmt, ...)
{
    va_list ap;
    int n;

    n = snprintf(ln->err, ln->err_len, "%s line %d: ", ln->file, ln->number);
    if (n < 0 || (size_t)n >= ln->err_len) return -1;
    va_start(ap, fmt);
    vsnprintf(ln->err + n, ln->err_len - (size_t)n, fmt, ap);
    va_end(ap);
    return -1;
}

static int se_split(se_line *ln, char *text)
{
    char *p = text;
    char *token;
    char *equals;
    int i;

    ln->n_pairs = 0;
    ln->kind = p;
    p = strchr(p, ' ');
    if (p) *p++ = 0;
    if (!*ln->kind) return se_fail(ln, "the line starts with a space");
    while (p) {
        token = p;
        p = strchr(p, ' ');
        if (p) *p++ = 0;
        if (!*token) return se_fail(ln, "%s: two spaces together, or a space at the end", ln->kind);
        equals = strchr(token, '=');
        if (!equals || equals == token) return se_fail(ln, "%s: '%s' is not key=value", ln->kind, token);
        *equals = 0;
        if (!equals[1]) return se_fail(ln, "%s: key %s has no value", ln->kind, token);
        for (i = 0; i < ln->n_pairs; i++) {
            if (strcmp(ln->pairs[i].key, token) == 0) return se_fail(ln, "%s: key %s is given twice", ln->kind, token);
        }
        if (ln->n_pairs == SE_MAX_PAIRS) return se_fail(ln, "%s: more keys than any kind takes", ln->kind);
        ln->pairs[ln->n_pairs].key = token;
        ln->pairs[ln->n_pairs].value = equals + 1;
        ln->pairs[ln->n_pairs].used = 0;
        ln->n_pairs++;
    }
    return 0;
}

static const char *se_find_value(se_line *ln, const char *key)
{
    int i;

    for (i = 0; i < ln->n_pairs; i++) {
        if (strcmp(ln->pairs[i].key, key) == 0) {
            ln->pairs[i].used = 1;
            return ln->pairs[i].value;
        }
    }
    return NULL;
}

static const char *se_need_value(se_line *ln, const char *key)
{
    const char *value = se_find_value(ln, key);

    if (!value) se_fail(ln, "%s: missing key %s", ln->kind, key);
    return value;
}

static int se_all_used(se_line *ln)
{
    int i;

    for (i = 0; i < ln->n_pairs; i++) {
        if (!ln->pairs[i].used) return se_fail(ln, "%s: unknown key %s", ln->kind, ln->pairs[i].key);
    }
    return 0;
}

static int se_number(se_line *ln, const char *key, const char *value, int64_t lo, int64_t hi, int64_t *out)
{
    const char *p = value;
    int negative = 0;
    int digits = 0;
    int64_t n = 0;

    if (*p == '-') {
        negative = 1;
        p++;
    }
    for (; *p; p++) {
        if (*p < '0' || *p > '9' || ++digits > 10) {
            return se_fail(ln, "%s: %s %s is not a whole number", ln->kind, key, value);
        }
        n = n * 10 + (*p - '0');
    }
    if (!digits) return se_fail(ln, "%s: %s %s is not a whole number", ln->kind, key, value);
    if (negative) n = -n;
    if (n < lo) return se_fail(ln, "%s: %s %s is below %ld", ln->kind, key, value, (long)lo);
    if (n > hi) return se_fail(ln, "%s: %s %s is past %ld", ln->kind, key, value, (long)hi);
    *out = n;
    return 0;
}

static int se_get_u32(se_line *ln, const char *key, uint32_t lo, uint32_t hi, uint32_t *out)
{
    const char *value = se_need_value(ln, key);
    int64_t n;

    if (!value || se_number(ln, key, value, (int64_t)lo, (int64_t)hi, &n) != 0) return -1;
    *out = (uint32_t)n;
    return 0;
}

static int se_get_i32(se_line *ln, const char *key, int32_t *out)
{
    const char *value = se_need_value(ln, key);
    int64_t n;

    if (!value || se_number(ln, key, value, -0x7fffffff, 0x7fffffff, &n) != 0) return -1;
    *out = (int32_t)n;
    return 0;
}

static int se_get_text(se_line *ln, const char *key, char *dst, size_t room)
{
    const char *value = se_need_value(ln, key);
    size_t len;

    if (!value) return -1;
    len = strlen(value);
    if (len >= room) return se_fail(ln, "%s: %s is longer than %lu bytes", ln->kind, key, (unsigned long)(room - 1));
    memset(dst, 0, room);
    memcpy(dst, value, len);
    return 0;
}

static void *se_table_add(se_table *t, se_line *ln)
{
    void *row;

    if (t->count == t->room) {
        uint32_t room = t->room ? t->room * 2 : 16;
        void *rows = realloc(t->rows, (size_t)room * t->row_size);
        int *lines;
        if (!rows) {
            se_fail(ln, "out of memory");
            return NULL;
        }
        t->rows = rows;
        lines = (int *)realloc(t->lines, (size_t)room * sizeof(int));
        if (!lines) {
            se_fail(ln, "out of memory");
            return NULL;
        }
        t->lines = lines;
        t->room = room;
    }
    row = (char *)t->rows + (size_t)t->count * t->row_size;
    memset(row, 0, t->row_size);
    t->lines[t->count] = ln->number;
    t->count++;
    return row;
}

static int se_table_has(const se_table *t, uint32_t id)
{
    uint32_t i;

    for (i = 0; i < t->count; i++) {
        if (*(const uint32_t *)((const char *)t->rows + (size_t)i * t->row_size) == id) return 1;
    }
    return 0;
}

/* Reads the id of the row just added. In a table small enough to walk, an id already there is refused
   on its own line. se_table_close catches the same in a table of any size. */
static int se_get_id(se_line *ln, const se_table *t, uint32_t hi, uint32_t *out)
{
    uint32_t i;

    if (se_get_u32(ln, "id", 1, hi, out) != 0) return -1;
    if (t->count > 4096) return 0;
    for (i = 0; i + 1 < t->count; i++) {
        if (*(const uint32_t *)((const char *)t->rows + (size_t)i * t->row_size) == *out) {
            return se_fail(ln, "%s: id %lu is already defined on line %d", ln->kind, (unsigned long)*out, t->lines[i]);
        }
    }
    return 0;
}

static int se_by_seen(const void *a, const void *b)
{
    const se_seen *x = (const se_seen *)a;
    const se_seen *y = (const se_seen *)b;

    if (x->id != y->id) return x->id < y->id ? -1 : 1;
    return x->line < y->line ? -1 : x->line > y->line;
}

static int se_by_id(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a;
    uint32_t y = *(const uint32_t *)b;

    return x < y ? -1 : x > y;
}

static int se_table_close(se_table *t, char *err, size_t err_len)
{
    se_seen *seen;
    uint32_t i;

    if (t->count == 0) return 0;
    seen = (se_seen *)malloc((size_t)t->count * sizeof(se_seen));
    if (!seen) {
        snprintf(err, err_len, "%s: out of memory", t->file);
        return -1;
    }
    for (i = 0; i < t->count; i++) {
        seen[i].id = *(const uint32_t *)((const char *)t->rows + (size_t)i * t->row_size);
        seen[i].line = t->lines[i];
    }
    qsort(seen, t->count, sizeof(se_seen), se_by_seen);
    for (i = 1; i < t->count; i++) {
        if (seen[i].id == seen[i - 1].id) {
            snprintf(err, err_len, "%s line %d: %s: id %lu is already defined on line %d", t->file, seen[i].line,
                     t->kind, (unsigned long)seen[i].id, seen[i - 1].line);
            free(seen);
            return -1;
        }
    }
    free(seen);
    qsort(t->rows, t->count, t->row_size, se_by_id);
    return 0;
}

static int se_is_date(const char *s)
{
    int i;

    if (strlen(s) != 10) return 0;
    for (i = 0; i < 10; i++) {
        if (i == 4 || i == 7) {
            if (s[i] != '-') return 0;
        }
        else if (s[i] < '0' || s[i] > '9') return 0;
    }
    return 1;
}

static int se_is_offset(const char *s)
{
    int i;

    if (strlen(s) != 5 || (s[0] != '+' && s[0] != '-')) return 0;
    for (i = 1; i < 5; i++) {
        if (s[i] < '0' || s[i] > '9') return 0;
    }
    return 1;
}

typedef struct se_load {
    se_data *data;
    se_table zones, venues, gates, sports, events, people;
    int cities;
    int limits;
} se_load;

static int se_take(se_load *ld, se_line *ln)
{
    const char *kind = ln->kind;
    const char *file = ln->file;
    int in_city = strcmp(file, "city.txt") == 0;
    int in_sport = strcmp(file, "sport.txt") == 0;
    int in_people = strcmp(file, "people.txt") == 0;
    int in_limits = strcmp(file, "limits.txt") == 0;

    if (in_city && strcmp(kind, "city") == 0) {
        se_data *d = ld->data;
        if (ld->cities++) return se_fail(ln, "city: a second city");
        if (se_get_text(ln, "name", d->city, sizeof d->city) != 0) return -1;
        if (se_get_text(ln, "day0", d->day0, sizeof d->day0) != 0) return -1;
        if (!se_is_date(d->day0)) return se_fail(ln, "city: day0 %s is not a date as 2027-07-20", d->day0);
        if (se_get_text(ln, "tz", d->tz, sizeof d->tz) != 0) return -1;
        if (!se_is_offset(d->tz)) return se_fail(ln, "city: tz %s is not an offset as +0100", d->tz);
        return se_all_used(ln);
    }
    if (in_city && strcmp(kind, "zone") == 0) {
        se_zone *z = (se_zone *)se_table_add(&ld->zones, ln);
        if (!z) return -1;
        if (se_get_id(ln, &ld->zones, SE_ZONE_MAX, &z->id) != 0) return -1;
        if (se_get_text(ln, "name", z->name, sizeof z->name) != 0) return -1;
        return se_all_used(ln);
    }
    if (in_city && strcmp(kind, "venue") == 0) {
        se_venue *v = (se_venue *)se_table_add(&ld->venues, ln);
        if (!v) return -1;
        if (se_get_id(ln, &ld->venues, 0xffffffffu, &v->id) != 0) return -1;
        if (se_get_text(ln, "name", v->name, sizeof v->name) != 0) return -1;
        if (se_get_u32(ln, "changeover", 0, 0xffffffffu, &v->changeover) != 0) return -1;
        if (se_get_u32(ln, "capacity", 0, 0xffffffffu, &v->capacity) != 0) return -1;
        if (se_get_i32(ln, "x", &v->x) != 0) return -1;
        if (se_get_i32(ln, "y", &v->y) != 0) return -1;
        return se_all_used(ln);
    }
    if (in_city && strcmp(kind, "gate") == 0) {
        se_gate *g = (se_gate *)se_table_add(&ld->gates, ln);
        if (!g) return -1;
        if (se_get_id(ln, &ld->gates, 0xffffffffu, &g->id) != 0) return -1;
        if (se_get_u32(ln, "venue", 1, 0xffffffffu, &g->venue) != 0) return -1;
        if (!se_table_has(&ld->venues, g->venue)) {
            return se_fail(ln, "gate: venue %lu is not defined", (unsigned long)g->venue);
        }
        if (se_get_u32(ln, "zone", 1, SE_ZONE_MAX, &g->zone) != 0) return -1;
        if (!se_table_has(&ld->zones, g->zone)) return se_fail(ln, "gate: zone %lu is not defined", (unsigned long)g->zone);
        if (se_get_text(ln, "name", g->name, sizeof g->name) != 0) return -1;
        return se_all_used(ln);
    }
    if (in_sport && strcmp(kind, "sport") == 0) {
        se_sport *s = (se_sport *)se_table_add(&ld->sports, ln);
        if (!s) return -1;
        if (se_get_id(ln, &ld->sports, 0xffffffffu, &s->id) != 0) return -1;
        if (se_get_text(ln, "name", s->name, sizeof s->name) != 0) return -1;
        return se_all_used(ln);
    }
    if (in_sport && strcmp(kind, "event") == 0) {
        se_event *e = (se_event *)se_table_add(&ld->events, ln);
        if (!e) return -1;
        if (se_get_id(ln, &ld->events, 0xffffffffu, &e->id) != 0) return -1;
        if (se_get_u32(ln, "sport", 1, 0xffffffffu, &e->sport) != 0) return -1;
        if (!se_table_has(&ld->sports, e->sport)) {
            return se_fail(ln, "event: sport %lu is not defined", (unsigned long)e->sport);
        }
        if (se_get_text(ln, "name", e->name, sizeof e->name) != 0) return -1;
        return se_all_used(ln);
    }
    if (in_people && strcmp(kind, "person") == 0) {
        se_person *p = (se_person *)se_table_add(&ld->people, ln);
        char role[16];
        const char *sport;
        int64_t n;
        if (!p) return -1;
        if (se_get_id(ln, &ld->people, 0xffffffffu, &p->id) != 0) return -1;
        if (se_get_text(ln, "name", p->name, sizeof p->name) != 0) return -1;
        if (se_get_text(ln, "role", role, sizeof role) != 0) return -1;
        if (strcmp(role, "athlete") == 0) p->role = SE_ROLE_ATHLETE;
        else if (strcmp(role, "official") == 0) p->role = SE_ROLE_OFFICIAL;
        else return se_fail(ln, "person: role %s is not athlete or official", role);
        sport = se_find_value(ln, "sport");
        if (!sport && p->role == SE_ROLE_ATHLETE) return se_fail(ln, "person: missing key sport");
        if (sport) {
            if (se_number(ln, "sport", sport, 1, 0xffffffffLL, &n) != 0) return -1;
            p->sport = (uint32_t)n;
            if (!se_table_has(&ld->sports, p->sport)) {
                return se_fail(ln, "person: sport %lu is not defined", (unsigned long)p->sport);
            }
        }
        return se_all_used(ln);
    }
    if (in_limits && strcmp(kind, "limits") == 0) {
        se_data *d = ld->data;
        if (ld->limits++) return se_fail(ln, "limits: a second limits line");
        if (se_get_u32(ln, "sessions", 1, SE_LIMIT_MAX, &d->lim_sessions) != 0) return -1;
        if (se_get_u32(ln, "passes", 1, SE_LIMIT_MAX, &d->lim_passes) != 0) return -1;
        if (se_get_u32(ln, "scans", 1, SE_LIMIT_MAX, &d->lim_scans) != 0) return -1;
        return se_all_used(ln);
    }
    return se_fail(ln, "unknown kind %s", kind);
}

static int se_read_file(se_load *ld, const char *dir, const char *name, se_sha256 *sum, char *err, size_t err_len)
{
    char path[1024];
    unsigned char size_le[8];
    FILE *fh;
    char *text = NULL;
    size_t len = 0;
    size_t room = 0;
    size_t at;
    se_line ln;
    int i;
    int rc = 0;

    if (snprintf(path, sizeof path, "%s/%s", dir, name) >= (int)sizeof path) {
        snprintf(err, err_len, "%s: the path is too long", name);
        return -1;
    }
    fh = fopen(path, "rb");
    if (!fh) {
        snprintf(err, err_len, "%s: cannot read %s: %s", name, path, strerror(errno));
        return -1;
    }
    for (;;) {
        size_t got;
        if (len + 4096 + 1 > room) {
            char *grown;
            room = room ? room * 2 : 8192;
            grown = (char *)realloc(text, room);
            if (!grown) {
                free(text);
                fclose(fh);
                snprintf(err, err_len, "%s: out of memory", name);
                return -1;
            }
            text = grown;
        }
        got = fread(text + len, 1, 4096, fh);
        len += got;
        if (got < 4096) break;
    }
    if (ferror(fh)) {
        snprintf(err, err_len, "%s: cannot read %s: %s", name, path, strerror(errno));
        fclose(fh);
        free(text);
        return -1;
    }
    fclose(fh);
    text[len] = 0;

    for (i = 0; i < 8; i++) size_le[i] = (unsigned char)((uint64_t)len >> (8 * i));
    se_sha256_update(sum, name, strlen(name) + 1);
    se_sha256_update(sum, size_le, 8);
    se_sha256_update(sum, text, len);

    ln.file = name;
    ln.number = 0;
    ln.err = err;
    ln.err_len = err_len;
    at = 0;
    while (at < len && rc == 0) {
        char *line = text + at;
        char *end = (char *)memchr(line, '\n', len - at);
        size_t line_len = end ? (size_t)(end - line) : len - at;
        size_t k;

        ln.number++;
        ln.kind = "";
        at += line_len + (end ? 1 : 0);
        line[line_len] = 0;
        if (line_len == 0 || (line_len >= 2 && line[0] == '-' && line[1] == '-')) continue;
        for (k = 0; k < line_len; k++) {
            if ((unsigned char)line[k] < 0x20 || line[k] == 0x7f) {
                rc = se_fail(&ln, "a control character, byte %d", (int)(unsigned char)line[k]);
                break;
            }
        }
        if (rc == 0) rc = se_split(&ln, line);
        if (rc == 0) rc = se_take(ld, &ln);
    }
    free(text);
    return rc;
}

static void se_table_init(se_table *t, size_t row_size, const char *kind, const char *file)
{
    memset(t, 0, sizeof *t);
    t->row_size = row_size;
    t->kind = kind;
    t->file = file;
}

int se_data_load(const char *dir, se_data *out, char *err, size_t err_len)
{
    static const char *const files[4] = { "city.txt", "sport.txt", "people.txt", "limits.txt" };
    se_load ld;
    se_sha256 sum;
    se_table *tables[6];
    int i;
    int rc = 0;

    memset(out, 0, sizeof *out);
    memset(&ld, 0, sizeof ld);
    ld.data = out;
    se_table_init(&ld.zones, sizeof(se_zone), "zone", "city.txt");
    se_table_init(&ld.venues, sizeof(se_venue), "venue", "city.txt");
    se_table_init(&ld.gates, sizeof(se_gate), "gate", "city.txt");
    se_table_init(&ld.sports, sizeof(se_sport), "sport", "sport.txt");
    se_table_init(&ld.events, sizeof(se_event), "event", "sport.txt");
    se_table_init(&ld.people, sizeof(se_person), "person", "people.txt");
    tables[0] = &ld.zones; tables[1] = &ld.venues; tables[2] = &ld.gates;
    tables[3] = &ld.sports; tables[4] = &ld.events; tables[5] = &ld.people;

    se_sha256_init(&sum);
    for (i = 0; i < 4 && rc == 0; i++) rc = se_read_file(&ld, dir, files[i], &sum, err, err_len);
    for (i = 0; i < 6 && rc == 0; i++) rc = se_table_close(tables[i], err, err_len);
    if (rc == 0 && ld.cities != 1) {
        snprintf(err, err_len, "city.txt: no city line");
        rc = -1;
    }
    if (rc == 0 && ld.limits != 1) {
        snprintf(err, err_len, "limits.txt: no limits line");
        rc = -1;
    }
    for (i = 0; i < 6; i++) free(tables[i]->lines);

    out->zones = (se_zone *)ld.zones.rows;       out->n_zones = ld.zones.count;
    out->venues = (se_venue *)ld.venues.rows;    out->n_venues = ld.venues.count;
    out->gates = (se_gate *)ld.gates.rows;       out->n_gates = ld.gates.count;
    out->sports = (se_sport *)ld.sports.rows;    out->n_sports = ld.sports.count;
    out->events = (se_event *)ld.events.rows;    out->n_events = ld.events.count;
    out->people = (se_person *)ld.people.rows;   out->n_people = ld.people.count;
    if (rc != 0) {
        se_data_free(out);
        return -1;
    }
    se_sha256_final(&sum, out->digest);
    return 0;
}

void se_data_free(se_data *data)
{
    free(data->zones);
    free(data->venues);
    free(data->gates);
    free(data->sports);
    free(data->events);
    free(data->people);
    data->zones = NULL;
    data->venues = NULL;
    data->gates = NULL;
    data->sports = NULL;
    data->events = NULL;
    data->people = NULL;
    data->n_zones = data->n_venues = data->n_gates = data->n_sports = data->n_events = data->n_people = 0;
}

const void *se_data_find(const void *rows, uint32_t count, size_t row_size, uint32_t id)
{
    uint32_t lo = 0;
    uint32_t hi = count;

    while (lo < hi) {
        uint32_t mid = lo + (hi - lo) / 2;
        const void *row = (const char *)rows + (size_t)mid * row_size;
        uint32_t have = *(const uint32_t *)row;
        if (have == id) return row;
        if (have < id) lo = mid + 1;
        else hi = mid;
    }
    return NULL;
}

const char *se_role_name(uint32_t role)
{
    return role == SE_ROLE_ATHLETE ? "athlete" : role == SE_ROLE_OFFICIAL ? "official" : "";
}
