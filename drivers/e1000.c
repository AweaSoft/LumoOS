#include <stdint.h>
#include "e1000.h"
#include "netrtl.h"
#include "pci.h"

#define RX_COUNT 32U
#define TX_COUNT 8U
#define QUEUE_COUNT 16U
#define BUFFER_SIZE 2048U
#define REG_CTRL 0x0000U
#define REG_STATUS 0x0008U
#define REG_EERD 0x0014U
#define REG_ICR 0x00C0U
#define REG_IMS 0x00D0U
#define REG_IMC 0x00D8U
#define REG_RCTL 0x0100U
#define REG_TCTL 0x0400U
#define REG_TIPG 0x0410U
#define REG_RDBAL 0x2800U
#define REG_RDBAH 0x2804U
#define REG_RDLEN 0x2808U
#define REG_RDH 0x2810U
#define REG_RDT 0x2818U
#define REG_RDTR 0x2820U
#define REG_RADV 0x282CU
#define REG_TDBAL 0x3800U
#define REG_TDBAH 0x3804U
#define REG_TDLEN 0x3808U
#define REG_TDH 0x3810U
#define REG_TDT 0x3818U
#define REG_MTA 0x5200U
#define REG_RAL 0x5400U
#define REG_RAH 0x5404U

struct RxDescriptor {
    uint64_t address;
    uint16_t length;
    uint16_t checksum;
    uint8_t status;
    uint8_t errors;
    uint16_t special;
} __attribute__((packed));

struct TxDescriptor {
    uint64_t address;
    uint16_t length;
    uint8_t checksum_offset;
    uint8_t command;
    uint8_t status;
    uint8_t checksum_start;
    uint16_t special;
} __attribute__((packed));

struct Packet {
    uint16_t length;
    uint8_t data[BUFFER_SIZE];
};

_Static_assert(sizeof(struct RxDescriptor) == 16, "RX descriptor size");
_Static_assert(sizeof(struct TxDescriptor) == 16, "TX descriptor size");

static volatile struct RxDescriptor rx_ring[RX_COUNT] __attribute__((aligned(128)));
static volatile struct TxDescriptor tx_ring[TX_COUNT] __attribute__((aligned(128)));
static volatile uint8_t rx_buffers[RX_COUNT][BUFFER_SIZE] __attribute__((aligned(16)));
static uint8_t tx_buffers[TX_COUNT][BUFFER_SIZE] __attribute__((aligned(16)));
static struct Packet queue[QUEUE_COUNT];
static volatile uint8_t queue_head;
static volatile uint8_t queue_tail;
static volatile uint32_t received;
static volatile uint32_t dropped;
static volatile uint32_t interrupts;
static volatile uint8_t ready;
static int32_t init_result = E1000_NOT_READY;
static volatile uint8_t *mmio;
static uint8_t irq_line;
static uint8_t mac[6];
static uint32_t rx_next;
static uint32_t tx_next;
static uint32_t tx_last;
static uint8_t tx_submitted;

static uint32_t read_reg(uint32_t offset)
{
    return *(volatile uint32_t *)(mmio + offset);
}

static void write_reg(uint32_t offset, uint32_t value)
{
    *(volatile uint32_t *)(mmio + offset) = value;
}

static uint8_t valid_mac(const uint8_t *value)
{
    uint8_t any = 0;
    uint8_t all = 0xFF;
    for (uint32_t i = 0; i < 6; i++) {
        any |= value[i];
        all &= value[i];
    }
    return any != 0 && all != 0xFF && (value[0] & 1U) == 0;
}

static uint8_t read_eeprom_word(uint8_t index, uint16_t *value)
{
    write_reg(REG_EERD, 1U | ((uint32_t)index << 8));
    for (uint32_t i = 0; i < 100000U; i++) {
        uint32_t result = read_reg(REG_EERD);
        if (result & 0x10U) {
            *value = (uint16_t)(result >> 16);
            return 1;
        }
    }
    return 0;
}

static uint8_t read_mac(void)
{
    uint8_t eeprom_ok = 1;
    for (uint32_t i = 0; i < 3; i++) {
        uint16_t word = 0;
        if (!read_eeprom_word((uint8_t)i, &word)) eeprom_ok = 0;
        mac[i * 2] = (uint8_t)word;
        mac[i * 2 + 1] = (uint8_t)(word >> 8);
    }
    if (eeprom_ok && valid_mac(mac)) return 1;
    uint32_t low = read_reg(REG_RAL);
    uint32_t high = read_reg(REG_RAH);
    for (uint32_t i = 0; i < 4; i++) mac[i] = (uint8_t)(low >> (i * 8));
    mac[4] = (uint8_t)high;
    mac[5] = (uint8_t)(high >> 8);
    return valid_mac(mac);
}

