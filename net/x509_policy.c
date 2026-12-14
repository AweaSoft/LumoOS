#include "x509_policy.h"

struct DerView {
    const uint8_t *data;
    uint32_t size;
};

struct DerItem {
    uint8_t tag;
    struct DerView content;
};

static int32_t next(struct DerView *source, struct DerItem *item)
{
    uint32_t size, n, offset = 2;
    uint8_t first;
    if (source->size < 2) return -1;
    item->tag = source->data[0];
    if ((item->tag & 0x1FU) == 0x1FU) return -1;
    first = source->data[1];
    if (!(first & 0x80U)) size = first;
    else {
        n = first & 0x7FU;
        if (!n || n > 4 || source->size < 2U + n || source->data[2] == 0) return -1;
        size = 0;
        for (uint32_t i = 0; i < n; i++) size = (size << 8) | source->data[2U + i];
        if (size < 128U) return -1;
        offset += n;
    }
    if (size > source->size - offset) return -1;
    item->content.data = source->data + offset;
    item->content.size = size;
    source->data += offset + size;
    source->size -= offset + size;
    return 0;
}

static int32_t take(struct DerView *source, uint8_t tag, struct DerItem *item)
{
    return next(source, item) == 0 && item->tag == tag ? 0 : -1;
}

static uint8_t equal(const struct DerView *a, const uint8_t *b, uint32_t n)
{
    if (a->size != n) return 0;
    for (uint32_t i = 0; i < n; i++) if (a->data[i] != b[i]) return 0;
    return 1;
}

static uint8_t valid_oid(const struct DerView *oid)
{
    uint8_t first = 1;
    if (!oid->size) return 0;
    for (uint32_t i = 0; i < oid->size; i++) {
        uint8_t c = oid->data[i];
        if (first && c == 0x80U) return 0;
        first = (uint8_t)((c & 0x80U) == 0);
    }
    return first;
}

static int32_t extension_kind(const struct DerView *oid)
{
    static const uint8_t pkix_prefix[] = {0x55, 0x1d};
    static const uint8_t aia[] = {0x2b,0x06,0x01,0x05,0x05,0x07,0x01,0x01};
    static const uint8_t sct[] = {0x2b,0x06,0x01,0x04,0x01,0xd6,0x79,0x02,0x04,0x02};
    if (oid->size == 3 && oid->data[0] == pkix_prefix[0] && oid->data[1] == pkix_prefix[1]) {
        switch (oid->data[2]) {
        case 0x0e: return 1;
        case 0x0f: return 2;
        case 0x11: return 3;
        case 0x13: return 4;
        case 0x1e: return 5;
        case 0x1f: return 6;
        case 0x20: return 7;
        case 0x23: return 8;
        case 0x25: return 9;
        default: return 0;
        }
    }
    if (equal(oid, aia, sizeof(aia))) return 10;
    if (equal(oid, sct, sizeof(sct))) return 11;
    return 0;
}

static int32_t server_usage(const struct DerView *encoded)
{
    static const uint8_t server_auth[] = {0x2b,0x06,0x01,0x05,0x05,0x07,0x03,0x01};
    struct DerView outer = *encoded, oids;
    struct DerItem sequence, oid;
    uint32_t found = 0, count = 0;
    if (take(&outer, 0x30, &sequence) || outer.size) return X509_POLICY_INVALID;
    oids = sequence.content;
    while (oids.size) {
        if (++count > 64 || take(&oids, 0x06, &oid) || !valid_oid(&oid.content)) return X509_POLICY_INVALID;
        found |= equal(&oid.content, server_auth, sizeof(server_auth));
    }
    if (!count) return X509_POLICY_INVALID;
    return found ? X509_POLICY_OK : X509_POLICY_SERVER_USAGE;
}

static int32_t signing_usage(const struct DerView *encoded)
{
    struct DerView outer = *encoded;
    struct DerItem bits;
    if (take(&outer, 0x03, &bits) || outer.size || bits.content.size < 2 ||
        bits.content.data[0] > 7U) return X509_POLICY_INVALID;
    return (bits.content.data[1] & 0x80U) ? X509_POLICY_OK : X509_POLICY_SERVER_USAGE;
}

