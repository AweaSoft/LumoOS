#ifndef LUMO_CLIPBOARD_H
#define LUMO_CLIPBOARD_H
#include <stdint.h>
#define CLIPBOARD_LIMIT 8192U
int32_t clipboard_set(const char *text, uint32_t length);
const char *clipboard_get(uint32_t *length);
#endif
