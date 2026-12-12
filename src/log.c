/* The engine's side of the log: the lock, the append that is on disk before a change is answered, and
   the rebuild of the region from the log. */

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include "se.h"
#include "crc32c.h"
#include "sha256.h"

#ifdef SE_TEST_HOOKS
static int se_stop_point;
static int se_stop_fd = -1;

static void se_stop(int point)
{
    if (se_stop_point != point) return;
    if (write(se_stop_fd, "S", 1) != 1) _exit(9);
    for (;;) pause();
}
#define SE_STOP(point) se_stop(point)
#else
#define SE_STOP(point)
#endif

int se_test_stop_at(int point, int fd)
{
#ifdef SE_TEST_HOOKS
    se_stop_point = point;
    se_stop_fd = fd;
    return 0;
#else
    (void)point;
    (void)fd;
    return -1;
#endif
}

static int se_fcntl_lock(se *s, short type)
{
    struct flock fl;

    memset(&fl, 0, sizeof fl);
    fl.l_type = type;
    fl.l_whence = SEEK_SET;
    fl.l_start = 0;
    fl.l_len = 0;
    while (fcntl(s->log_fd, F_SETLKW, &fl) != 0) {
        if (errno == EINTR) continue;
        snprintf(s->err, sizeof s->err, "log.bin: cannot lock: %s", strerror(errno));
        return -1;
    }
    return 0;
}

int se_lock(se *s, int change)
{
    return se_fcntl_lock(s, change ? F_WRLCK : F_RDLCK);
}

void se_unlock(se *s)
{
    se_fcntl_lock(s, F_UNLCK);
}

static int se_sync(se *s)
{
#ifdef F_FULLFSYNC
    if (!s->no_full_sync) {
        if (fcntl(s->log_fd, F_FULLFSYNC) == 0) return 0;
        s->no_full_sync = 1;
        s->sync_note = 1;
    }
#endif
    while (fsync(s->log_fd) != 0) {
        if (errno == EINTR) continue;
        return -1;
    }
    return 0;
}

static size_t se_encode(unsigned char *out, unsigned kind, uint64_t seq, const unsigned char *body, uint32_t len)
{
    uint32_t sum;

    se_put_u32(out, len);
    se_put_u16(out + 4, (uint16_t)kind);
    se_put_u16(out + 6, 0);
    se_put_u64(out + 8, seq);
    se_put_u32(out + 20, 0);
    if (len) memcpy(out + SE_LOG_HEAD, body, len);
    sum = se_crc32c(0, out + 4, 12);
    sum = se_crc32c(sum, out + SE_LOG_HEAD, len);
    se_put_u32(out + 16, sum);
    return SE_LOG_HEAD + len;
}

static int se_append(se *s, const unsigned char *rec, size_t len, uint64_t at)
{
    size_t done = 0;

    while (done < len) {
        ssize_t put = pwrite(s->log_fd, rec + done, len - done, (off_t)(at + done));
        if (put < 0) {
            if (errno == EINTR) continue;
            snprintf(s->err, sizeof s->err, "log.bin: cannot write: %s", strerror(errno));
            return -1;
        }
        done += (size_t)put;
    }
    if (se_sync(s) != 0) {
        snprintf(s->err, sizeof s->err, "log.bin: cannot sync: %s", strerror(errno));
        return -1;
    }
    return 0;
}

int se_apply(se *s, const se_log_rec *rec)
{
    switch (rec->kind) {
    case SE_K_SESSION_ADD: return se_apply_session(s, rec);
    case SE_K_PASS_ISSUE: return se_apply_pass_issue(s, rec);
    case SE_K_PASS_CANCEL: return se_apply_pass_cancel(s, rec);
    case SE_K_SCAN: return se_apply_scan(s, rec);
    case SE_K_MARK:
#ifdef SE_TEST_HOOKS
        s->h->marks++;
        return 0;
#else
        snprintf(s->err, sizeof s->err, "log.bin: record %lu is a test mark, and this engine was built without them",
                 (unsigned long)rec->seq);
        return -1;
#endif
    default:
        snprintf(s->err, sizeof s->err, "log.bin: record %lu is of kind %u", (unsigned long)rec->seq,
                 (unsigned)rec->kind);
        return -1;
    }
}

int se_commit(se *s, unsigned kind, const unsigned char *body, uint32_t len, uint64_t *seq_out)
{
    unsigned char rec[SE_LOG_HEAD + SE_LOG_MAX_BODY];
    se_log_rec applied;
    se_region_head *h = s->h;
    uint64_t seq = h->last_seq + 1;
    size_t size;

    if (len > SE_LOG_MAX_BODY) {
        snprintf(s->err, sizeof s->err, "a record body of %lu bytes is past %lu", (unsigned long)len,
                 (unsigned long)SE_LOG_MAX_BODY);
        return -1;
    }
    size = se_encode(rec, kind, seq, body, len);
    if (se_append(s, rec, size, h->log_end) != 0) return -1;
    SE_STOP(SE_STOP_AFTER_APPEND);
    h->dirty = 1;
    SE_STOP(SE_STOP_AFTER_DIRTY);
    applied.length = len;
    applied.kind = (uint16_t)kind;
    applied.flags = 0;
    applied.seq = seq;
    applied.body = rec + SE_LOG_HEAD;
    if (se_apply(s, &applied) != 0) return -1;
    SE_STOP(SE_STOP_AFTER_APPLY);
    h->last_seq = seq;
    h->log_end += size;
    h->dirty = 0;
    if (seq_out) *seq_out = seq;
    return 0;
}

