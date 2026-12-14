#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/fs.h"

int main(void)
{
    const Directory *d;
    char b[32];
    fs_init();
    assert(fs_mkdir("/Apps") == FS_OK);
    assert(fs_mkdir("/Apps/Sub") == FS_OK);
    assert(fs_mkdir("/Apps") == FS_EXISTS);
    assert(fs_create("/Apps/Sub/note.txt") == FS_OK);
    assert(fs_create("note.txt") == FS_OK);
    assert(fs_write("/Apps/Sub/note.txt", "nested", 6) == FS_OK);
    assert(fs_write("note.txt", "root", 4) == FS_OK);
    assert(fs_read("/Apps/Sub/note.txt", b, sizeof(b)) == 6 && !memcmp(b, "nested", 6));
    assert(fs_read("note.txt", b, sizeof(b)) == 4 && !memcmp(b, "root", 4));
    assert(fs_read("Apps/Sub/note.txt", b, sizeof(b)) == 6);
    d = fs_list("/"); assert(d && d->file_count == 2 && d->files[0].is_directory);
    d = fs_list("/Apps"); assert(d && d->file_count == 1 && d->files[0].is_directory);
    d = fs_list("/Apps/Sub"); assert(d && d->file_count == 1 && !d->files[0].is_directory);
    assert(!fs_list("/Apps/Sub/note.txt"));
    assert(fs_create("/missing/x") == FS_NOT_FOUND);
    assert(fs_create("/note.txt/x") == FS_NOT_DIR);
    assert(fs_create("/Apps//x") == FS_INVALID);
    assert(fs_create("/Apps/../x") == FS_INVALID);
    assert(fs_create("/Apps/./x") == FS_INVALID);
    assert(fs_create("/Apps/") == FS_INVALID);
    assert(fs_create("/Apps/Sub/a b") == FS_INVALID);
    assert(fs_write("/Apps", "x", 1) == FS_IS_DIR);
    assert(fs_remove("/Apps") == FS_IS_DIR);
    assert(fs_remove("/Apps/Sub/note.txt") == FS_OK);
    assert(fs_read("note.txt", b, sizeof(b)) == 4 && !memcmp(b, "root", 4));
    assert(fs_create("/Apps/Sub/reused") == FS_OK);
    assert(fs_write("/Apps/Sub/reused", "hello", 5) == FS_OK);
    assert(fs_write("note.txt", "xy", 2) == FS_OK);
    assert(fs_read("/Apps/Sub/reused", b, sizeof(b)) == 5 && !memcmp(b, "hello", 5));
    fs_init();
    {
        char long_path[258];
        uint32_t n = 0;
        for (uint32_t level = 0; level < 7; level++) {
            long_path[n++] = '/';
            for (uint32_t j = 0; j < 31; j++) long_path[n++] = (char)('a' + level);
            long_path[n] = 0;
            assert(fs_mkdir(long_path) == FS_OK);
        }
        long_path[n++] = '/';
        while (n < 255) long_path[n++] = 'x';
        long_path[n] = 0;
        assert(fs_create(long_path) == FS_OK);
        long_path[n++] = 'x'; long_path[n] = 0;
        assert(fs_create(long_path) == FS_INVALID);
    }
    fs_init();
    for (int i = 0; i < FS_MAX_FILES; i++) {
        char n[8] = "f00";
        n[1] = (char)('0' + i / 10); n[2] = (char)('0' + i % 10);
        assert(fs_create(n) == FS_OK);
    }
    assert(fs_mkdir("overflow") == FS_TOO_MANY_FILES);
    assert(fs_remove("f00") == FS_OK && fs_mkdir("now") == FS_OK);
    puts("PASS hierarchy, listing, path validation, collisions, compaction and entry limit");
}
