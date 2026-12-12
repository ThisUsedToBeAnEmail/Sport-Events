/* Opening a run, and the begin and end every read and change sits between. */

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include "se.h"

#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif

const char *se_version(void)
{
    return SE_VERSION;
}

int se_test_hooks(void)
{
#ifdef SE_TEST_HOOKS
    return 1;
#else
    return 0;
#endif
}

int se_refuse(se_result *r, const char *reason, uint32_t with)
{
    r->ok = 0;
    r->reason = reason;
    r->seq = 0;
    r->id = 0;
    r->with = with;
    return 0;
}

static int se_path(const se *s, const char *name, char *out, size_t out_len)
{
    return snprintf(out, out_len, "%s/%s", s->run_dir, name) < (int)out_len ? 0 : -1;
}

static void se_drop(se *s)
{
    if (s->map) munmap(s->map, s->map_size);
    if (s->log_fd >= 0) close(s->log_fd);
    if (s->region_fd >= 0) close(s->region_fd);
    s->map = NULL;
    s->h = NULL;
    s->map_size = 0;
    s->log_fd = -1;
    s->region_fd = -1;
}

static int se_attach(se *s, int create)
{
    char path[1100];

    if (se_path(s, "log.bin", path, sizeof path) != 0) {
        snprintf(s->err, sizeof s->err, "log.bin: the path is too long");
        return -1;
    }
    s->log_fd = open(path, O_RDWR | O_CLOEXEC | (create ? O_CREAT : 0), 0600);
    if (s->log_fd < 0) {
        snprintf(s->err, sizeof s->err, "log.bin: cannot open %s: %s", path, strerror(errno));
        return -1;
    }
    s->pid = getpid();
    return 0;
}

static int se_map(se *s)
{
    char path[1100];

    if (se_path(s, "region.bin", path, sizeof path) != 0) {
        snprintf(s->err, sizeof s->err, "region.bin: the path is too long");
        return -1;
    }
    if (se_region_map(path, s->digest, &s->region_fd, &s->map, &s->map_size, s->err, sizeof s->err) != 0) return -1;
    s->h = (se_region_head *)s->map;
    return 0;
}

static int se_check_log_head(se *s, off_t size)
{
    unsigned char head[SE_LOG_HEAD + SE_B_HEADER];

    if ((size_t)size < sizeof head) return 0;
    if (pread(s->log_fd, head, sizeof head, 0) != (ssize_t)sizeof head) return 0;
    if (se_get_u16(head + 4) != SE_K_HEADER || memcmp(head + SE_LOG_HEAD, SE_LOG_MAGIC, 8) != 0) return 0;
    if (memcmp(head + SE_LOG_HEAD + 16, s->digest, 32) != 0) {
        snprintf(s->err, sizeof s->err, "log.bin: made from other data, the data digest differs");
        return -1;
    }
    return 0;
}

se *se_open(const char *run_dir, const char *data_dir, const unsigned char *key, size_t key_len, char *err,
            size_t err_len)
{
    se_data data;
    struct stat st;
    char path[1100];
    se *s;
    int have_data = 0;
    int locked = 0;

    if (key_len < SE_KEY_MIN) {
        snprintf(err, err_len, "the key must be at least %u bytes", SE_KEY_MIN);
        return NULL;
    }
    if (stat(run_dir, &st) != 0 || !S_ISDIR(st.st_mode)) {
        snprintf(err, err_len, "the run directory %s is not there", run_dir);
        return NULL;
    }
    s = (se *)calloc(1, sizeof(se));
    if (!s) {
        snprintf(err, err_len, "out of memory");
        return NULL;
    }
    s->log_fd = -1;
    s->region_fd = -1;
    s->run_dir = (char *)malloc(strlen(run_dir) + 1);
    s->key = (unsigned char *)malloc(key_len);
    if (!s->run_dir || !s->key) {
        snprintf(s->err, sizeof s->err, "out of memory");
        goto fail;
    }
    strcpy(s->run_dir, run_dir);
    memcpy(s->key, key, key_len);
    s->key_len = key_len;

    if (se_data_load(data_dir, &data, s->err, sizeof s->err) != 0) goto fail;
    have_data = 1;
    memcpy(s->digest, data.digest, 32);

    if (se_attach(s, 1) != 0) goto fail;
    if (se_lock(s, 1) != 0) goto fail;
    locked = 1;
    if (fstat(s->log_fd, &st) != 0) {
        snprintf(s->err, sizeof s->err, "log.bin: %s", strerror(errno));
        goto fail;
    }
    if (se_check_log_head(s, st.st_size) != 0) goto fail;

    if (se_path(s, "region.bin", path, sizeof path) != 0) {
        snprintf(s->err, sizeof s->err, "region.bin: the path is too long");
        goto fail;
    }
    if (access(path, F_OK) != 0 && se_region_create(path, &data, s->err, sizeof s->err) != 0) goto fail;
    if (se_map(s) != 0) goto fail;
    if (s->h->dirty || s->h->log_end == 0 || (uint64_t)st.st_size != s->h->log_end) {
        if (se_recover(s) != 0) goto fail;
    }
    se_unlock(s);
    se_data_free(&data);
    return s;

fail:
    snprintf(err, err_len, "%s", s->err);
    if (locked) se_unlock(s);
    if (have_data) se_data_free(&data);
    se_close(s);
    return NULL;
}

void se_close(se *s)
{
    if (!s) return;
    se_drop(s);
    if (s->key) {
        memset(s->key, 0, s->key_len);
        free(s->key);
    }
    free(s->run_dir);
    free(s);
}

int se_begin(se *s, int change)
{
    struct stat st;

    if (getpid() != s->pid) {
        se_drop(s);
        if (se_attach(s, 0) != 0 || se_map(s) != 0) return -1;
    }
    if (s->log_fd < 0 || !s->h) {
        snprintf(s->err, sizeof s->err, "the run is not open in this process");
        return -1;
    }
    if (se_lock(s, change) != 0) return -1;
    if (fstat(s->log_fd, &st) != 0) {
        snprintf(s->err, sizeof s->err, "log.bin: %s", strerror(errno));
        se_unlock(s);
        return -1;
    }
    if (!s->h->dirty && (uint64_t)st.st_size == s->h->log_end) return 0;
    if (!change) {
        se_unlock(s);
        if (se_lock(s, 1) != 0) return -1;
        if (fstat(s->log_fd, &st) != 0) {
            snprintf(s->err, sizeof s->err, "log.bin: %s", strerror(errno));
            se_unlock(s);
            return -1;
        }
        if (!s->h->dirty && (uint64_t)st.st_size == s->h->log_end) return 0;
    }
    if (se_recover(s) != 0) {
        se_unlock(s);
        return -1;
    }
    return 0;
}

void se_end(se *s)
{
    se_unlock(s);
}

int se_test_region_mark(se *s, int set, uint32_t *value)
{
#ifdef SE_TEST_HOOKS
    if (se_begin(s, set) != 0) return -1;
    if (set) s->h->test_mark = *value;
    else *value = s->h->test_mark;
    se_end(s);
    return 0;
#else
    (void)set;
    (void)value;
    snprintf(s->err, sizeof s->err, "built without SE_TEST_HOOKS");
    return -1;
#endif
}
