/* The engine tested from C with no Perl: se_ctest DATA_DIR RUN_DIR. Built by make ctest with the
   address and undefined behaviour sanitizers. The run directory is left holding a whole log. */

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include "se.h"
#include "sha256.h"
#include "crc32c.h"

static int checks;
static int failures;

#define OK(cond, name) \
    do { \
        checks++; \
        if (!(cond)) { \
            failures++; \
            printf("not ok - %s (line %d)\n", name, __LINE__); \
        } \
    } while (0)

static const char key[] = "ctest-key-abcdefghijklmnopqrstuvwxyz-abcdefghijklmnop";

static int hex_is(const unsigned char *bytes, size_t len, const char *want)
{
    char got[130];
    size_t i;

    for (i = 0; i < len; i++) snprintf(got + i * 2, 3, "%02x", bytes[i]);
    return strcmp(got, want) == 0;
}

static void test_sha256(void)
{
    static const char two_blocks[] = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    unsigned char sum[32];
    char *million;
    se_sha256 ctx;
    size_t i;

    se_sha256_once("abc", 3, sum);
    OK(hex_is(sum, 32, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"), "SHA-256 of abc");
    se_sha256_once(two_blocks, strlen(two_blocks), sum);
    OK(hex_is(sum, 32, "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"),
       "SHA-256 of the 448 bit message");
    se_sha256_once("", 0, sum);
    OK(hex_is(sum, 32, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"), "SHA-256 of nothing");

    million = (char *)malloc(1000000);
    memset(million, 'a', 1000000);
    se_sha256_init(&ctx);
    for (i = 0; i < 1000000; i += 977) se_sha256_update(&ctx, million + i, i + 977 > 1000000 ? 1000000 - i : 977);
    se_sha256_final(&ctx, sum);
    OK(hex_is(sum, 32, "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"),
       "SHA-256 of a million a, fed in pieces");
    free(million);
}

static void test_hmac(void)
{
    unsigned char k[131];
    unsigned char msg[50];
    unsigned char tag[32];
    unsigned char other[32];
    static const char long_key_msg[] = "Test Using Larger Than Block-Size Key - Hash Key First";

    memset(k, 0x0b, 20);
    se_hmac_sha256(k, 20, (const unsigned char *)"Hi There", 8, tag);
    OK(hex_is(tag, 32, "b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7"), "HMAC, RFC 4231 case 1");
    se_hmac_sha256((const unsigned char *)"Jefe", 4, (const unsigned char *)"what do ya want for nothing?", 28, tag);
    OK(hex_is(tag, 32, "5bdcc146bf60754e6a04242" "6089575c75a003f089d2739839dec58b964ec3843"), "HMAC, RFC 4231 case 2");
    memset(k, 0xaa, 20);
    memset(msg, 0xdd, 50);
    se_hmac_sha256(k, 20, msg, 50, tag);
    OK(hex_is(tag, 32, "773ea91e36800e46854db8ebd09181a72959098b3ef8c122d9635514ced565fe"), "HMAC, RFC 4231 case 3");
    memset(k, 0xaa, 131);
    se_hmac_sha256(k, 131, (const unsigned char *)long_key_msg, strlen(long_key_msg), tag);
    OK(hex_is(tag, 32, "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c51405" "46040f0ee37f54"), "HMAC, RFC 4231 case 6");

    memcpy(other, tag, 32);
    OK(se_same_bytes(tag, other, 32) == 1, "the same bytes compare the same");
    other[31] ^= 1;
    OK(se_same_bytes(tag, other, 32) == 0, "a last byte that differs is seen");
    other[31] ^= 1;
    other[0] ^= 0x80;
    OK(se_same_bytes(tag, other, 32) == 0, "a first byte that differs is seen");
}

static void test_crc32c(void)
{
    uint32_t whole = se_crc32c(0, "123456789", 9);
    uint32_t parts = se_crc32c(se_crc32c(0, "1234", 4), "56789", 5);

    OK(whole == 0xE3069283u, "CRC-32C of 123456789");
    OK(parts == whole, "CRC-32C carried over two pieces");
    OK(se_crc32c(0, "", 0) == 0, "CRC-32C of nothing");
}

static void test_data(const char *dir)
{
    se_data data;
    char err[320];
    const se_venue *venue;
    const se_person *person;

    err[0] = 0;
    OK(se_data_load(dir, &data, err, sizeof err) == 0, "the arden data loads");
    if (err[0]) printf("# %s\n", err);
    OK(data.n_zones == 6 && data.n_venues == 3 && data.n_gates == 4, "six zones, three venues, four gates");
    OK(data.n_sports == 1 && data.n_events == 4 && data.n_people == 26, "one sport, four events, twenty-six people");
    OK(data.lim_sessions == 64 && data.lim_passes == 256 && data.lim_scans == 4096, "the limits");
    OK(strcmp(data.city, "Arden") == 0 && strcmp(data.day0, "2027-07-20") == 0 && strcmp(data.tz, "+0100") == 0,
       "the city");
    venue = (const se_venue *)se_data_find(data.venues, data.n_venues, sizeof(se_venue), 2);
    OK(venue && venue->changeover == 2700 && strcmp(venue->name, "Arden-Pool") == 0, "a venue found by id");
    OK(se_data_find(data.venues, data.n_venues, sizeof(se_venue), 4) == NULL, "a venue that is not there");
    person = (const se_person *)se_data_find(data.people, data.n_people, sizeof(se_person), 26);
    OK(person && person->role == SE_ROLE_OFFICIAL && person->sport == 0, "the last person found by id");
    se_data_free(&data);

    OK(se_data_load("/no/such/data/dir", &data, err, sizeof err) == -1, "data that is not there is refused");
    OK(strstr(err, "city.txt: cannot read") != NULL, "and the reason names the file");
}

static void test_engine(const char *data_dir, const char *run_dir)
{
    char err[320];
    char token[SE_TOKEN_MAX];
    char forged[SE_TOKEN_MAX];
    char path[1100];
    se_result r;
    se_scan_result sr;
    uint64_t last;
    uint32_t passes, sessions, scans;
    uint32_t mark = 0;
    int fd;
    se *s;

    err[0] = 0;
    s = se_open(run_dir, data_dir, (const unsigned char *)key, 8, err, sizeof err);
    OK(s == NULL && strstr(err, "at least 32 bytes"), "a short key is refused");
    s = se_open(run_dir, data_dir, (const unsigned char *)key, strlen(key), err, sizeof err);
    OK(s != NULL, "the run opens");
    if (!s) {
        printf("# %s\n", err);
        return;
    }
    OK(s->h->last_seq == 1 && s->h->log_end == SE_LOG_HEAD + SE_B_HEADER, "a new log holds its header");

    OK(se_schedule(s, 100, 1, 1, 1, 36000, 43200, 34200, &r) == 0 && r.ok && r.seq == 2, "a session is scheduled");
    OK(se_schedule(s, 101, 2, 1, 1, 43199, 50000, 43000, &r) == 0 && !r.ok && strcmp(r.reason, "overlap") == 0
       && r.with == 1, "an overlap is refused and names the session");
    OK(se_schedule(s, 102, 2, 1, 1, 46799, 50000, 43000, &r) == 0 && !r.ok && strcmp(r.reason, "changeover") == 0,
       "a start inside the changeover is refused");
    OK(se_schedule(s, 103, 2, 1, 1, 46800, 50000, 43000, &r) == 0 && r.ok, "a start at the changeover is accepted");
    OK(se_schedule(s, 104, 3, 1, 2, -SE_TIME_MAX - 1, 0, -SE_TIME_MAX - 2, &r) == 0 && !r.ok
       && strcmp(r.reason, "times") == 0, "a time out of range is refused");

    OK(se_issue_pass(s, 200, 3, 3, &r, token) == 0 && r.ok && r.id == 1, "a pass is issued");
    OK(strncmp(token, "SE1.1.3.0000000000000003.", 25) == 0 && strlen(token) == 25 + 64, "with a token in the one form");
    OK(se_issue_pass(s, 201, 99, 1, &r, forged) == 0 && !r.ok && strcmp(r.reason, "unknown_person") == 0,
       "a person who is not there is refused");
    OK(se_issue_pass(s, 201, 3, (uint64_t)1 << 63, &r, forged) == 0 && !r.ok && strcmp(r.reason, "unknown_zone") == 0
       && r.with == 64, "zone 64 is refused where the data does not hold it");

    OK(se_scan_gate(s, 300, 1, 1, 1, token, strlen(token), &sr) == 0 && sr.open && !sr.duplicate && sr.pass == 1,
       "a gate in the zones opens");
    OK(se_scan_gate(s, 301, 1, 1, 4, token, strlen(token), &sr) == 0 && sr.open && sr.duplicate && sr.at == 300,
       "the same scan again gets the first answer");
    OK(se_scan_gate(s, 302, 1, 2, 4, token, strlen(token), &sr) == 0 && !sr.open && sr.reason == SE_R_ZONE,
       "a gate outside the zones is refused");
    strcpy(forged, token);
    forged[strlen(forged) - 1] = forged[strlen(forged) - 1] == '0' ? '1' : '0';
    OK(se_scan_gate(s, 303, 1, 3, 1, forged, strlen(forged), &sr) == 0 && !sr.open && sr.reason == SE_R_FORGED
       && sr.pass == 0, "a changed tag is forged");
    OK(se_scan_gate(s, 304, 1, 4, 1, token, 10, &sr) == 0 && sr.reason == SE_R_FORGED, "a token cut short is forged");
    OK(se_scan_gate(s, 305, 1, 5, 1, "", 0, &sr) == 0 && sr.reason == SE_R_FORGED, "an empty token is forged");
    OK(se_scan_gate(s, 306, 2, 0xffffffffffffffffULL, 99, token, strlen(token), &sr) == 0
       && sr.reason == SE_R_UNKNOWN_GATE, "a gate that is not there, with the largest sequence");

    OK(se_cancel_pass(s, 400, 1, &r) == 0 && r.ok, "the pass is cancelled");
    OK(se_cancel_pass(s, 401, 1, &r) == 0 && !r.ok && strcmp(r.reason, "already_cancelled") == 0, "once");
    OK(se_scan_gate(s, 402, 1, 6, 1, token, strlen(token), &sr) == 0 && !sr.open && sr.reason == SE_R_CANCELLED,
       "a cancelled pass is refused at once");

    OK(se_mark(s, (const unsigned char *)"ctest", 5, &r) == 0 && r.ok, "a test mark is logged");
    mark = 77;
    OK(se_test_region_mark(s, 1, &mark) == 0, "a region mark is set");
    mark = 0;
    OK(se_test_region_mark(s, 0, &mark) == 0 && mark == 77, "and read");

    OK(se_begin(s, 0) == 0, "a read begins");
    last = s->h->last_seq;
    sessions = s->h->n_sessions;
    passes = s->h->n_passes;
    scans = s->h->n_scans;
    OK(sessions == 2 && passes == 1 && scans == 7 && s->h->marks == 1, "two sessions, one pass, seven scans, one mark");
    OK(se_scan_find(s->h, 1, 2) != NULL && se_scan_find(s->h, 3, 2) == NULL, "a scan is found by scanner and sequence");
    se_end(s);
    se_close(s);

    snprintf(path, sizeof path, "%s/region.bin", run_dir);
    OK(unlink(path) == 0, "the region is thrown away");
    s = se_open(run_dir, data_dir, (const unsigned char *)key, strlen(key), err, sizeof err);
    OK(s != NULL, "the run opens from its log alone");
    if (!s) {
        printf("# %s\n", err);
        return;
    }
    OK(se_begin(s, 0) == 0, "a read begins");
    OK(s->h->last_seq == last && s->h->n_sessions == sessions && s->h->n_passes == passes && s->h->n_scans == scans,
       "the replay gives the same counts");
    OK(SE_PASSES(s->h)[0].cancelled == 1 && SE_PASSES(s->h)[0].cancelled_at == 400, "and the cancel");
    se_token(s, SE_PASSES(s->h), forged);
    OK(strcmp(forged, token) == 0, "and the same token text");
    se_end(s);
    se_close(s);

    snprintf(path, sizeof path, "%s/log.bin", run_dir);
    fd = open(path, O_WRONLY | O_APPEND);
    OK(fd >= 0 && write(fd, "\x20\x00\x00\x00\x05\x00\x00\x00torn", 12) == 12, "half a record is left at the end of the log");
    if (fd >= 0) close(fd);
    s = se_open(run_dir, data_dir, (const unsigned char *)key, strlen(key), err, sizeof err);
    OK(s != NULL, "the run opens with a torn record at its end");
    if (!s) {
        printf("# %s\n", err);
        return;
    }
    OK(se_begin(s, 0) == 0 && s->h->last_seq == last, "and holds every record before it");
    se_end(s);
    OK(se_issue_pass(s, 500, 4, 2, &r, token) == 0 && r.ok && r.id == 2 && r.seq == last + 1,
       "the next change takes the sequence the torn record would have had");
    se_close(s);
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fputs("usage: se_ctest DATA_DIR RUN_DIR\n", stderr);
        return 2;
    }
    printf("# engine %s, test hooks %d\n", se_version(), se_test_hooks());
    test_sha256();
    test_hmac();
    test_crc32c();
    test_data(argv[1]);
    test_engine(argv[1], argv[2]);
    printf("%s - %d checks, %d failed\n", failures ? "not ok" : "ok", checks, failures);
    return failures ? 1 : 0;
}