static void prepare_rings(void)
{
    for (uint32_t i = 0; i < RX_COUNT; i++) {
        rx_ring[i].address = (uint32_t)(uintptr_t)rx_buffers[i];
        rx_ring[i].length = 0;
        rx_ring[i].checksum = 0;
        rx_ring[i].status = 0;
        rx_ring[i].errors = 0;
        rx_ring[i].special = 0;
    }
    for (uint32_t i = 0; i < TX_COUNT; i++) {
        tx_ring[i].address = (uint32_t)(uintptr_t)tx_buffers[i];
        tx_ring[i].length = 0;
        tx_ring[i].checksum_offset = 0;
        tx_ring[i].command = 0;
        tx_ring[i].status = 1;
        tx_ring[i].checksum_start = 0;
        tx_ring[i].special = 0;
    }
    rx_next = 0;
    tx_next = 0;
    tx_submitted = 0;
    queue_head = 0;
    queue_tail = 0;
    received = 0;
    dropped = 0;
    interrupts = 0;
}

int32_t e1000_init(void)
{
    struct PciDevice device;
    uint32_t bar;
    uint32_t command;
    uint32_t control;
    uint32_t low;
    uint32_t high;
    uint8_t reset_done = 0;
    ready = 0;
    init_result = E1000_NOT_FOUND;
    if (pci_find(0x8086, 0x100E, &device) != 0) return init_result;
    bar = pci_read32(&device, 0x10);
    if ((bar & 1U) != 0 || (bar & 0xFFFFFFF0U) == 0 ||
        ((bar >> 1) & 3U) == 1U || ((bar >> 1) & 3U) == 3U) {
        init_result = E1000_BAD_BAR;
        return init_result;
    }
    if (((bar >> 1) & 3U) == 2U && pci_read32(&device, 0x14) != 0) {
        init_result = E1000_BAD_BAR;
        return init_result;
    }
    irq_line = (uint8_t)pci_read32(&device, 0x3C);
    if (irq_line != 10 && irq_line != 11) {
        init_result = E1000_BAD_IRQ;
        return init_result;
    }
    command = pci_read32(&device, 0x04) & 0xFFFFU;
    pci_write16(&device, 0x04, (uint16_t)((command | 0x0006U) & ~0x0400U));
    if ((pci_read32(&device, 0x04) & 0x0406U) != 0x0006U) {
        init_result = E1000_PCI_COMMAND;
        return init_result;
    }
    mmio = (volatile uint8_t *)(uintptr_t)(bar & 0xFFFFFFF0U);
    write_reg(REG_IMC, 0xFFFFFFFFU);
    control = read_reg(REG_CTRL);
    write_reg(REG_CTRL, control | 0x04000000U);
    for (uint32_t i = 0; i < 1000000U; i++) {
        if ((read_reg(REG_CTRL) & 0x04000000U) == 0) {
            reset_done = 1;
            break;
        }
    }
    if (!reset_done) {
        init_result = E1000_RESET_TIMEOUT;
        return init_result;
    }
    write_reg(REG_IMC, 0xFFFFFFFFU);
    (void)read_reg(REG_ICR);
    if (!read_mac()) {
        init_result = E1000_BAD_MAC;
        return init_result;
    }
    control = read_reg(REG_CTRL);
    control = (control | 0x60U) & ~(0x80000088U);
    write_reg(REG_CTRL, control);
    low = (uint32_t)mac[0] | ((uint32_t)mac[1] << 8) | ((uint32_t)mac[2] << 16) | ((uint32_t)mac[3] << 24);
    high = (uint32_t)mac[4] | ((uint32_t)mac[5] << 8) | 0x80000000U;
    write_reg(REG_RAL, low);
    write_reg(REG_RAH, high);
    for (uint32_t i = 0; i < 128; i++) write_reg(REG_MTA + i * 4, 0);
    prepare_rings();
    write_reg(REG_RDBAL, (uint32_t)(uintptr_t)rx_ring);
    write_reg(REG_RDBAH, 0);
    write_reg(REG_RDLEN, sizeof(rx_ring));
    write_reg(REG_RDH, 0);
    write_reg(REG_RDT, RX_COUNT - 1);
    write_reg(REG_RDTR, 0);
    write_reg(REG_RADV, 0);
    write_reg(REG_TDBAL, (uint32_t)(uintptr_t)tx_ring);
    write_reg(REG_TDBAH, 0);
    write_reg(REG_TDLEN, sizeof(tx_ring));
    write_reg(REG_TDH, 0);
    write_reg(REG_TDT, 0);
    write_reg(REG_TIPG, 10U | (8U << 10) | (6U << 20));
    write_reg(REG_TCTL, 0x02U | 0x08U | (0x10U << 4) | (0x40U << 12));
    write_reg(REG_RCTL, 0x02U | 0x8000U | 0x04000000U);
    (void)read_reg(REG_ICR);
    init_result = E1000_OK;
    ready = 1;
    write_reg(REG_IMS, 0xD4U);
    return init_result;
}