static int32_t dns_present(const struct DerView *encoded)
{
    struct DerView outer = *encoded, names;
    struct DerItem sequence, name;
    uint8_t found = 0;
    uint32_t count = 0;
    if (take(&outer, 0x30, &sequence) || outer.size) return X509_POLICY_INVALID;
    names = sequence.content;
    while (names.size) {
        if (++count > 128 || next(&names, &name)) return X509_POLICY_INVALID;
        if (name.tag != 0xa0 && name.tag != 0x81 && name.tag != 0x82 &&
            name.tag != 0xa3 && name.tag != 0xa4 && name.tag != 0xa5 &&
            name.tag != 0x86 && name.tag != 0x87 && name.tag != 0x88) return X509_POLICY_INVALID;
        if (name.tag == 0x82) {
            if (!name.content.size || name.content.size > 253) return X509_POLICY_INVALID;
            for (uint32_t i = 0; i < name.content.size; i++) {
                uint8_t c = name.content.data[i];
                if (c < 0x21 || c > 0x7e) return X509_POLICY_INVALID;
            }
            found = 1;
        }
    }
    if (!count) return X509_POLICY_INVALID;
    return found ? X509_POLICY_OK : X509_POLICY_MISSING_DNS;
}

static int32_t check_extensions(struct DerView encoded, uint8_t is_leaf)
{
    struct DerItem sequence, extension, oid, field;
    struct DerView extensions, fields;
    uint32_t seen = 0, count = 0;
    uint8_t have_dns = 0;
    if (take(&encoded, 0x30, &sequence) || encoded.size) return X509_POLICY_INVALID;
    extensions = sequence.content;
    while (extensions.size) {
        uint8_t critical = 0;
        int32_t kind, result;
        if (++count > 32 || take(&extensions, 0x30, &extension)) return X509_POLICY_INVALID;
        fields = extension.content;
        if (take(&fields, 0x06, &oid) || !valid_oid(&oid.content)) return X509_POLICY_INVALID;
        kind = extension_kind(&oid.content);
        if (!kind) return X509_POLICY_UNSUPPORTED;
        if (seen & (1U << kind)) return X509_POLICY_INVALID;
        seen |= 1U << kind;
        if (next(&fields, &field)) return X509_POLICY_INVALID;
        if (field.tag == 0x01) {
            if (field.content.size != 1 || field.content.data[0] != 0xff) return X509_POLICY_INVALID;
            critical = 1;
            if (next(&fields, &field)) return X509_POLICY_INVALID;
        }
        if (field.tag != 0x04 || fields.size) return X509_POLICY_INVALID;
        if (kind == 5) return X509_POLICY_NAME_CONSTRAINTS;
        if (critical && kind != 2 && kind != 3 && kind != 4 && kind != 9) return X509_POLICY_UNSUPPORTED;
        if (kind == 2 && is_leaf) {
            result = signing_usage(&field.content);
            if (result) return result;
        }
        if (kind == 9) {
            result = server_usage(&field.content);
            if (result) return result;
        }
        if (kind == 3 && is_leaf) {
            result = dns_present(&field.content);
            if (result) return result;
            have_dns = 1;
        }
    }
    return is_leaf && !have_dns ? X509_POLICY_MISSING_DNS : X509_POLICY_OK;
}

int32_t x509_policy_preflight(const uint8_t *der, uint32_t length, uint8_t is_leaf)
{
    struct DerView input, certificate, tbs;
    struct DerItem outer, item, signature;
    uint8_t last_optional = 0, has_extensions = 0;
    int32_t result;
    if (!der || !length || length > 16384U || is_leaf > 1) return X509_POLICY_INVALID;
    input.data = der; input.size = length;
    if (take(&input, 0x30, &outer) || input.size) return X509_POLICY_INVALID;
    certificate = outer.content;
    if (take(&certificate, 0x30, &item)) return X509_POLICY_INVALID;
    tbs = item.content;
    if (take(&certificate, 0x30, &signature) || take(&certificate, 0x03, &signature) || certificate.size ||
        signature.content.size < 2 || signature.content.data[0] != 0) return X509_POLICY_INVALID;
    if (next(&tbs, &item)) return X509_POLICY_INVALID;
    if (item.tag == 0xa0 && next(&tbs, &item)) return X509_POLICY_INVALID;
    if (item.tag != 0x02) return X509_POLICY_INVALID;
    for (uint32_t i = 0; i < 5; i++) if (take(&tbs, 0x30, &item)) return X509_POLICY_INVALID;
    while (tbs.size) {
        if (next(&tbs, &item)) return X509_POLICY_INVALID;
        if (item.tag == 0x81 && last_optional < 1) last_optional = 1;
        else if (item.tag == 0x82 && last_optional < 2) last_optional = 2;
        else if (item.tag == 0xa3 && last_optional < 3) {
            last_optional = 3;
            has_extensions = 1;
            result = check_extensions(item.content, is_leaf);
            if (result) return result;
        } else return X509_POLICY_INVALID;
    }
    if (is_leaf && !has_extensions) return X509_POLICY_MISSING_DNS;
    return X509_POLICY_OK;
}
