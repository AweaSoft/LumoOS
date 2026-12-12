#include <stdint.h>
#include "snapshot.h"
#include "fs.h"
#include "../drivers/storage.h"

#define SLOT_SECTORS 2052U
#define DATA_SECTORS 2051U
#define SLOT0 1U

static uint8_t stage[FS_SNAPSHOT_SIZE] __attribute__((section(".snapshot")));
static uint8_t header[512];
static uint8_t active_slot;
static uint8_t writable;
static uint32_t generation;

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void put32(uint8_t *p, uint32_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
    p[2] = (uint8_t)(value >> 16);
    p[3] = (uint8_t)(value >> 24);
}

static uint32_t checksum(const uint8_t *data, uint32_t size)
{
    uint32_t value = 2166136261U;
    for (uint32_t i = 0; i < size; i++) value = (value ^ data[i]) * 16777619U;
    return value;
}

static int32_t read_slot(uint8_t slot, uint32_t *version)
{
    uint32_t base = SLOT0 + (uint32_t)slot * SLOT_SECTORS;
    uint32_t sum;
    uint8_t blank = 1;
    if (storage_read(base, header)) return -1;
    for (uint32_t i = 0; i < sizeof(header); i++) if (header[i]) blank = 0;
    if (blank) return 0;
    if (header[0] != 'L' || header[1] != 'S' || header[2] != 'N' || header[3] != 'P' ||
        get32(header + 4) != 1 || get32(header + 12) != FS_SNAPSHOT_SIZE) return -2;
    *version = get32(header + 8);
    if (!*version || get32(header + 20) != (get32(header + 16) ^ *version ^ 0xA73C549BU)) return -2;
    for (uint32_t i = 24; i < sizeof(header); i++) if (header[i]) return -2;
    sum = get32(header + 16);
    for (uint32_t i = 0; i < DATA_SECTORS; i++) {
        if (storage_read(base + 1 + i, stage + i * 512U)) return -1;
    }
    if (checksum(stage, FS_SNAPSHOT_SIZE) != sum) return -2;
    return 1;
}

int32_t snapshot_startup(void)
{
    int32_t status[2];
    uint32_t versions[2] = {0, 0};
    int32_t first;
    writable = 0;
    generation = 0;
    active_slot = 1;
    if (storage_init()) return -1;
    status[0] = read_slot(0, &versions[0]);
    status[1] = read_slot(1, &versions[1]);
    if (status[0] == -1 || status[1] == -1) return -1;
    if (!status[0] && !status[1]) { writable = 1; return 1; }
    first = status[0] == 1 && status[1] == 1 ? ((int32_t)(versions[1] - versions[0]) > 0 ? 1 : 0) :
            (status[0] == 1 ? 0 : (status[1] == 1 ? 1 : -1));
    if (first < 0) return -2;
    for (uint32_t attempt = 0; attempt < 2; attempt++) {
        int32_t candidate = attempt ? 1 - first : first;
        uint32_t version;
        if (status[candidate] == 1 && read_slot((uint8_t)candidate, &version) == 1 &&
            fs_snapshot_import(stage, FS_SNAPSHOT_SIZE) == FS_OK) {
            active_slot = (uint8_t)candidate;
            generation = version;
            writable = 1;
            return (attempt || status[0] == -2 || status[1] == -2) ? 2 : 0;
        }
    }
    return -2;
}

int32_t snapshot_save(void)
{
    uint8_t slot;
    uint32_t base;
    uint32_t next;
    uint32_t sum;
    if (!writable) return -1;
    if (fs_snapshot_export(stage, FS_SNAPSHOT_SIZE) != FS_OK) return -1;
    slot = (uint8_t)(1U - active_slot);
    base = SLOT0 + (uint32_t)slot * SLOT_SECTORS;
    next = generation + 1;
    if (!next) next = 1;
    sum = checksum(stage, FS_SNAPSHOT_SIZE);
    for (uint32_t i = 0; i < DATA_SECTORS; i++) {
        if (storage_write(base + 1 + i, stage + i * 512U)) return -1;
    }
    if (storage_flush()) return -1;
    for (uint32_t i = 0; i < sizeof(header); i++) header[i] = 0;
    header[0] = 'L'; header[1] = 'S'; header[2] = 'N'; header[3] = 'P';
    put32(header + 4, 1);
    put32(header + 8, next);
    put32(header + 12, FS_SNAPSHOT_SIZE);
    put32(header + 16, sum);
    put32(header + 20, sum ^ next ^ 0xA73C549BU);
    if (storage_write(base, header) || storage_flush()) return -1;
    active_slot = slot;
    generation = next;
    return 0;
}