int32_t e1000_status(void)
{
    if (netrtl) return E1000_OK;
    return init_result;
}

uint8_t e1000_irq_line(void)
{
    return irq_line;
}

void e1000_get_mac(uint8_t *destination)
{
    if (netrtl) { netrtl->mac(destination); return; }
    if (destination == 0) return;
    for (uint32_t i = 0; i < 6; i++) destination[i] = mac[i];
}

int32_t e1000_send_packet(uint8_t *data, uint16_t length)
{
    if (netrtl) return netrtl->send(data,length);
    uint32_t index;
    if (!ready) return E1000_NOT_READY;
    if (data == 0 || length < 14 || length > 1514) return E1000_BAD_PACKET;
    index = tx_next;
    if ((tx_ring[index].status & 1U) == 0) return E1000_TX_BUSY;
    for (uint32_t i = 0; i < length; i++) tx_buffers[index][i] = data[i];
    tx_ring[index].length = length;
    tx_ring[index].command = 0x0BU;
    tx_ring[index].status = 0;
    __asm__ volatile ("" : : : "memory");
    tx_last = index;
    tx_submitted = 1;
    tx_next = (index + 1) % TX_COUNT;
    write_reg(REG_TDT, tx_next);
    return E1000_OK;
}

int32_t e1000_tx_complete(void)
{
    if (netrtl) return netrtl->complete();
    if (!ready || !tx_submitted) return 0;
    return (tx_ring[tx_last].status & 1U) != 0;
}

void e1000_handle_irq(void)
{
    uint32_t cause;
    if (!ready) return;
    cause = read_reg(REG_ICR);
    if (cause == 0) return;
    interrupts++;
    while (rx_ring[rx_next].status & 1U) {
        uint8_t status = rx_ring[rx_next].status;
        uint16_t length = rx_ring[rx_next].length;
        uint8_t next = (uint8_t)((queue_head + 1U) % QUEUE_COUNT);
        if ((status & 2U) && rx_ring[rx_next].errors == 0 && length >= 14 && length <= BUFFER_SIZE) {
            received++;
            if (next != queue_tail) {
                queue[queue_head].length = length;
                for (uint32_t i = 0; i < length; i++) queue[queue_head].data[i] = rx_buffers[rx_next][i];
                __asm__ volatile ("" : : : "memory");
                queue_head = next;
            } else dropped++;
        } else dropped++;
        rx_ring[rx_next].status = 0;
        __asm__ volatile ("" : : : "memory");
        write_reg(REG_RDT, rx_next);
        rx_next = (rx_next + 1U) % RX_COUNT;
    }
}

int32_t e1000_receive_packet(uint8_t *buffer, uint16_t capacity)
{
    if (netrtl) return netrtl->receive(buffer,capacity);
    uint32_t flags;
    int32_t length = 0;
    if (!ready) return E1000_NOT_READY;
    if (buffer == 0) return E1000_BAD_PACKET;
    __asm__ volatile ("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    if (queue_tail != queue_head) {
        length = queue[queue_tail].length;
        if ((uint32_t)length > capacity) length = E1000_BUFFER_SMALL;
        else {
            for (int32_t i = 0; i < length; i++) buffer[i] = queue[queue_tail].data[i];
            queue_tail = (uint8_t)((queue_tail + 1U) % QUEUE_COUNT);
        }
    }
    if (flags & 0x200U) __asm__ volatile ("sti" : : : "memory");
    return length;
}

uint32_t e1000_rx_count(void)
{
    if (netrtl) return netrtl->rx_count();
    return received;
}

uint32_t e1000_rx_dropped(void)
{
    if (netrtl) return netrtl->rx_dropped();
    return dropped;
}

uint32_t e1000_irq_count(void)
{
    return interrupts;
}

uint8_t e1000_link_up(void)
{
    if (netrtl) return netrtl->link();
    return ready && (read_reg(REG_STATUS) & 2U) != 0;
}
