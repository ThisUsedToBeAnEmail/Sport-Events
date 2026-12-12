#ifndef SE_CRC32C_H
#define SE_CRC32C_H

#include <stddef.h>
#include <stdint.h>

/* CRC-32C (Castagnoli). Start with 0 and feed the result back in to carry on over more bytes. */
uint32_t se_crc32c(uint32_t crc, const void *data, size_t len);

#endif
