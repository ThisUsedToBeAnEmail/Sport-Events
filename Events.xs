#define PERL_NO_GET_CONTEXT
#include "EXTERN.h"
#include "perl.h"
#include "XSUB.h"

#include "se.h"

static se *se_of(pTHX_ SV *self)
{
    se *s;

    if (!sv_isobject(self) || !sv_derived_from(self, "Sport::Events")) croak("not a Sport::Events object");
    s = INT2PTR(se *, SvIV(SvRV(self)));
    if (!s) croak("Sport::Events: the run is closed");
    return s;
}

static void se_args(pTHX_ SV **list, I32 count, const char *call, const char *const *names, int n_names, SV **out)
{
    I32 i;
    int k;

    if (count & 1) croak("Sport::Events::%s takes name => value pairs", call);
    for (k = 0; k < n_names; k++) out[k] = NULL;
    for (i = 0; i < count; i += 2) {
        STRLEN len;
        const char *name = SvPV(list[i], len);
        for (k = 0; k < n_names; k++) {
            if (strlen(names[k]) == len && memcmp(names[k], name, len) == 0) break;
        }
        if (k == n_names) croak("Sport::Events::%s does not take %s", call, name);
        out[k] = list[i + 1];
    }
    for (k = 0; k < n_names; k++) {
        if (!out[k] || !SvOK(out[k])) croak("Sport::Events::%s needs %s", call, names[k]);
    }
}

static NV se_whole(pTHX_ SV *sv, const char *call, const char *name, NV lo, NV hi)
{
    NV n;

    if (SvROK(sv) || !looks_like_number(sv)) croak("Sport::Events::%s: %s must be a whole number", call, name);
    n = SvNV(sv);
    if (n != n || n < lo || n > hi || n != Perl_floor(n)) {
        croak("Sport::Events::%s: %s must be a whole number from %.0f to %.0f", call, name, lo, hi);
    }
    return n;
}

static uint32_t se_u32(pTHX_ SV *sv, const char *call, const char *name)
{
    return (uint32_t)se_whole(aTHX_ sv, call, name, 0, (NV)(uint32_t)-1);
}

static int64_t se_i64(pTHX_ SV *sv, const char *call, const char *name)
{
    return (int64_t)se_whole(aTHX_ sv, call, name, -(NV)SE_TIME_MAX, (NV)SE_TIME_MAX);
}

static uint64_t se_u64(pTHX_ SV *sv, const char *call, const char *name)
{
    if (SvIOK(sv) && !SvNOK(sv) && !SvROK(sv)) {
        if (SvIsUV(sv)) return (uint64_t)SvUV(sv);
        if (SvIV(sv) >= 0) return (uint64_t)SvIV(sv);
    }
    return (uint64_t)se_whole(aTHX_ sv, call, name, 0, (NV)((uint64_t)1 << 53));
}

static uint64_t se_zone_set(pTHX_ SV *sv, const char *call)
{
    AV *list;
    SSize_t i, top;
    uint64_t set = 0;

    if (!SvROK(sv) || SvTYPE(SvRV(sv)) != SVt_PVAV) croak("Sport::Events::%s: zones must be an array of zone ids", call);
    list = (AV *)SvRV(sv);
    top = av_len(list);
    for (i = 0; i <= top; i++) {
        SV **item = av_fetch(list, i, 0);
        uint32_t zone;
        if (!item || !SvOK(*item)) croak("Sport::Events::%s: zones must be an array of zone ids", call);
        zone = (uint32_t)se_whole(aTHX_ *item, call, "a zone", 1, (NV)SE_ZONE_MAX);
        set |= (uint64_t)1 << (zone - 1);
    }
    return set;
}

static void se_notes(pTHX_ se *s)
{
    if (s->sync_note) {
        s->sync_note = 0;
        warn("Sport::Events: F_FULLFSYNC is not available for this run directory, fsync is used\n");
    }
}

static SV *se_name(pTHX_ const char *name)
{
    SV *sv = newSVpv(name, 0);

    SvUTF8_on(sv);
    if (!sv_utf8_decode(sv)) SvUTF8_off(sv);
    return sv;
}

