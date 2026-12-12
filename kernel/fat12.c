#include <stdint.h>
#include "fat12.h"
#include "fs.h"
#include "../drivers/floppy.h"

#define FAT_MAX_SECTORS 12U

struct FatVolume {
    uint32_t total_sectors;
    uint32_t fat_start;
    uint32_t fat_sectors;
    uint32_t root_start;
    uint32_t root_sectors;
    uint32_t root_entries;
    uint32_t data_start;
    uint32_t cluster_count;
    uint8_t sectors_per_cluster;
};

static uint8_t sector_data[512];
static uint8_t fat_data[FAT_MAX_SECTORS * 512];
static uint8_t visited[512];
static uint8_t file_buffer[FS_POOL_SIZE] __attribute__((section(".floppy_buffer")));

static uint16_t read_u16(const uint8_t *data)
{
    return (uint16_t)((uint16_t)data[0] | ((uint16_t)data[1] << 8));
}

static uint32_t read_u32(const uint8_t *data)
{
    return (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
           ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

static uint8_t name_character(char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
}

static int32_t fat_name(const char *path, uint8_t result[11])
{
    uint32_t base = 0;
    uint32_t extension = 0;
    uint8_t dot = 0;

    if (path == 0) return FLOPPY_BAD_NAME;
    if (*path == '/') path++;
    for (uint32_t i = 0; i < 11; i++) result[i] = ' ';
    while (*path != '\0') {
        char ch = *path++;
        if (ch == '.') {
            if (dot || base == 0) return FLOPPY_BAD_NAME;
            dot = 1;
            continue;
        }
        if (!name_character(ch)) return FLOPPY_BAD_NAME;
        if (ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
        if (!dot) {
            if (base == 8) return FLOPPY_BAD_NAME;
            result[base++] = (uint8_t)ch;
        } else {
            if (extension == 3) return FLOPPY_BAD_NAME;
            result[8 + extension++] = (uint8_t)ch;
        }
    }
    if (base == 0 || (dot && extension == 0)) return FLOPPY_BAD_NAME;
    return FLOPPY_OK;
}

static int32_t read_volume(struct FatVolume *volume)
{
    uint32_t reserved;
    uint32_t fats;
    uint32_t total;
    uint8_t clusters;
    int32_t result = floppy_read_sector(0, sector_data);
    if (result != FLOPPY_OK) return result;
    if (sector_data[510] != 0x55 || sector_data[511] != 0xAA) return FLOPPY_BAD_FORMAT;
    if (read_u16(sector_data + 11) != 512) return FLOPPY_BAD_FORMAT;
    if (read_u16(sector_data + 24) != 18 || read_u16(sector_data + 26) != 2) return FLOPPY_BAD_FORMAT;
    clusters = sector_data[13];
    reserved = read_u16(sector_data + 14);
    fats = sector_data[16];
    volume->root_entries = read_u16(sector_data + 17);
    total = read_u16(sector_data + 19);
    if (total == 0) total = read_u32(sector_data + 32);
    volume->fat_sectors = read_u16(sector_data + 22);
    if (clusters == 0 || clusters > 8 || (clusters & (clusters - 1)) != 0) return FLOPPY_BAD_FORMAT;
    if (reserved == 0 || fats == 0 || fats > 2) return FLOPPY_BAD_FORMAT;
    if (volume->fat_sectors == 0 || volume->fat_sectors > FAT_MAX_SECTORS) return FLOPPY_BAD_FORMAT;
    if (volume->root_entries == 0 || volume->root_entries > 224) return FLOPPY_BAD_FORMAT;
    if (total == 0 || total > 2880) return FLOPPY_BAD_FORMAT;
    volume->total_sectors = total;
    volume->sectors_per_cluster = clusters;
    volume->fat_start = reserved;
    volume->root_start = reserved + fats * volume->fat_sectors;
    volume->root_sectors = (volume->root_entries * 32 + 511) / 512;
    volume->data_start = volume->root_start + volume->root_sectors;
    if (volume->data_start >= total) return FLOPPY_BAD_FORMAT;
    volume->cluster_count = (total - volume->data_start) / clusters;
    if (volume->cluster_count == 0 || volume->cluster_count >= 4085) return FLOPPY_BAD_FORMAT;
    return FLOPPY_OK;
}

static int32_t find_entry(const struct FatVolume *volume, const uint8_t name[11], uint16_t *cluster, uint32_t *size)
{
    uint32_t entry_index = 0;
    for (uint32_t sector = 0; sector < volume->root_sectors; sector++) {
        int32_t result = floppy_read_sector(volume->root_start + sector, sector_data);
        if (result != FLOPPY_OK) return result;
        for (uint32_t offset = 0; offset < 512 && entry_index < volume->root_entries; offset += 32, entry_index++) {
            const uint8_t *entry = sector_data + offset;
            uint8_t match = 1;
            if (entry[0] == 0) return FLOPPY_NOT_FOUND;
            if (entry[0] == 0xE5 || (entry[11] & 0x18) != 0) continue;
            for (uint32_t i = 0; i < 11; i++) {
                if (entry[i] != name[i]) match = 0;
            }
            if (match) {
                *cluster = read_u16(entry + 26);
                *size = read_u32(entry + 28);
                return FLOPPY_OK;
            }
        }
    }
    return FLOPPY_NOT_FOUND;
}

static int32_t load_fat(const struct FatVolume *volume)
{
    for (uint32_t sector = 0; sector < volume->fat_sectors; sector++) {
        int32_t result = floppy_read_sector(volume->fat_start + sector, fat_data + sector * 512);
        if (result != FLOPPY_OK) return result;
    }
    return FLOPPY_OK;
}

static int32_t next_cluster(const struct FatVolume *volume, uint16_t current, uint16_t *next)
{
    uint32_t offset = (uint32_t)current + (uint32_t)current / 2;
    uint16_t value;
    if (offset + 1 >= volume->fat_sectors * 512) return FLOPPY_BAD_FORMAT;
    value = read_u16(fat_data + offset);
    if (current & 1) value >>= 4;
    *next = value & 0x0FFF;
    return FLOPPY_OK;
}

static int32_t load_contents(const struct FatVolume *volume, uint16_t cluster, uint32_t size)
{
    uint32_t written = 0;
    int32_t result;

    if (size == 0) return FLOPPY_OK;
    result = load_fat(volume);
    if (result != FLOPPY_OK) return result;
    for (uint32_t i = 0; i < sizeof(visited); i++) visited[i] = 0;

    while (written < size) {
        uint32_t first_sector;
        if (cluster < 2 || cluster >= volume->cluster_count + 2) return FLOPPY_BAD_FORMAT;
        if (visited[cluster / 8] & (uint8_t)(1U << (cluster % 8))) return FLOPPY_BAD_FORMAT;
        visited[cluster / 8] |= (uint8_t)(1U << (cluster % 8));
        first_sector = volume->data_start + (uint32_t)(cluster - 2) * volume->sectors_per_cluster;
        for (uint32_t i = 0; i < volume->sectors_per_cluster && written < size; i++) {
            uint32_t count = size - written;
            if (count > 512) count = 512;
            if (first_sector + i >= volume->total_sectors) return FLOPPY_BAD_FORMAT;
            result = floppy_read_sector(first_sector + i, sector_data);
            if (result != FLOPPY_OK) return result;
            for (uint32_t j = 0; j < count; j++) file_buffer[written + j] = sector_data[j];
            written += count;
        }
        if (written < size) {
            uint16_t next;
            result = next_cluster(volume, cluster, &next);
            if (result != FLOPPY_OK) return result;
            if (next >= 0x0FF0) return FLOPPY_BAD_FORMAT;
            cluster = next;
        }
    }
    return FLOPPY_OK;
}

static int32_t import_to(const char *name, const char *target, uint8_t overwrite)
{
    struct FatVolume volume;
    uint8_t short_name[11];
    uint16_t cluster;
    uint32_t size;
    uint8_t created = 0;
    int32_t result = fat_name(name, short_name);
    if (result != FLOPPY_OK) return result;
    if (!target) return FS_INVALID;
    result = read_volume(&volume);
    if (result == FLOPPY_OK) result = find_entry(&volume, short_name, &cluster, &size);
    if (result == FLOPPY_OK && size > FS_POOL_SIZE) result = FLOPPY_TOO_LARGE;
    if (result == FLOPPY_OK) result = load_contents(&volume, cluster, size);
    floppy_stop();
    if (result != FLOPPY_OK) return result;
    result = fs_create(target);
    if (result == FS_OK) created = 1;
    else if (result != FS_EXISTS || !overwrite) return result;
    result = fs_write(target, file_buffer, size);
    if (result != FS_OK && created) fs_remove(target);
    return result;
}

int32_t fat12_import(const char *name)
{
    return import_to(name, name, 1);
}

int32_t fat12_import_as(const char *name, const char *target)
{
    return import_to(name, target, 0);
}

int32_t fat12_list(int32_t (*visit)(const char *name))
{
    struct FatVolume volume;
    uint32_t entry_index = 0;
    int32_t count = 0;
    int32_t result;

    if (visit == 0) return FLOPPY_BAD_FORMAT;
    result = read_volume(&volume);
    if (result != FLOPPY_OK) {
        floppy_stop();
        return result;
    }
    for (uint32_t sector = 0; sector < volume.root_sectors; sector++) {
        result = floppy_read_sector(volume.root_start + sector, sector_data);
        if (result != FLOPPY_OK) {
            floppy_stop();
            return result;
        }
        for (uint32_t offset = 0; offset < 512 && entry_index < volume.root_entries; offset += 32, entry_index++) {
            const uint8_t *entry = sector_data + offset;
            char name[13];
            uint32_t length = 0;
            uint32_t ext_length = 0;
            if (entry[0] == 0) {
                floppy_stop();
                return count;
            }
            if (entry[0] == 0xE5 || (entry[11] & 0x18) != 0) continue;
            for (uint32_t i = 0; i < 8 && entry[i] != ' '; i++) {
                uint8_t ch = entry[i];
                name[length++] = (char)(ch == 0x05 && i == 0 ? 0xE5 : ch);
            }
            while (ext_length < 3 && entry[8 + ext_length] != ' ') ext_length++;
            if (ext_length != 0) {
                name[length++] = '.';
                for (uint32_t i = 0; i < ext_length; i++) name[length++] = (char)entry[8 + i];
            }
            name[length] = '\0';
            if (!visit(name)) {
                floppy_stop();
                return count;
            }
            count++;
        }
    }
    floppy_stop();
    return count;
}
