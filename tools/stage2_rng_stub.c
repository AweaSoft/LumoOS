#include <stdint.h>

int stage2_random_error;

int32_t crypto_random(uint8_t *buf, uint32_t len)
{
    if (stage2_random_error) return -1;
    for (uint32_t i = 0; i < len; i++) buf[i] = (uint8_t)(i + 1);
    return 0;
}