static SV *se_answer(pTHX_ const se_result *r, const char *id_name, const char *with_name)
{
    HV *hv = newHV();

    (void)hv_stores(hv, "ok", newSViv(r->ok));
    if (r->ok) {
        (void)hv_stores(hv, "seq", newSVuv((UV)r->seq));
        if (id_name) (void)hv_store(hv, id_name, (I32)strlen(id_name), newSVuv(r->id), 0);
    }
    else {
        (void)hv_stores(hv, "reason", newSVpv(r->reason, 0));
        if (r->with && with_name) (void)hv_store(hv, with_name, (I32)strlen(with_name), newSVuv(r->with), 0);
    }
    return newRV_noinc((SV *)hv);
}

static SV *se_zone_list(pTHX_ uint64_t set)
{
    AV *av = newAV();
    uint32_t zone;

    for (zone = 1; zone <= SE_ZONE_MAX; zone++) {
        if ((set >> (zone - 1)) & 1) av_push(av, newSVuv(zone));
    }
    return newRV_noinc((SV *)av);
}

static SV *se_pass_sv(pTHX_ const se *s, const se_pass *p)
{
    HV *hv = newHV();
    char token[SE_TOKEN_MAX];

    se_token(s, p, token);
    (void)hv_stores(hv, "id", newSVuv(p->id));
    (void)hv_stores(hv, "person", newSVuv(p->person));
    (void)hv_stores(hv, "zones", se_zone_list(aTHX_ p->zones));
    (void)hv_stores(hv, "issued_at", newSViv((IV)p->issued_at));
    (void)hv_stores(hv, "cancelled", newSViv(p->cancelled ? 1 : 0));
    (void)hv_stores(hv, "cancelled_at", p->cancelled ? newSViv((IV)p->cancelled_at) : newSV(0));
    (void)hv_stores(hv, "token", newSVpv(token, 0));
    (void)hv_stores(hv, "seq", newSVuv((UV)p->seq));
    return newRV_noinc((SV *)hv);
}

static SV *se_scan_sv(pTHX_ const se_scan *c)
{
    HV *hv = newHV();

    (void)hv_stores(hv, "scanner", newSVuv(c->scanner));
    (void)hv_stores(hv, "seq", newSVuv((UV)c->scan_seq));
    (void)hv_stores(hv, "gate", newSVuv(c->gate));
    (void)hv_stores(hv, "pass", newSVuv(c->pass));
    (void)hv_stores(hv, "open", newSViv(c->outcome ? 1 : 0));
    (void)hv_stores(hv, "reason", c->reason ? newSVpv(se_reason_name(c->reason), 0) : newSV(0));
    (void)hv_stores(hv, "at", newSViv((IV)c->at));
    (void)hv_stores(hv, "log_seq", newSVuv((UV)c->seq));
    return newRV_noinc((SV *)hv);
}

static int se_by_log_seq(const void *a, const void *b)
{
    const se_scan *x = *(const se_scan *const *)a;
    const se_scan *y = *(const se_scan *const *)b;

    return x->seq < y->seq ? -1 : x->seq > y->seq;
}

static SV *se_scan_list(pTHX_ se *s, int by_pass, uint32_t pass)
{
    const se_region_head *h = s->h;
    const se_scan *slots = SE_SCANS(h);
    const se_scan **found;
    AV *av = newAV();
    uint32_t i, n = 0;

    Newx(found, h->n_scans ? h->n_scans : 1, const se_scan *);
    for (i = 0; i < h->scan_slots && n < h->n_scans; i++) {
        if (slots[i].used && (!by_pass || slots[i].pass == pass)) found[n++] = slots + i;
    }
    qsort((void *)found, n, sizeof *found, se_by_log_seq);
    for (i = 0; i < n; i++) av_push(av, se_scan_sv(aTHX_ found[i]));
    Safefree(found);
    return newRV_noinc((SV *)av);
}

#define SE_READ(s, call) \
    STMT_START { if (se_begin((s), 0) != 0) croak("Sport::Events::%s: %s", (call), (s)->err); } STMT_END

MODULE = Sport::Events    PACKAGE = Sport::Events

PROTOTYPES: DISABLE

const char *
engine_version()
  CODE:
    RETVAL = se_version();
  OUTPUT:
    RETVAL

int
_test_hooks()
  CODE:
    RETVAL = se_test_hooks();
  OUTPUT:
    RETVAL

int
CLONE_SKIP(...)
  CODE:
    RETVAL = 1;
  OUTPUT:
    RETVAL

