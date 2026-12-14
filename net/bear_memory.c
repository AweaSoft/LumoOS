#include <stddef.h>
#include <stdint.h>

void *memcpy(void *destination, const void *source, size_t length)
{
    uint8_t *d = destination;
    const uint8_t *s = source;
    for (size_t i = 0; i < length; i++) d[i] = s[i];
    return destination;
}

void *memset(void *destination, int value, size_t length)
{
    uint8_t *d = destination;
    for (size_t i = 0; i < length; i++) d[i] = (uint8_t)value;
    return destination;
}

void *memmove(void *destination, const void *source, size_t length)
{
    uint8_t *d = destination;
    const uint8_t *s = source;
    uintptr_t a = (uintptr_t)d, b = (uintptr_t)s;
    if (a > b && a - b < length) while (length) { length--; d[length] = s[length]; }
    else for (size_t i = 0; i < length; i++) d[i] = s[i];
    return destination;
}

int memcmp(const void *left, const void *right, size_t length)
{
    const uint8_t *a = left, *b = right;
    for (size_t i = 0; i < length; i++) if (a[i] != b[i]) return (int)a[i] - (int)b[i];
    return 0;
}

size_t strlen(const char *text)
{
    size_t length = 0;
    while (text[length]) length++;
    return length;
}
