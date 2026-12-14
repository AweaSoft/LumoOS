#include "x509_verify.h"
#include "crypto.h"

#ifndef LUMO_TRUST_QEMU_RTC
#define LUMO_TRUST_QEMU_RTC 0
#endif

#if LUMO_TRUST_QEMU_RTC != 0 && LUMO_TRUST_QEMU_RTC != 1
#error Invalid LUMO_TRUST_QEMU_RTC
#endif

int32_t x509_verify_server_qemu_rtc(const char *hostname, const struct X509Certificate *chain,
    uint32_t count, struct X509PublicKey *output, int32_t *detail)
{
    if (!output) return X509_VERIFY_INVALID;
    crypto_wipe(output, sizeof(*output));
    if (detail) *detail = 0;
#if LUMO_TRUST_QEMU_RTC == 1
    struct RtcUtc utc;
    if (rtc_read_utc(&utc) != 0) return X509_VERIFY_RTC_ERROR;
    return x509_verify_server(hostname, chain, count, &utc, 1U, output, detail);
#else
    (void)hostname;
    (void)chain;
    (void)count;
    return X509_VERIFY_TIME_UNCONFIRMED;
#endif
}
