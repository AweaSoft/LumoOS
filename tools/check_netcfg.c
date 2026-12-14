#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../apps/netcfg.c"
#include "../kernel/fs.h"
#include "../kernel/snapshot.h"
static uint8_t snapshot[FS_SNAPSHOT_SIZE];
int main(void)
{
    struct LxeApi a={0};struct NetConfig config={0x0a000210,0xffffff00,0x0a000202,0x0a000203},out;uint32_t ip;char str[16];
    a.fs_read=fs_read;a.fs_create=fs_create;a.fs_write=fs_write;a.fs_remove=fs_remove;
    a.net_config_get=net_config_get;a.net_config_set=net_config_set;a.net_config_validate=net_config_validate;api=&a;
    assert(parse_ip("192.168.1.10",&ip)&&ip==0xc0a8010a);format_ip(ip,str);assert(!strcmp(str,"192.168.1.10"));
    assert(!parse_ip("192.168.1.256",&ip)&&!parse_ip("1.2.3",&ip)&&!parse_ip("1.2.3.4.5",&ip)&&!parse_ip("1..3.4",&ip));
    assert(net_config_validate(&config)==0);out=config;out.mask=0xff00ff00;assert(net_config_validate(&out)==NET_INVALID);
    out=config;out.gateway=0x0b000202;assert(net_config_validate(&out)==NET_INVALID);
    out=config;out.ip=0x0a0002ff;assert(net_config_validate(&out)==NET_INVALID);
    out=config;out.dns=0x0a0002ff;assert(net_config_validate(&out)==NET_INVALID);
    fs_init();assert(fs_mkdir("/System")==0);assert(persist(&config));assert(net_config_set(&config)==0);
    assert(fs_snapshot_export(snapshot,sizeof(snapshot))==0);fs_init();assert(fs_snapshot_import(snapshot,sizeof(snapshot))==0);
    out=(struct NetConfig){0x0a00020f,0xffffff00,0x0a000202,0x0a000203};assert(net_config_set(&out)==0);net_config_load();assert(net_config_get(&out)==0 && !memcmp(&out,&config,sizeof(out)));
    assert(fs_write(CONFIG_PATH,"USER FILE",9)==0);assert(!persist(&config));char b[10]={0};assert(fs_read(CONFIG_PATH,b,10)==9 && !strcmp(b,"USER FILE"));
    puts("PASS IPv4 parsing, subnet validation, apply, snapshot reload and existing-file safety");
}