static void se_run_id(unsigned char out[16])
{
    unsigned char seed[64];
    unsigned char sum[32];
    int fd = open("/dev/urandom", O_RDONLY);
    long pid = (long)getpid();
    void *where = out;
    ssize_t got = 0;

    if (fd >= 0) {
        got = read(fd, out, 16);
        close(fd);
    }
    if (got == 16) return;
    memset(seed, 0, sizeof seed);
    memcpy(seed, &pid, sizeof pid);
    memcpy(seed + 16, &where, sizeof where);
    se_sha256_once(seed, sizeof seed, sum);
    memcpy(out, sum, 16);
}

static int se_write_header(se *s)
{
    unsigned char body[SE_B_HEADER];
    unsigned char rec[SE_LOG_HEAD + SE_B_HEADER];
    size_t size;
    int dir;

    memset(body, 0, sizeof body);
    memcpy(body, SE_LOG_MAGIC, 8);
    se_put_u32(body + 8, SE_LOG_LAYOUT);
    memcpy(body + 16, s->digest, 32);
    se_run_id(body + 48);
    size = se_encode(rec, SE_K_HEADER, 1, body, SE_B_HEADER);
    if (se_append(s, rec, size, 0) != 0) return -1;
    dir = open(s->run_dir, O_RDONLY);
    if (dir >= 0) {
        fsync(dir);
        close(dir);
    }
    return 0;
}

int se_recover(se *s)
{
    se_region_head *h = s->h;
    se_log_reader reader;
    se_log_rec rec;
    unsigned char *buf = NULL;
    size_t size = 0;
    uint64_t last = 0;
    int rc;

    if (se_log_slurp(s->log_fd, &buf, &size) != 0) {
        snprintf(s->err, sizeof s->err, "log.bin: cannot read: %s", strerror(errno));
        return -1;
    }
    h->dirty = 1;
    se_region_reset(h);
    se_log_reader_init(&reader, buf, size);
    for (;;) {
        rc = se_log_next(&reader, &rec);
        if (rc == SE_LR_OK) {
            if (rec.kind == SE_K_HEADER) {
                if (memcmp(rec.body, SE_LOG_MAGIC, 8) != 0 || se_get_u32(rec.body + 8) != SE_LOG_LAYOUT) {
                    snprintf(s->err, sizeof s->err, "log.bin: layout version %lu, this engine reads version %lu",
                             (unsigned long)se_get_u32(rec.body + 8), (unsigned long)SE_LOG_LAYOUT);
                    free(buf);
                    return -1;
                }
                if (memcmp(rec.body + 16, s->digest, 32) != 0) {
                    snprintf(s->err, sizeof s->err, "log.bin: made from other data, the data digest differs");
                    free(buf);
                    return -1;
                }
            }
            else if (se_apply(s, &rec) != 0) {
                free(buf);
                return -1;
            }
            last = rec.seq;
            continue;
        }
        if (rc == SE_LR_END) break;
        if (rc == SE_LR_TORN) {
            if (ftruncate(s->log_fd, (off_t)reader.off) != 0 || se_sync(s) != 0) {
                snprintf(s->err, sizeof s->err, "log.bin: cannot cut a torn record: %s", strerror(errno));
                free(buf);
                return -1;
            }
            break;
        }
        snprintf(s->err, sizeof s->err, "log.bin: %s", reader.err);
        free(buf);
        return -1;
    }
    free(buf);
    if (reader.off == 0) {
        if (se_write_header(s) != 0) return -1;
        last = 1;
        reader.off = SE_LOG_HEAD + SE_B_HEADER;
    }
    h->last_seq = last;
    h->log_end = reader.off;
    h->dirty = 0;
    return 0;
}

int se_mark(se *s, const unsigned char *body, uint32_t len, se_result *r)
{
#ifdef SE_TEST_HOOKS
    uint64_t seq = 0;

    if (se_begin(s, 1) != 0) return -1;
    if (se_commit(s, SE_K_MARK, body, len, &seq) != 0) {
        se_end(s);
        return -1;
    }
    se_end(s);
    r->ok = 1;
    r->reason = "";
    r->seq = seq;
    r->id = 0;
    r->with = 0;
    return 0;
#else
    (void)s;
    (void)body;
    (void)len;
    return se_refuse(r, "test_hooks", 0);
#endif
}
