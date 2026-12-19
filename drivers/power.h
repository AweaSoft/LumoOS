#ifndef LUMO_POWER_H
#define LUMO_POWER_H
#include <stdint.h>
/* Returns failure rather than halting if unsupported. Data in RAM is not saved. */
int32_t power_shutdown(void);
int32_t power_reboot(void);
#endif
