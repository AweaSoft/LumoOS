#include <stdint.h>
#include "bearssl.h"
#include "x509_verify.h"
#include "x509_policy.h"
#include "crypto.h"

extern const br_x509_trust_anchor lumo_x509_anchors[];
extern const uint32_t lumo_x509_anchor_count;
static br_x509_minimal_context validator;
static volatile uint32_t validator_busy;

static int32_t valid_hostname(const char *name)
{
    uint32_t i = 0, label = 0;
    uint8_t alpha = 0;
    if (!name) return 0;
    while (i < 254U && name[i]) {
        unsigned char c = (unsigned char)name[i];
        if (c == '.') {
            if (!label || name[i - 1] == '-') return 0;
            label = 0;
        } else {
            if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '-')) return 0;
            if (!label && c == '-') return 0;
            if (++label > 63U) return 0;
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) alpha = 1;
        }
        i++;
    }
    return i > 0U && i <= 253U && label > 0U && name[i - 1] != '-' && alpha;
}

static int32_t trusted_time(const struct RtcUtc *utc, uint32_t *days, uint32_t *seconds)
{
    if (rtc_to_calendar(utc, days, seconds)) return 0;
    if (*days < 736118U || *days > 743423U) return 0;
    if (*days == 736118U && *seconds < 39878U) return 0;
    if (*days == 743423U && *seconds > 39878U) return 0;
    return 1;
}

static int32_t copy_key(const br_x509_pkey *key, unsigned usages, struct X509PublicKey *out)
{
    if (!key || !(usages & BR_KEYTYPE_SIGN)) return X509_VERIFY_KEY;
    if (key->key_type == BR_KEYTYPE_RSA) {
        const br_rsa_public_key *rsa = &key->key.rsa;
        if (!rsa->n || !rsa->e || rsa->nlen < 256U || rsa->nlen > sizeof(out->first) ||
            rsa->elen == 0U || rsa->elen > sizeof(out->second) ||
            rsa->n[0] == 0U || rsa->e[0] == 0U ||
            (rsa->nlen == 256U && !(rsa->n[0] & 0x80U)) ||
            !(rsa->n[rsa->nlen - 1U] & 1U) || !(rsa->e[rsa->elen - 1U] & 1U) || (rsa->elen == 1U && rsa->e[0] < 3U)) return X509_VERIFY_KEY;
        out->type = X509_KEY_RSA;
        out->first_length = (uint32_t)rsa->nlen;
        out->second_length = (uint32_t)rsa->elen;
        for (uint32_t i = 0; i < out->first_length; i++) out->first[i] = rsa->n[i];
        for (uint32_t i = 0; i < out->second_length; i++) out->second[i] = rsa->e[i];
        return X509_VERIFY_OK;
    }
    if (key->key_type == BR_KEYTYPE_EC) {
        const br_ec_public_key *ec = &key->key.ec;
        if (!ec->q || (ec->curve != BR_EC_secp256r1 && ec->curve != BR_EC_secp384r1 && ec->curve != BR_EC_secp521r1) ||
            ec->qlen > sizeof(out->first) || ec->qlen < 2U || ec->q[0] != 0x04U) return X509_VERIFY_KEY;
        out->type = X509_KEY_EC;
        out->curve = (uint32_t)ec->curve;
        out->first_length = (uint32_t)ec->qlen;
        for (uint32_t i = 0; i < out->first_length; i++) out->first[i] = ec->q[i];
        {
            static const uint8_t one[1] = {1};
            if (!br_ec_prime_i31.mul(out->first, out->first_length, one, 1, ec->curve)) return X509_VERIFY_KEY;
        }
        return X509_VERIFY_OK;
    }
    return X509_VERIFY_KEY;
}

int32_t x509_verify_server(const char *hostname, const struct X509Certificate *chain,
    uint32_t count, const struct RtcUtc *utc, uint32_t time_confirmed,
    struct X509PublicKey *output, int32_t *detail)
{
    uint32_t days, seconds, total = 0;
    int32_t result = X509_VERIFY_OK;
    unsigned engine_error, usages = 0;
    const br_x509_pkey *key;
    if (!output) return X509_VERIFY_INVALID;
    crypto_wipe(output, sizeof(*output));
    if (detail) *detail = 0;
    if (!valid_hostname(hostname) || !chain || !count || count > 8U || !utc) return X509_VERIFY_INVALID;
    if (time_confirmed != 1U) return X509_VERIFY_TIME_UNCONFIRMED;
    if (!trusted_time(utc, &days, &seconds)) return X509_VERIFY_TIME_INVALID;
    for (uint32_t i = 0; i < count; i++) {
        int32_t policy;
        if (!chain[i].der || !chain[i].length || chain[i].length > 16384U || total > 65536U - chain[i].length) return X509_VERIFY_INVALID;
        total += chain[i].length;
        policy = x509_policy_preflight(chain[i].der, chain[i].length, i == 0);
        if (policy != X509_POLICY_OK) {
            if (detail) *detail = policy;
            return X509_VERIFY_POLICY;
        }
    }
    if (__sync_lock_test_and_set(&validator_busy, 1U)) return X509_VERIFY_BUSY;
    br_x509_minimal_init_full(&validator, lumo_x509_anchors, lumo_x509_anchor_count);
    br_x509_minimal_set_minrsa(&validator, 256);
    br_x509_minimal_set_hash(&validator, br_md5_ID, 0);
    br_x509_minimal_set_hash(&validator, br_sha1_ID, 0);
    br_x509_minimal_set_time(&validator, days, seconds);
    validator.vtable->start_chain(&validator.vtable, hostname);
    for (uint32_t i = 0; i < count; i++) {
        validator.vtable->start_cert(&validator.vtable, chain[i].length);
        validator.vtable->append(&validator.vtable, chain[i].der, chain[i].length);
        validator.vtable->end_cert(&validator.vtable);
    }
    engine_error = validator.vtable->end_chain(&validator.vtable);
    if (engine_error != 0U) {
        if (detail) *detail = (int32_t)engine_error;
        result = X509_VERIFY_CHAIN;
    } else {
        key = validator.vtable->get_pkey(&validator.vtable, &usages);
        result = copy_key(key, usages, output);
    }
    if (result != X509_VERIFY_OK) crypto_wipe(output, sizeof(*output));
    crypto_wipe(&validator, sizeof(validator));
    __sync_lock_release(&validator_busy);
    return result;
}
