#ifndef LUMO_E1000_H
#define LUMO_E1000_H

#include <stdint.h>

#define E1000_OK 0
#define E1000_NOT_FOUND (-1)
#define E1000_BAD_BAR (-2)
#define E1000_BAD_IRQ (-3)
#define E1000_RESET_TIMEOUT (-4)
#define E1000_BAD_MAC (-5)
#define E1000_NOT_READY (-6)
#define E1000_BAD_PACKET (-7)
#define E1000_TX_BUSY (-8)
#define E1000_BUFFER_SMALL (-9)
#define E1000_PCI_COMMAND (-10)

int32_t e1000_init(void);
int32_t e1000_status(void);
uint8_t e1000_irq_line(void);
void e1000_get_mac(uint8_t *destination);
int32_t e1000_send_packet(uint8_t *data, uint16_t length);
int32_t e1000_tx_complete(void);
int32_t e1000_receive_packet(uint8_t *buffer, uint16_t capacity);
void e1000_handle_irq(void);
uint32_t e1000_rx_count(void);
uint32_t e1000_rx_dropped(void);
uint32_t e1000_irq_count(void);
uint8_t e1000_link_up(void);

#endif
