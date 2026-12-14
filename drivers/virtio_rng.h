#ifndef LUMO_VIRTIO_RNG_H
#define LUMO_VIRTIO_RNG_H
#include <stdint.h>
#define RANDOM_OK 0
#define RANDOM_UNAVAILABLE (-1)
#define RANDOM_INVALID (-2)
#define RANDOM_BUSY (-3)
int32_t crypto_random(uint8_t *buffer, uint32_t length);
#endif
