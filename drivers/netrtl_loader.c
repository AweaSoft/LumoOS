#include <stdint.h>
#include "netrtl.h"
#include "../kernel/fs.h"
/* Isolated from the 256-sector kernel: static module in reserved RAM. */
const struct RtlApi *netrtl;
int32_t netrtl_load(void)
{
    uint8_t *memory=(uint8_t *)0x01700000U;
    static const uint8_t magic[8]={'L','U','M','O','R','T','L','1'};
    uint32_t size=0, kind=0;
    int32_t got;
    const struct RtlApi *(*entry)(void)=(const struct RtlApi *(*)(void))0x01700010U;
    netrtl=0;
    if (fs_stat("/Programs/netrtl.mod",&size,&kind)!=0 || kind || size<16U || size>65536U) return -1;
    got=fs_read("/Programs/netrtl.mod",memory,size);
    if (got<0 || (uint32_t)got!=size) return -1;
    for (uint32_t i=0;i<8;i++) if(memory[i]!=magic[i]) return -1;
    const struct RtlApi *api=entry();
    if (!api || api->init()!=0) return -1;
    netrtl=api;
    return 0;
}
