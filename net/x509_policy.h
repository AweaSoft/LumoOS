#ifndef LUMO_X509_POLICY_H
#define LUMO_X509_POLICY_H
#include <stdint.h>
#define X509_POLICY_OK 0
#define X509_POLICY_INVALID (-1)
#define X509_POLICY_UNSUPPORTED (-2)
#define X509_POLICY_NAME_CONSTRAINTS (-3)
#define X509_POLICY_SERVER_USAGE (-4)
#define X509_POLICY_MISSING_DNS (-5)
int32_t x509_policy_preflight(const uint8_t *der, uint32_t length, uint8_t is_leaf);
#endif
