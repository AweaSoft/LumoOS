#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../kernel/fs.h"
#include "../kernel/snapshot.h"

static unsigned char image[FS_SNAPSHOT_SIZE];
static unsigned char fill[FS_POOL_SIZE];

int main(void)
{
    char out[32];
    fs_init();
    assert(fs_mkdir("/a") == 0 && fs_mkdir("/a/child") == 0 && fs_mkdir("/b") == 0);
    assert(fs_create("/a/child/x.txt") == 0 && fs_write("/a/child/x.txt", "hello", 5) == 0);
    assert(fs_rmdir("/a") == FS_NOT_EMPTY && fs_rmdir("/a/child/x.txt") == FS_NOT_DIR);
    assert(fs_move("/a", "/a/child/a") == FS_BAD_MOVE);
    assert(fs_move("/a", "/b") == FS_EXISTS);
    assert(fs_move("/a/child", "/b/child") == 0);
    assert(fs_read("/b/child/x.txt", out, sizeof(out)) == 5 && !memcmp(out,"hello",5));
    assert(fs_read("/a/child/x.txt", out, sizeof(out)) == FS_NOT_FOUND);
    assert(fs_move("/b/child/x.txt", "/b/child/renamed.txt") == 0);
    assert(fs_copy("/b/child/renamed.txt", "/a/copy.txt") == 0);
    assert(fs_copy("/b/child", "/a/child") == FS_IS_DIR);
    assert(fs_copy("/b/child/renamed.txt", "/a/copy.txt") == FS_EXISTS);
    assert(fs_remove("/b/child/renamed.txt") == 0);
    assert(fs_read("/a/copy.txt", out, sizeof(out)) == 5 && !memcmp(out,"hello",5));
    assert(fs_rmdir("/b/child") == 0);
    assert(fs_snapshot_export(image, sizeof(image)) == 0);
    fs_init();
    assert(fs_snapshot_import(image, sizeof(image)) == 0);
    assert(fs_read("/a/copy.txt", out, sizeof(out)) == 5 && !memcmp(out,"hello",5));
    fs_init();
    assert(fs_create("huge") == 0 && fs_write("huge", fill, sizeof(fill)) == 0);
    assert(fs_copy("huge", "other") == FS_NO_SPACE);
    assert(fs_read("huge", out, sizeof(out)) == (int)sizeof(out));
    fs_init();
    {
        char path[257], parent[257], target[257];
        unsigned n = 0;
        for (unsigned i = 0; i < 7; i++) {
            path[n++] = '/';
            for (unsigned j = 0; j < 31; j++) path[n++] = (char)('a' + i);
            path[n] = 0;
            assert(fs_mkdir(path) == 0);
            if (i == 5) strcpy(parent,path);
        }
        path[n++] = '/';
        while (n < 255) path[n++] = 'z';
        path[n] = 0;
        assert(fs_create(path) == 0);
        strcpy(target,parent);strcat(target,"/ggggggggggggggggggggggggggggggg2");
        assert(fs_move("/aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa/bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb/ccccccccccccccccccccccccccccccc/ddddddddddddddddddddddddddddddd/eeeeeeeeeeeeeeeeeeeeeeeeeeeeeee/fffffffffffffffffffffffffffffff/ggggggggggggggggggggggggggggggg",target)==FS_INVALID);
        assert(fs_read(path,out,sizeof(out))==0);
        assert(fs_snapshot_export(image,sizeof(image))==0);
        fs_init();assert(fs_snapshot_import(image,sizeof(image))==0);
    }
    puts("PASS empty-directory delete, rename, file copy, folder move, limits and snapshots");
}
