#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../apps/libo.c"
#include "../kernel/fs.h"
#include "../kernel/snapshot.h"
static uint8_t snapshot[FS_SNAPSHOT_SIZE];
int main(void)
{
    struct LxeApi mock={0};
    mock.fs_read=fs_read;mock.fs_create=fs_create;mock.fs_write=fs_write;mock.fs_remove=fs_remove;api=&mock;
    fs_init();store_init();assert(store_writable && !store_exists && !store.histories);
    for (int i=0;i<8;i++){snprintf(address,sizeof(address),"http://site%d/",i);record_page();}
    assert(store.histories==6 && !strcmp(store.history[0],"http://site7/") && !strcmp(store.history[5],"http://site2/"));
    copy_text(address,sizeof(address),"http://site4/");record_page();assert(store.histories==6 && !strcmp(store.history[0],"http://site4/") && !strcmp(store.history[1],"http://site7/"));
    toggle_bookmark();assert(store.bookmarks==1 && !strcmp(store.bookmark[0],"http://site4/"));
    assert(fs_snapshot_export(snapshot,sizeof(snapshot))==0);fs_init();assert(fs_snapshot_import(snapshot,sizeof(snapshot))==0);
    store_init();assert(store_writable && store.histories==6 && store.bookmarks==1 && !strcmp(store.bookmark[0],"http://site4/"));
    toggle_bookmark();assert(store.bookmarks==0);store_init();assert(store.bookmarks==0);
    assert(fs_write(LIBO_STORE_PATH,"USER DATA",9)==0);store_init();assert(!store_writable && !store.histories && !store.bookmarks);
    copy_text(address,sizeof(address),"http://protected/");record_page();assert(!store_writable);
    {char b[10]={0};assert(fs_read(LIBO_STORE_PATH,b,10)==9 && !strcmp(b,"USER DATA"));}
    assert(fs_write(LIBO_STORE_PATH,&store,sizeof(store)-1)==0);store_init();assert(!store_writable && !store.histories);
    puts("PASS Libo history MRU, bookmark toggle, snapshot/reload and unrelated/corrupt data safety");
}
