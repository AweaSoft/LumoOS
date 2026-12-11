#ifndef LUMO_FLOPPY_H
#define LUMO_FLOPPY_H

#include <stdint.h>

#define FLOPPY_OK 0
#define FLOPPY_TIMEOUT (-10)
#define FLOPPY_IO_ERROR (-11)
#define FLOPPY_BAD_FORMAT (-12)
#define FLOPPY_NOT_FOUND (-13)
#define FLOPPY_BAD_NAME (-14)
#define FLOPPY_TOO_LARGE (-15)

void floppy_handle_irq(void);
int32_t floppy_read_sector(uint32_t lba, uint8_t *buffer);
void floppy_stop(void);

#endif
