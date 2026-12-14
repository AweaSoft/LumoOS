#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../apps/trash.h"
#include "../kernel/fs.h"
static int32_t failing_write(const char *path,const void *data,uint32_t len){(void)path;(void)data;(void)len;return FS_NO_SPACE;}
int main(void)
{
    struct LxeApi a={0};char out[256],data[16],meta[16],buf[16];uint32_t size,kind;
    a.fs_stat=fs_stat;a.fs_create=fs_create;a.fs_mkdir=fs_mkdir;a.fs_read=fs_read;a.fs_write=fs_write;a.fs_remove=fs_remove;a.fs_rmdir=fs_rmdir;a.fs_move=fs_move;
    fs_init();assert(fs_mkdir("/Trash")==0);assert(fs_create("/Trash/user.txt")==0);assert(fs_create("/precious")==0);
    assert(trash_move(&a,"/precious")==FS_EXISTS);assert(fs_stat("/precious",&size,&kind)==FS_OK);
    assert(fs_stat("/Trash/user.txt",&size,&kind)==FS_OK);assert(fs_remove("/Trash/user.txt")==0);assert(fs_rmdir("/Trash")==0);assert(fs_remove("/precious")==0);
    assert(fs_mkdir("/docs")==0);assert(fs_create("/docs/a.txt")==0);assert(fs_write("/docs/a.txt","content",7)==0);
    assert(fs_stat("/docs/a.txt",&size,&kind)==0 && size==7 && !kind);
    assert(trash_move(&a,"/docs/a.txt")==0);trash_paths(0,data,meta);
    assert(fs_stat("/docs/a.txt",&size,&kind)==FS_NOT_FOUND);
    assert(fs_stat(data,&size,&kind)==0 && size==7 && !kind);
    assert(trash_original(&a,data,out)==0 && !strcmp(out,"/docs/a.txt"));
    assert(fs_create("/docs/a.txt")==0);assert(trash_restore(&a,data)==FS_EXISTS);
    assert(fs_remove("/docs/a.txt")==0);assert(trash_restore(&a,data)==0);
    assert(fs_read("/docs/a.txt",buf,sizeof(buf))==7 && !memcmp(buf,"content",7));
    assert(fs_stat(meta,&size,&kind)==FS_NOT_FOUND);
    assert(trash_move(&a,"/docs")==0);assert(trash_original(&a,data,out)==0 && !strcmp(out,"/docs"));
    assert(trash_purge(&a,data)==FS_NOT_EMPTY);assert(trash_restore(&a,data)==0);
    assert(fs_read("/docs/a.txt",buf,sizeof(buf))==7);
    a.fs_write=failing_write;assert(trash_move(&a,"/docs/a.txt")==FS_NO_SPACE);
    assert(fs_read("/docs/a.txt",buf,sizeof(buf))==7);assert(fs_stat(meta,&size,&kind)==FS_NOT_FOUND);a.fs_write=fs_write;
    assert(trash_move(&a,"/docs/a.txt")==0);assert(trash_purge(&a,data)==0);
    assert(fs_stat(data,&size,&kind)==FS_NOT_FOUND && fs_stat(meta,&size,&kind)==FS_NOT_FOUND);
    assert(trash_move(&a,"/Trash")==FS_INVALID && trash_move(&a,"/Trash/test")==FS_INVALID);
    assert(trash_original(&a,"/Trash/D0000001",out)==FS_INVALID);
    fs_init();assert(fs_create("/important")==0);assert(fs_write("/important","safe",4)==0);
    assert(trash_prepare(&a)==0);
    for (int i=0; i<29; i++) {char f[20];snprintf(f,sizeof(f),"/fill%d",i);assert(fs_create(f)==0);}
    assert(trash_move(&a,"/important")==FS_TOO_MANY_FILES);
    assert(fs_read("/important",buf,sizeof(buf))==4 && !memcmp(buf,"safe",4));
    fs_init();assert(fs_create("/important")==0);assert(fs_write("/important","safe",4)==0);assert(trash_prepare(&a)==0);
    static unsigned char big[FS_POOL_SIZE];
    assert(fs_create("/huge")==0);assert(fs_write("/huge",big,FS_POOL_SIZE-4-TRASH_MAGIC_LENGTH)==0);
    assert(trash_move(&a,"/important")==FS_NO_SPACE);
    assert(fs_read("/important",buf,sizeof(buf))==4 && !memcmp(buf,"safe",4));
    puts("PASS trash move/restore, overwrite refusal, nonempty folder, rollback, capacity and purge");
}
