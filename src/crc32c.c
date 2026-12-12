#include "crc32c.h"

static uint32_t se_crc32c_table[256];
static int se_crc32c_ready;

static void se_crc32c_fill(void)
{
    uint32_t n, c;
    int bit;

    for (n = 0; n < 256; n++) {
        c = n;
        for (bit = 0; bit < 8; bit++) c = (c & 1) ? (c >> 1) ^ 0x82F63B78u : c >> 1;
        se_crc32c_table[n] = c;
    }
    se_crc32c_ready = 1;
}

uint32_t se_crc32c(uint32_t crc, const void *data, size_t len)
{
    const unsigned char *p = (const unsigned char *)data;

    if (!se_crc32c_ready) se_crc32c_fill();
    crc = ~crc;
    while (len--) crc = se_crc32c_table[(crc ^ *p++) & 0xff] ^ (crc >> 8);
    return ~crc;
}