SV *
open(class, ...)
    SV *class
  PREINIT:
    static const char *const names[] = { "run", "data", "key" };
    SV *arg[3];
    char err[320];
    const char *key;
    STRLEN key_len;
    se *s;
  CODE:
    se_args(aTHX_ &ST(1), items - 1, "open", names, 3, arg);
    key = SvPVbyte(arg[2], key_len);
    err[0] = 0;
    s = se_open(SvPV_nolen(arg[0]), SvPV_nolen(arg[1]), (const unsigned char *)key, key_len, err, sizeof err);
    if (!s) croak("Sport::Events->open: %s", err);
    se_notes(aTHX_ s);
    RETVAL = newSV(0);
    sv_setref_pv(RETVAL, SvPV_nolen(class), (void *)s);
  OUTPUT:
    RETVAL

void
close(self)
    SV *self
  PREINIT:
    se *s;
  CODE:
    s = se_of(aTHX_ self);
    se_close(s);
    sv_setiv(SvRV(self), 0);

void
DESTROY(self)
    SV *self
  PREINIT:
    se *s;
  CODE:
    if (sv_isobject(self)) {
        s = INT2PTR(se *, SvIV(SvRV(self)));
        if (s) se_close(s);
        sv_setiv(SvRV(self), 0);
    }

SV *
schedule(self, ...)
    SV *self
  PREINIT:
    static const char *const names[] = { "at", "session", "sport", "venue", "start", "end", "call" };
    SV *arg[7];
    se_result r;
    se *s;
  CODE:
    s = se_of(aTHX_ self);
    se_args(aTHX_ &ST(1), items - 1, "schedule", names, 7, arg);
    if (se_schedule(s, se_i64(aTHX_ arg[0], "schedule", "at"), se_u32(aTHX_ arg[1], "schedule", "session"),
                    se_u32(aTHX_ arg[2], "schedule", "sport"), se_u32(aTHX_ arg[3], "schedule", "venue"),
                    se_i64(aTHX_ arg[4], "schedule", "start"), se_i64(aTHX_ arg[5], "schedule", "end"),
                    se_i64(aTHX_ arg[6], "schedule", "call"), &r) != 0) {
        croak("Sport::Events::schedule: %s", s->err);
    }
    se_notes(aTHX_ s);
    RETVAL = se_answer(aTHX_ &r, "session", "with");
  OUTPUT:
    RETVAL

SV *
issue_pass(self, ...)
    SV *self
  PREINIT:
    static const char *const names[] = { "at", "person", "zones" };
    SV *arg[3];
    char token[SE_TOKEN_MAX];
    se_result r;
    se *s;
  CODE:
    s = se_of(aTHX_ self);
    se_args(aTHX_ &ST(1), items - 1, "issue_pass", names, 3, arg);
    if (se_issue_pass(s, se_i64(aTHX_ arg[0], "issue_pass", "at"), se_u32(aTHX_ arg[1], "issue_pass", "person"),
                      se_zone_set(aTHX_ arg[2], "issue_pass"), &r, token) != 0) {
        croak("Sport::Events::issue_pass: %s", s->err);
    }
    se_notes(aTHX_ s);
    RETVAL = se_answer(aTHX_ &r, "pass", "zone");
    if (r.ok) (void)hv_stores((HV *)SvRV(RETVAL), "token", newSVpv(token, 0));
  OUTPUT:
    RETVAL

SV *
cancel_pass(self, ...)
    SV *self
  PREINIT:
    static const char *const names[] = { "at", "pass" };
    SV *arg[2];
    se_result r;
    se *s;
  CODE:
    s = se_of(aTHX_ self);
    se_args(aTHX_ &ST(1), items - 1, "cancel_pass", names, 2, arg);
    if (se_cancel_pass(s, se_i64(aTHX_ arg[0], "cancel_pass", "at"), se_u32(aTHX_ arg[1], "cancel_pass", "pass"),
                       &r) != 0) {
        croak("Sport::Events::cancel_pass: %s", s->err);
    }
    se_notes(aTHX_ s);
    RETVAL = se_answer(aTHX_ &r, "pass", NULL);
  OUTPUT:
    RETVAL

