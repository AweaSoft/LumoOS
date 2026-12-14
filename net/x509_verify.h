#ifndef LUMO_X509_VERIFY_H
#define LUMO_X509_VERIFY_H
#include <stdint.h>
#include "../drivers/rtc.h"

#define X509_VERIFY_OK 0
#define X509_VERIFY_INVALID (-1)
#define X509_VERIFY_TIME_UNCONFIRMED (-2)
#define X509_VERIFY_TIME_INVALID (-3)
#define X509_VERIFY_POLICY (-4)
#define X509_VERIFY_CHAIN (-5)
#define X509_VERIFY_KEY (-6)
#define X509_VERIFY_BUSY (-7)
#define X509_VERIFY_RTC_ERROR (-8)
#define X509_KEY_RSA 1
#define X509_KEY_EC 2

struct X509Certificate {
    const uint8_t *der;
    uint32_t length;
};

struct X509PublicKey {
    uint32_t type;
    uint32_t curve;
    uint32_t first_length;
    uint32_t second_length;
    uint8_t first[512];
    uint8_t second[16];
};

int32_t x509_verify_server(const char *hostname, const struct X509Certificate *chain,
    uint32_t count, const struct RtcUtc *utc, uint32_t time_confirmed,
    struct X509PublicKey *output, int32_t *detail);

int32_t x509_verify_server_qemu_rtc(const char *hostname, const struct X509Certificate *chain,
    uint32_t count, struct X509PublicKey *output, int32_t *detail);

#endif
