#ifndef LUMO_INTERRUPTS_H
#define LUMO_INTERRUPTS_H

#include <stdint.h>

void interrupts_init(void);
void interrupts_enable(void);
void interrupts_unmask_devices(void);
void interrupts_unmask_e1000(uint8_t irq);

#endif
