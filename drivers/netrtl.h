#ifndef LUMO_NETRTL_H
#define LUMO_NETRTL_H
#include <stdint.h>
struct RtlApi {
    int32_t (*init)(void);
    void (*mac)(uint8_t *dest);
    int32_t (*send)(uint8_t *data, uint16_t length);
    int32_t (*complete)(void);
    int32_t (*receive)(uint8_t *data, uint16_t capacity);
    uint8_t (*link)(void);
    uint32_t (*rx_count)(void);
    uint32_t (*rx_dropped)(void);
};
extern const struct RtlApi *netrtl;
int32_t netrtl_load(void);
#endif
