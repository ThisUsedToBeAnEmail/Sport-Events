#ifndef SE_H
#define SE_H

#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#include "se_data.h"
#include "se_region.h"
#include "se_log.h"

#define SE_VERSION "0.01"
#define SE_KEY_MIN 32u
#define SE_TOKEN_MAX 128u
#define SE_TIME_MAX ((int64_t)4 * 1000 * 1000 * 1000 * 1000 * 1000)

#define SE_STOP_AFTER_APPEND 1
#define SE_STOP_AFTER_DIRTY 2
#define SE_STOP_AFTER_APPLY 3

/* One process's hold on a run: the log, the mapped region and the key that signs passes. */
typedef struct se {
    char *run_dir;
    unsigned char *key;
    size_t key_len;
    unsigned char digest[32];
    int log_fd;
    int region_fd;
    unsigned char *map;
    size_t map_size;
    se_region_head *h;
    pid_t pid;
    int no_full_sync;
    int sync_note;
    char err[320];
} se;

/* What a change gives back. ok 0 is a refusal with its reason: nothing changed and nothing was logged. */
typedef struct se_result {
    int ok;
    const char *reason;
    uint64_t seq;
    uint32_t id;
    uint32_t with;
} se_result;

typedef struct se_scan_result {
    int open;
    unsigned reason;
    int duplicate;
    uint32_t pass;
    uint64_t seq;
    int64_t at;
} se_scan_result;

const char *se_version(void);
int se_test_hooks(void);

se *se_open(const char *run_dir, const char *data_dir, const unsigned char *key, size_t key_len, char *err,
            size_t err_len);
void se_close(se *s);

/* Every read sits between se_begin(s, 0) and se_end(s), every change between se_begin(s, 1) and
   se_end(s). se_begin maps the region again after a fork and rebuilds it from the log where it must.
   -1 with why in s->err when the run cannot be read. */
int se_begin(se *s, int change);
void se_end(se *s);

/* Each returns 0 with the answer in the result, or -1 with why in s->err when the run cannot be written. */
int se_schedule(se *s, int64_t at, uint32_t session, uint32_t sport, uint32_t venue, int64_t start, int64_t end,
                int64_t call, se_result *r);
int se_issue_pass(se *s, int64_t at, uint32_t person, uint64_t zones, se_result *r, char token[SE_TOKEN_MAX]);
int se_cancel_pass(se *s, int64_t at, uint32_t pass, se_result *r);
int se_scan_gate(se *s, int64_t at, uint32_t scanner, uint64_t scan_seq, uint32_t gate, const char *token,
                 size_t token_len, se_scan_result *r);

/* The token of a pass in the region. Call between se_begin and se_end. */
void se_token(const se *s, const se_pass *pass, char out[SE_TOKEN_MAX]);

/* A scan by its scanner and sequence number, or NULL. Call between se_begin and se_end. */
const se_scan *se_scan_find(const se_region_head *h, uint32_t scanner, uint64_t scan_seq);

/* Inside the engine. */
int se_lock(se *s, int change);
void se_unlock(se *s);
int se_recover(se *s);
int se_commit(se *s, unsigned kind, const unsigned char *body, uint32_t len, uint64_t *seq);
int se_apply(se *s, const se_log_rec *rec);
int se_apply_session(se *s, const se_log_rec *rec);
int se_apply_pass_issue(se *s, const se_log_rec *rec);
int se_apply_pass_cancel(se *s, const se_log_rec *rec);
int se_apply_scan(se *s, const se_log_rec *rec);
int se_refuse(se_result *r, const char *reason, uint32_t with);

/* Test hooks. Each is refused unless the engine was built with SE_TEST_HOOKS. */
int se_mark(se *s, const unsigned char *body, uint32_t len, se_result *r);
int se_test_stop_at(int point, int fd);
int se_test_region_mark(se *s, int set, uint32_t *value);

#endif