SV *
scan(self, ...)
    SV *self
  PREINIT:
    static const char *const names[] = { "at", "scanner", "seq", "gate", "token" };
    SV *arg[5];
    se_scan_result r;
    const char *token;
    STRLEN token_len;
    HV *hv;
    se *s;
  CODE:
    s = se_of(aTHX_ self);
    se_args(aTHX_ &ST(1), items - 1, "scan", names, 5, arg);
    if (SvROK(arg[4])) croak("Sport::Events::scan: token must be a string");
    token = SvPV(arg[4], token_len);
    if (se_scan_gate(s, se_i64(aTHX_ arg[0], "scan", "at"), se_u32(aTHX_ arg[1], "scan", "scanner"),
                     se_u64(aTHX_ arg[2], "scan", "seq"), se_u32(aTHX_ arg[3], "scan", "gate"), token,
                     (size_t)token_len, &r) != 0) {
        croak("Sport::Events::scan: %s", s->err);
    }
    se_notes(aTHX_ s);
    hv = newHV();
    (void)hv_stores(hv, "ok", newSViv(r.open ? 1 : 0));
    (void)hv_stores(hv, "open", newSViv(r.open ? 1 : 0));
    (void)hv_stores(hv, "reason", r.reason ? newSVpv(se_reason_name(r.reason), 0) : newSV(0));
    (void)hv_stores(hv, "duplicate", newSViv(r.duplicate ? 1 : 0));
    (void)hv_stores(hv, "pass", newSVuv(r.pass));
    (void)hv_stores(hv, "at", newSViv((IV)r.at));
    (void)hv_stores(hv, "log_seq", newSVuv((UV)r.seq));
    RETVAL = newRV_noinc((SV *)hv);
  OUTPUT:
    RETVAL

UV
last_seq(self)
    SV *self
  PREINIT:
    se *s;
  CODE:
    s = se_of(aTHX_ self);
    SE_READ(s, "last_seq");
    RETVAL = (UV)s->h->last_seq;
    se_end(s);
  OUTPUT:
    RETVAL

SV *
city(self)
    SV *self
  PREINIT:
    se *s;
    HV *hv;
  CODE:
    s = se_of(aTHX_ self);
    SE_READ(s, "city");
    hv = newHV();
    (void)hv_stores(hv, "name", se_name(aTHX_ s->h->city));
    (void)hv_stores(hv, "day0", newSVpv(s->h->day0, 0));
    (void)hv_stores(hv, "tz", newSVpv(s->h->tz, 0));
    se_end(s);
    RETVAL = newRV_noinc((SV *)hv);
  OUTPUT:
    RETVAL

SV *
limits(self)
    SV *self
  PREINIT:
    se *s;
    HV *hv;
  CODE:
    s = se_of(aTHX_ self);
    SE_READ(s, "limits");
    hv = newHV();
    (void)hv_stores(hv, "sessions", newSVuv(s->h->cap_sessions));
    (void)hv_stores(hv, "passes", newSVuv(s->h->cap_passes));
    (void)hv_stores(hv, "scans", newSVuv(s->h->cap_scans));
    se_end(s);
    RETVAL = newRV_noinc((SV *)hv);
  OUTPUT:
    RETVAL

SV *
zones(self)
    SV *self
  PREINIT:
    se *s;
    AV *av;
    uint32_t i;
  CODE:
    s = se_of(aTHX_ self);
    SE_READ(s, "zones");
    av = newAV();
    for (i = 0; i < s->h->n_zones; i++) {
        const se_zone *z = SE_ZONES(s->h) + i;
        HV *hv = newHV();
        (void)hv_stores(hv, "id", newSVuv(z->id));
        (void)hv_stores(hv, "name", se_name(aTHX_ z->name));
        av_push(av, newRV_noinc((SV *)hv));
    }
    se_end(s);
    RETVAL = newRV_noinc((SV *)av);
  OUTPUT:
    RETVAL

SV *
venues(self)
    SV *self
  PREINIT:
    se *s;
    AV *av;
    uint32_t i;
  CODE:
    s = se_of(aTHX_ self);
    SE_READ(s, "venues");
    av = newAV();
    for (i = 0; i < s->h->n_venues; i++) {
        const se_venue *v = SE_VENUES(s->h) + i;
        HV *hv = newHV();
        (void)hv_stores(hv, "id", newSVuv(v->id));
        (void)hv_stores(hv, "name", se_name(aTHX_ v->name));
        (void)hv_stores(hv, "changeover", newSVuv(v->changeover));
        (void)hv_stores(hv, "capacity", newSVuv(v->capacity));
        (void)hv_stores(hv, "x", newSViv(v->x));
        (void)hv_stores(hv, "y", newSViv(v->y));
        av_push(av, newRV_noinc((SV *)hv));
    }
    se_end(s);
    RETVAL = newRV_noinc((SV *)av);
  OUTPUT:
    RETVAL

