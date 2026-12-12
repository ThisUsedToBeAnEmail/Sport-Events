#ifndef SE_DATA_H
#define SE_DATA_H

#include <stddef.h>
#include <stdint.h>

/* The records a city and its sports are read into. The same records sit in the shared region, so every
   field has a fixed width and the padding is written out. */

#define SE_NAME 48
#define SE_ZONE_MAX 64u
#define SE_LIMIT_MAX 16000000u

#define SE_ROLE_ATHLETE 1u
#define SE_ROLE_OFFICIAL 2u

typedef struct se_zone {
    uint32_t id;
    uint32_t pad;
    char name[SE_NAME];
} se_zone;

typedef struct se_venue {
    uint32_t id;
    uint32_t changeover;
    uint32_t capacity;
    int32_t x;
    int32_t y;
    uint32_t pad;
    char name[SE_NAME];
} se_venue;

typedef struct se_gate {
    uint32_t id;
    uint32_t venue;
    uint32_t zone;
    uint32_t pad;
    char name[SE_NAME];
} se_gate;

typedef struct se_sport {
    uint32_t id;
    uint32_t pad;
    char name[SE_NAME];
} se_sport;

typedef struct se_event {
    uint32_t id;
    uint32_t sport;
    char name[SE_NAME];
} se_event;

typedef struct se_person {
    uint32_t id;
    uint32_t role;
    uint32_t sport;
    uint32_t pad;
    char name[SE_NAME];
} se_person;

typedef struct se_data {
    char city[SE_NAME];
    char day0[16];
    char tz[8];
    uint32_t n_zones, n_venues, n_gates, n_sports, n_events, n_people;
    se_zone *zones;
    se_venue *venues;
    se_gate *gates;
    se_sport *sports;
    se_event *events;
    se_person *people;
    uint32_t lim_sessions, lim_passes, lim_scans;
    unsigned char digest[32];
} se_data;

/* Reads city.txt, sport.txt, people.txt and limits.txt from dir. 0 when they load. -1 with the file, the
   line and the key in err when a line is refused. Every table comes back in order of id. */
int se_data_load(const char *dir, se_data *out, char *err, size_t err_len);
void se_data_free(se_data *data);

/* A record by id in a table sorted by id, or NULL. Every record starts with its id. */
const void *se_data_find(const void *rows, uint32_t count, size_t row_size, uint32_t id);

const char *se_role_name(uint32_t role);

#endif
