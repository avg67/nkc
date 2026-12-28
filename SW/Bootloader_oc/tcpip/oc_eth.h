/*
 * oc_eth.h - OpenCores ethmac driver with DMA (NKC Tang Nano 20K SoC)
 *
 * Registers/BDs: <sys/oc_ethmac.h>, instances OC_ETH, OC_ETH_BD[], OC_NC_WINDOW in <ndrcomp/target.h>.
 * The frame buffers are static (.bss, aligned 4) and used directly by the MAC (DMA):
 *   1 TX BD (BD0) whose buffer pointer is set per frame to one of two TX buffers
 *   (ETH_TXBUF_APP / ETH_TXBUF_STACK), OC_ETH_RXBD_NUM RX BDs (BD1..).
 * RX and TX buffers are inside the non-cacheable window (DMA writes do not invalidate the CPU cache).
 * Define OC_ETH_NO_NC_WINDOW for the SoC variant without cache.
 * The MAC interrupt is not connected -> polling.
 *
 * Zero copy (ETH_ZERO_COPY): the stack may use the RX buffer directly (eth_rd_ptr) and build a frame
 * in place in a TX buffer (eth_tx_buf_addr) or in any even-aligned RAM buffer (eth_tx_begin_ext).
 * TX buffers need not be in the non-cacheable window (the CPU cache is write-through).
 *
 * 68000: all word/long accesses must be at even addresses. The buffers are 4-byte aligned and
 * net.c reads/writes headers only at even frame offsets (payload with eth_rd_data/eth_wr_data).
 */
#ifndef _OC_ETH_H_
#define _OC_ETH_H_

#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <ndrcomp/target.h>   // OC_ETH, OC_ETH_BD, OC_NC_WINDOW, <sys/oc_ethmac.h>

#ifndef OC_ETH_RXBD_NUM
 #define OC_ETH_RXBD_NUM     4u
#endif
#define OC_ETH_TXBD_NUM      1u
#define OC_ETH_TXBUF_NUM     2u
#define OC_ETH_BUF_SIZE      1536u          // = max. frame length incl. FCS (PACKETLEN)
#define OC_ETH_TX_MAX        1514u          // max. TX frame without FCS (MTU 1500)

// duplex: full (default), half or auto (PHY advertises both, MAC follows the autonegotiation result)
#define OC_ETH_DUPLEX_AUTO   0
#define OC_ETH_DUPLEX_HALF   1
#define OC_ETH_DUPLEX_FULL   2
#ifndef OC_ETH_DUPLEX
 #define OC_ETH_DUPLEX       OC_ETH_DUPLEX_FULL
#endif
// MODER: PAD|CRCEN|IFG|TXEN|RXEN (+ FULLD for full duplex): half 0xA043 (= 8051 firmware), full 0xA443
#define OC_ETH_MODER_BASE    (OC_ETH_MODER_PAD | OC_ETH_MODER_CRCEN | OC_ETH_MODER_IFG | \
                              OC_ETH_MODER_TXEN | OC_ETH_MODER_RXEN)
#ifndef OC_ETH_MIIMODER_VAL  // MDC = 40 MHz / 32 = 1.25 MHz
 #define OC_ETH_MIIMODER_VAL 32u
#endif

typedef struct {
    uint32_t rx_frames;
    uint32_t rx_errors;     // RX BD error bits
    uint32_t rx_busy;       // INT_SOURCE.BUSY: frame lost, no empty RX BD
    uint32_t tx_frames;
    uint32_t tx_errors;     // TX BD error bits (retry limit, late collision, underrun, ...)
    uint32_t tx_timeouts;   // TX BD not ready in time
    uint32_t tx_len_errors; // written bytes != announced length
} oc_eth_stats_t;

#define ETH_ZERO_COPY        1

extern oc_eth_stats_t oc_eth_stats;
extern uint8_t* oc_eth_rx_ptr;   // read pointer into the current RX buffer
extern uint8_t* oc_eth_rx_end;   // end of the current RX frame (without CRC)
extern uint8_t* oc_eth_tx_ptr;   // write pointer into the current TX frame

uint8_t  eth_init(void);         // 0: OK, 1: PHY not accessible / unsupported link mode, 2: no MAC
void     eth_shutdown(void);     // stop MAC/DMA, reset NC window (call before the program ends!)
uint16_t eth_rx_poll(void);      // releases the previous RX frame, returns length of the next one without CRC (0: none)
bool     eth_tx_begin(uint8_t buf, uint16_t len);          // frame in TX buffer buf (false: rejected, do not write)
bool     eth_tx_begin_ext(uint8_t* frame, uint16_t len);   // frame in any (even) RAM buffer, no copy (false: rejected)
void     eth_tx_send(void);
bool     eth_tx_wait(void);                                // wait until the TX BD is free (false: timeout, TX restarted)
uint8_t* eth_tx_buf_addr(uint8_t buf);                     // start of TX buffer buf (no wait)
void     eth_print_stats(void);
void     eth_link_check(void);   // PHY link up/down (+ duplex for auto), called about twice a second by poll_net()

uint16_t oc_mdio_read(uint8_t phy, uint8_t reg);   // 0xFFFF on timeout
bool     oc_mdio_write(uint8_t phy, uint8_t reg, uint16_t val);

static inline uint16_t eth_rd_word(void)
{
    const uint16_t v = *(const uint16_t*)oc_eth_rx_ptr;
    oc_eth_rx_ptr += 2;
    return v;
}

static inline uint32_t eth_rd_long(void)
{
    const uint32_t v = *(const uint32_t*)oc_eth_rx_ptr;
    oc_eth_rx_ptr += 4;
    return v;
}

static inline uint8_t* eth_rd_ptr(void)        // current read position in the RX buffer
{
    return oc_eth_rx_ptr;
}

static inline void eth_rd_skip(const uint16_t len)
{
    oc_eth_rx_ptr += len;
}

static inline uint16_t eth_rd_avail(void)     // bytes left in the received frame
{
    return (oc_eth_rx_ptr < oc_eth_rx_end) ? (uint16_t)(oc_eth_rx_end - oc_eth_rx_ptr) : 0u;
}

static inline void eth_rd_data(uint8_t* const p, const uint16_t len)
{
    memcpy(p, oc_eth_rx_ptr, len);
    oc_eth_rx_ptr += len;
}

static inline void eth_wr_word(const uint16_t w)
{
    *(uint16_t*)oc_eth_tx_ptr = w;
    oc_eth_tx_ptr += 2;
}

static inline void eth_wr_long(const uint32_t l)
{
    *(uint32_t*)oc_eth_tx_ptr = l;
    oc_eth_tx_ptr += 4;
}

static inline void eth_wr_skip(const uint16_t len)   // data already in place
{
    oc_eth_tx_ptr += len;
}

static inline void eth_wr_data(const uint8_t* const p, const uint16_t len)
{
    memcpy(oc_eth_tx_ptr, p, len);
    oc_eth_tx_ptr += len;
}

#endif // _OC_ETH_H_