SV *
gates(self)
    SV *self
  PREINIT:
    se *s;
    AV *av;
    uint32_t i;
  CODE:
    s = se_of(aTHX_ self);
    SE_READ(s, "gates");
    av = newAV();
    for (i = 0; i < s->h->n_gates; i++) {
        const se_gate *g = SE_GATES(s->h) + i;
        HV *hv = newHV();
        (void)hv_stores(hv, "id", newSVuv(g->id));
        (void)hv_stores(hv, "venue", newSVuv(g->venue));
        (void)hv_stores(hv, "zone", newSVuv(g->zone));
        (void)hv_stores(hv, "name", se_name(aTHX_ g->name));
        av_push(av, newRV_noinc((SV *)hv));
    }
    se_end(s);
    RETVAL = newRV_noinc((SV *)av);
  OUTPUT:
    RETVAL

SV *
sports(self)
    SV *self
  PREINIT:
    se *s;
    AV *av;
    uint32_t i;
  CODE:
    s = se_of(aTHX_ self);
    SE_READ(s, "sports");
    av = newAV();
    for (i = 0; i < s->h->n_sports; i++) {
        const se_sport *p = SE_SPORTS(s->h) + i;
        HV *hv = newHV();
        (void)hv_stores(hv, "id", newSVuv(p->id));
        (void)hv_stores(hv, "name", se_name(aTHX_ p->name));
        av_push(av, newRV_noinc((SV *)hv));
    }
    se_end(s);
    RETVAL = newRV_noinc((SV *)av);
  OUTPUT:
    RETVAL

SV *
events(self)
    SV *self
  PREINIT:
    se *s;
    AV *av;
    uint32_t i;
  CODE:
    s = se_of(aTHX_ self);
    SE_READ(s, "events");
    av = newAV();
    for (i = 0; i < s->h->n_events; i++) {
        const se_event *e = SE_EVENTS(s->h) + i;
        HV *hv = newHV();
        (void)hv_stores(hv, "id", newSVuv(e->id));
        (void)hv_stores(hv, "sport", newSVuv(e->sport));
        (void)hv_stores(hv, "name", se_name(aTHX_ e->name));
        av_push(av, newRV_noinc((SV *)hv));
    }
    se_end(s);
    RETVAL = newRV_noinc((SV *)av);
  OUTPUT:
    RETVAL

SV *
people(self)
    SV *self
  PREINIT:
    se *s;
    AV *av;
    uint32_t i;
  CODE:
    s = se_of(aTHX_ self);
    SE_READ(s, "people");
    av = newAV();
    for (i = 0; i < s->h->n_people; i++) {
        const se_person *p = SE_PEOPLE(s->h) + i;
        HV *hv = newHV();
        (void)hv_stores(hv, "id", newSVuv(p->id));
        (void)hv_stores(hv, "name", se_name(aTHX_ p->name));
        (void)hv_stores(hv, "role", newSVpv(se_role_name(p->role), 0));
        (void)hv_stores(hv, "sport", p->sport ? newSVuv(p->sport) : newSV(0));
        av_push(av, newRV_noinc((SV *)hv));
    }
    se_end(s);
    RETVAL = newRV_noinc((SV *)av);
  OUTPUT:
    RETVAL

SV *
person(self, id)
    SV *self
    SV *id
  PREINIT:
    se *s;
    const se_person *p;
    uint32_t want, i;
  CODE:
    s = se_of(aTHX_ self);
    want = se_u32(aTHX_ id, "person", "id");
    SE_READ(s, "person");
    p = (const se_person *)se_data_find(SE_PEOPLE(s->h), s->h->n_people, sizeof(se_person), want);
    if (!p) {
        RETVAL = newSV(0);
    }
    else {
        HV *hv = newHV();
        AV *held = newAV();
        (void)hv_stores(hv, "id", newSVuv(p->id));
        (void)hv_stores(hv, "name", se_name(aTHX_ p->name));
        (void)hv_stores(hv, "role", newSVpv(se_role_name(p->role), 0));
        (void)hv_stores(hv, "sport", p->sport ? newSVuv(p->sport) : newSV(0));
        for (i = 0; i < s->h->n_passes; i++) {
            const se_pass *pass = SE_PASSES(s->h) + i;
            if (pass->person == want) av_push(held, se_pass_sv(aTHX_ s, pass));
        }
        (void)hv_stores(hv, "passes", newRV_noinc((SV *)held));
        RETVAL = newRV_noinc((SV *)hv);
    }
    se_end(s);
  OUTPUT:
    RETVAL

