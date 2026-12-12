/* The shared region file: made whole from the data, then mapped by every process that opens the run. */

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include "se_region.h"

#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif

static void se_region_layout(se_region_head *h, const se_data *d)
{
    uint64_t off = sizeof(se_region_head);
    uint32_t slots = 16;

    memset(h, 0, sizeof *h);
    memcpy(h->magic, SE_REGION_MAGIC, 8);
    h->layout = SE_REGION_LAYOUT;
    memcpy(h->digest, d->digest, 32);
    memcpy(h->city, d->city, sizeof h->city);
    memcpy(h->day0, d->day0, sizeof h->day0);
    memcpy(h->tz, d->tz, sizeof h->tz);
    h->n_zones = d->n_zones;
    h->n_venues = d->n_venues;
    h->n_gates = d->n_gates;
    h->n_sports = d->n_sports;
    h->n_events = d->n_events;
    h->n_people = d->n_people;
    h->cap_sessions = d->lim_sessions;
    h->cap_passes = d->lim_passes;
    h->cap_scans = d->lim_scans;
    while (slots < 2 * d->lim_scans) slots *= 2;
    h->scan_slots = slots;

    h->off_zones = off;      off += (uint64_t)h->n_zones * sizeof(se_zone);
    h->off_venues = off;     off += (uint64_t)h->n_venues * sizeof(se_venue);
    h->off_gates = off;      off += (uint64_t)h->n_gates * sizeof(se_gate);
    h->off_sports = off;     off += (uint64_t)h->n_sports * sizeof(se_sport);
    h->off_events = off;     off += (uint64_t)h->n_events * sizeof(se_event);
    h->off_people = off;     off += (uint64_t)h->n_people * sizeof(se_person);
    h->off_sessions = off;   off += (uint64_t)h->cap_sessions * sizeof(se_session);
    h->off_passes = off;     off += (uint64_t)h->cap_passes * sizeof(se_pass);
    h->off_scans = off;      off += (uint64_t)h->scan_slots * sizeof(se_scan);
    h->total_size = off;
}

static int se_write_all(int fd, const void *data, size_t len)
{
    const unsigned char *p = (const unsigned char *)data;

    while (len) {
        ssize_t put = write(fd, p, len);
        if (put < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        p += put;
        len -= (size_t)put;
    }
    return 0;
}

int se_region_create(const char *path, const se_data *data, char *err, size_t err_len)
{
    static const unsigned char zeros[65536];
    se_region_head head;
    char tmp[1100];
    uint64_t left;
    int fd;
    int bad = 0;

    se_region_layout(&head, data);
    if (snprintf(tmp, sizeof tmp, "%s.tmp.%ld", path, (long)getpid()) >= (int)sizeof tmp) {
        snprintf(err, err_len, "region.bin: the path is too long");
        return -1;
    }
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0600);
    if (fd < 0) {
        snprintf(err, err_len, "region.bin: cannot make %s: %s", tmp, strerror(errno));
        return -1;
    }
    bad |= se_write_all(fd, &head, sizeof head);
    bad |= se_write_all(fd, data->zones, (size_t)data->n_zones * sizeof(se_zone));
    bad |= se_write_all(fd, data->venues, (size_t)data->n_venues * sizeof(se_venue));
    bad |= se_write_all(fd, data->gates, (size_t)data->n_gates * sizeof(se_gate));
    bad |= se_write_all(fd, data->sports, (size_t)data->n_sports * sizeof(se_sport));
    bad |= se_write_all(fd, data->events, (size_t)data->n_events * sizeof(se_event));
    bad |= se_write_all(fd, data->people, (size_t)data->n_people * sizeof(se_person));
    left = head.total_size - head.off_sessions;
    while (left && !bad) {
        size_t chunk = left > sizeof zeros ? sizeof zeros : (size_t)left;
        bad |= se_write_all(fd, zeros, chunk);
        left -= chunk;
    }
    if (bad) {
        snprintf(err, err_len, "region.bin: cannot write %s: %s", tmp, strerror(errno));
        close(fd);
        unlink(tmp);
        return -1;
    }
    if (close(fd) != 0 || rename(tmp, path) != 0) {
        snprintf(err, err_len, "region.bin: cannot put %s in place: %s", path, strerror(errno));
        unlink(tmp);
        return -1;
    }
    return 0;
}

int se_region_map(const char *path, const unsigned char digest[32], int *fd_out, unsigned char **map_out,
                  size_t *size_out, char *err, size_t err_len)
{
    struct stat st;
    se_region_head *h;
    void *map;
    int fd;

    fd = open(path, O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        snprintf(err, err_len, "region.bin: cannot open %s: %s", path, strerror(errno));
        return -1;
    }
    if (fstat(fd, &st) != 0 || (size_t)st.st_size < sizeof(se_region_head)) {
        snprintf(err, err_len, "region.bin: %s is not a region file", path);
        close(fd);
        return -1;
    }
    map = mmap(NULL, (size_t)st.st_size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (map == MAP_FAILED) {
        snprintf(err, err_len, "region.bin: cannot map %s: %s", path, strerror(errno));
        close(fd);
        return -1;
    }
    h = (se_region_head *)map;
    err[0] = 0;
    if (memcmp(h->magic, SE_REGION_MAGIC, 8) != 0) {
        snprintf(err, err_len, "region.bin: %s is not a region file", path);
    }
    else if (h->layout != SE_REGION_LAYOUT) {
        snprintf(err, err_len, "region.bin: layout version %lu, this engine reads version %lu",
                 (unsigned long)h->layout, (unsigned long)SE_REGION_LAYOUT);
    }
    else if (memcmp(h->digest, digest, 32) != 0) {
        snprintf(err, err_len, "region.bin: made from other data, the data digest differs");
    }
    else if (h->total_size != (uint64_t)st.st_size
             || h->off_scans + (uint64_t)h->scan_slots * sizeof(se_scan) != h->total_size) {
        snprintf(err, err_len, "region.bin: %s is not the size its head gives", path);
    }
    if (err[0]) {
        munmap(map, (size_t)st.st_size);
        close(fd);
        return -1;
    }
    *fd_out = fd;
    *map_out = (unsigned char *)map;
    *size_out = (size_t)st.st_size;
    return 0;
}

void se_region_reset(se_region_head *h)
{
    memset((unsigned char *)h + h->off_sessions, 0, (size_t)(h->total_size - h->off_sessions));
    h->n_sessions = 0;
    h->n_passes = 0;
    h->n_scans = 0;
    h->marks = 0;
    h->last_seq = 0;
    h->log_end = 0;
}
