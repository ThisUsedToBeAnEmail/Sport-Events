#ifndef SE_REGION_H
#define SE_REGION_H

#include <stddef.h>
#include <stdint.h>
#include "se_data.h"

/* The shared region: one file, mapped by every worker. A head, the tables read from the data, then the
   tables the log fills. Every link between tables is an id or an index, never a pointer. */

#define SE_REGION_MAGIC "SEVREG01"
#define SE_REGION_LAYOUT 1u

typedef struct se_region_head {
    char magic[8];
    uint32_t layout;
    uint32_t dirty;
    unsigned char digest[32];
    uint64_t last_seq;
    uint64_t log_end;
    uint64_t total_size;
    uint32_t test_mark;
    uint32_t marks;
    char city[SE_NAME];
    char day0[16];
    char tz[8];
    uint32_t n_zones, n_venues, n_gates, n_sports, n_events, n_people;
    uint32_t cap_sessions, cap_passes, cap_scans, scan_slots;
    uint32_t n_sessions, n_passes, n_scans, pad;
    uint64_t off_zones, off_venues, off_gates, off_sports, off_events, off_people;
    uint64_t off_sessions, off_passes, off_scans;
} se_region_head;

typedef struct se_session {
    uint32_t id;
    uint32_t sport;
    uint32_t venue;
    uint32_t pad;
    int64_t at;
    int64_t start;
    int64_t end;
    int64_t call;
    uint64_t seq;
} se_session;

typedef struct se_pass {
    uint32_t id;
    uint32_t person;
    uint64_t zones;
    int64_t issued_at;
    int64_t cancelled_at;
    uint32_t cancelled;
    uint32_t pad;
    uint64_t seq;
} se_pass;

typedef struct se_scan {
    uint32_t used;
    uint32_t scanner;
    uint64_t scan_seq;
    uint32_t gate;
    uint32_t pass;
    uint8_t outcome;
    uint8_t reason;
    uint16_t pad1;
    uint32_t pad2;
    int64_t at;
    uint64_t seq;
} se_scan;

typedef char se_size_of_head[sizeof(se_region_head) == 280 ? 1 : -1];
typedef char se_size_of_zone[sizeof(se_zone) == 56 ? 1 : -1];
typedef char se_size_of_venue[sizeof(se_venue) == 72 ? 1 : -1];
typedef char se_size_of_gate[sizeof(se_gate) == 64 ? 1 : -1];
typedef char se_size_of_sport[sizeof(se_sport) == 56 ? 1 : -1];
typedef char se_size_of_event[sizeof(se_event) == 56 ? 1 : -1];
typedef char se_size_of_person[sizeof(se_person) == 64 ? 1 : -1];
typedef char se_size_of_session[sizeof(se_session) == 56 ? 1 : -1];
typedef char se_size_of_pass[sizeof(se_pass) == 48 ? 1 : -1];
typedef char se_size_of_scan[sizeof(se_scan) == 48 ? 1 : -1];

/* Writes a new region file for the data, whole, then moves it into place. 0, or -1 with why in err. */
int se_region_create(const char *path, const se_data *data, char *err, size_t err_len);

/* Maps the region file at path. Refuses, by name, a file of another layout or made from other data. */
int se_region_map(const char *path, const unsigned char digest[32], int *fd, unsigned char **map, size_t *size,
                  char *err, size_t err_len);

/* Empties the tables the log fills. */
void se_region_reset(se_region_head *head);

#define SE_ZONES(h) ((se_zone *)((unsigned char *)(h) + (h)->off_zones))
#define SE_VENUES(h) ((se_venue *)((unsigned char *)(h) + (h)->off_venues))
#define SE_GATES(h) ((se_gate *)((unsigned char *)(h) + (h)->off_gates))
#define SE_SPORTS(h) ((se_sport *)((unsigned char *)(h) + (h)->off_sports))
#define SE_EVENTS(h) ((se_event *)((unsigned char *)(h) + (h)->off_events))
#define SE_PEOPLE(h) ((se_person *)((unsigned char *)(h) + (h)->off_people))
#define SE_SESSIONS(h) ((se_session *)((unsigned char *)(h) + (h)->off_sessions))
#define SE_PASSES(h) ((se_pass *)((unsigned char *)(h) + (h)->off_passes))
#define SE_SCANS(h) ((se_scan *)((unsigned char *)(h) + (h)->off_scans))

#endif