SV *
sessions(self)
    SV *self
  PREINIT:
    se *s;
    AV *av;
    uint32_t i;
  CODE:
    s = se_of(aTHX_ self);
    SE_READ(s, "sessions");
    av = newAV();
    for (i = 0; i < s->h->n_sessions; i++) {
        const se_session *n = SE_SESSIONS(s->h) + i;
        HV *hv = newHV();
        (void)hv_stores(hv, "id", newSVuv(n->id));
        (void)hv_stores(hv, "sport", newSVuv(n->sport));
        (void)hv_stores(hv, "venue", newSVuv(n->venue));
        (void)hv_stores(hv, "at", newSViv((IV)n->at));
        (void)hv_stores(hv, "start", newSViv((IV)n->start));
        (void)hv_stores(hv, "end", newSViv((IV)n->end));
        (void)hv_stores(hv, "call", newSViv((IV)n->call));
        (void)hv_stores(hv, "seq", newSVuv((UV)n->seq));
        av_push(av, newRV_noinc((SV *)hv));
    }
    se_end(s);
    RETVAL = newRV_noinc((SV *)av);
  OUTPUT:
    RETVAL

SV *
passes(self)
    SV *self
  PREINIT:
    se *s;
    AV *av;
    uint32_t i;
  CODE:
    s = se_of(aTHX_ self);
    SE_READ(s, "passes");
    av = newAV();
    for (i = 0; i < s->h->n_passes; i++) av_push(av, se_pass_sv(aTHX_ s, SE_PASSES(s->h) + i));
    se_end(s);
    RETVAL = newRV_noinc((SV *)av);
  OUTPUT:
    RETVAL

SV *
pass(self, id)
    SV *self
    SV *id
  PREINIT:
    se *s;
    uint32_t want;
  CODE:
    s = se_of(aTHX_ self);
    want = se_u32(aTHX_ id, "pass", "id");
    SE_READ(s, "pass");
    RETVAL = want >= 1 && want <= s->h->n_passes ? se_pass_sv(aTHX_ s, SE_PASSES(s->h) + (want - 1)) : newSV(0);
    se_end(s);
  OUTPUT:
    RETVAL

SV *
scans(self)
    SV *self
  PREINIT:
    se *s;
  CODE:
    s = se_of(aTHX_ self);
    SE_READ(s, "scans");
    RETVAL = se_scan_list(aTHX_ s, 0, 0);
    se_end(s);
  OUTPUT:
    RETVAL

SV *
scans_for_pass(self, id)
    SV *self
    SV *id
  PREINIT:
    se *s;
    uint32_t want;
  CODE:
    s = se_of(aTHX_ self);
    want = se_u32(aTHX_ id, "scans_for_pass", "id");
    SE_READ(s, "scans_for_pass");
    RETVAL = se_scan_list(aTHX_ s, 1, want);
    se_end(s);
  OUTPUT:
    RETVAL

SV *
_mark(self, bytes)
    SV *self
    SV *bytes
  PREINIT:
    se *s;
    se_result r;
    const char *body;
    STRLEN len;
  CODE:
    s = se_of(aTHX_ self);
    body = SvPVbyte(bytes, len);
    if (len > SE_LOG_MAX_BODY) croak("Sport::Events::_mark: a mark is at most %u bytes", (unsigned)SE_LOG_MAX_BODY);
    if (se_mark(s, (const unsigned char *)body, (uint32_t)len, &r) != 0) croak("Sport::Events::_mark: %s", s->err);
    se_notes(aTHX_ s);
    RETVAL = se_answer(aTHX_ &r, NULL, NULL);
  OUTPUT:
    RETVAL

UV
_marks(self)
    SV *self
  PREINIT:
    se *s;
  CODE:
    s = se_of(aTHX_ self);
    SE_READ(s, "_marks");
    RETVAL = s->h->marks;
    se_end(s);
  OUTPUT:
    RETVAL

void
_stop_at(point, fd)
    int point
    int fd
  CODE:
    if (se_test_stop_at(point, fd) != 0) croak("Sport::Events::_stop_at: built without SE_TEST_HOOKS");

UV
_region_mark(self, ...)
    SV *self
  PREINIT:
    se *s;
    uint32_t value = 0;
  CODE:
    s = se_of(aTHX_ self);
    if (items > 1) value = se_u32(aTHX_ ST(1), "_region_mark", "value");
    if (se_test_region_mark(s, items > 1, &value) != 0) croak("Sport::Events::_region_mark: %s", s->err);
    RETVAL = value;
  OUTPUT:
    RETVAL
