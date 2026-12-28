/*
 * oc_eth.c - OpenCores ethmac driver with DMA for the NKC Tang Nano 20K SoC
 *
 * Author: Andreas Voggeneder
 * Date:   2026/12/23
 *
 * See oc_eth.h / eth_drv.h for the interface.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "eth_drv.h"
#include "net.h"            // my_mac
#include "nkc/nkc.h"        // _clock()

#define BD_TX               (&OC_ETH_BD[0])
#define BD_RX(i)            (&OC_ETH_BD[OC_ETH_TXBD_NUM + (i)])
#define TX_BD_CTRL          (OC_ETH_TX_BD_PAD | OC_ETH_TX_BD_CRC | OC_ETH_TX_BD_IRQ | OC_ETH_TX_BD_WRAP)
#define RX_BD_CTRL(i)       (OC_ETH_RX_BD_EMPTY | OC_ETH_RX_BD_IRQ | \
                             (((i) == (OC_ETH_RXBD_NUM - 1u)) ? OC_ETH_RX_BD_WRAP : 0u))
#define TX_TIMEOUT_MS       100u
#define MDIO_TIMEOUT_MS     10u
#define PHY_RESET_MS        500u
#define LINK_TIMEOUT_MS     5000u
#define QUIESCE_MS          10u     // > max. frame time at 10 Mbit (1.2 ms) + RX FIFO drain

// compiler barrier: DMA buffer accesses must not be moved across BD accesses
#define DMA_BARRIER()       asm volatile("" ::: "memory")

/* all DMA buffers in one block -> one non-cacheable window */
typedef struct {
    uint8_t rx[OC_ETH_RXBD_NUM][OC_ETH_BUF_SIZE];
    uint8_t tx[OC_ETH_TXBUF_NUM][OC_ETH_BUF_SIZE];
} oc_eth_mem_t;

static oc_eth_mem_t oc_eth_mem __attribute__((aligned(4)));

oc_eth_stats_t oc_eth_stats;
uint8_t* oc_eth_rx_ptr;
uint8_t* oc_eth_rx_end;
uint8_t* oc_eth_tx_ptr;

static uint8_t  rx_idx;          // next RX BD to check (MAC fills the RX BDs in ring order)
static bool     rx_pending;      // RX BD rx_idx is in use by the stack (released in the next eth_rx_poll)
static uint8_t* tx_frame;        // frame announced with eth_tx_begin / eth_tx_begin_ext
static uint16_t tx_len;
static uint16_t tx_done_status;
static bool     initialized;
static uint8_t  phy_addr = 0xFFu;
static uint32_t moder_val = OC_ETH_MODER_BASE;   // MODER when RX/TX are enabled
static bool     mac_enabled;     // RX/TX enabled (MODER = moder_val)
static bool     link_up;

/* ---------------------------------------------------------------------------------------------- */

static inline clock_t now(void)
{
    return _clock(NULL);
}

static inline bool elapsed(const clock_t start, const uint16_t ms)
{
    return (uint32_t)(now() - start) >= (((uint32_t)ms * CLOCKS_PER_SEC) / 1000u + 1u);
}

#if (ETH_LOG_LEVEL >= 3)
static void hexdump(const char* const title, const uint8_t* p, uint16_t len)
{
    if (len > 64u) {
        len = 64u;
    }
    eth_log_printf("%s", title);
    for (uint16_t i = 0u; i < len; i++) {
        if (!(i & 15u)) {
            eth_log_printf("\r\n  %04X:", i);
        }
        eth_log_printf(" %02X", p[i]);
    }
    eth_log_printf("\r\n");
}
#else
 #define hexdump(...) do { } while (0)
#endif

/* -------------------------------------------- MDIO / PHY ------------------------------------- */

static bool mdio_wait(void)
{
    const clock_t start = now();
    uint32_t loops = 0u;
    while (OC_ETH.miistatus & OC_ETH_MIISTATUS_BUSY) {
        if (elapsed(start, MDIO_TIMEOUT_MS) || (++loops > 200000uL)) {
            ETH_ERROR("ETH: MDIO timeout\r\n");
            return false;
        }
    }
    return true;
}

uint16_t oc_mdio_read(const uint8_t phy, const uint8_t reg)
{
    if (!mdio_wait()) {
        return 0xFFFFu;
    }
    OC_ETH.miiaddress = OC_ETH_MIIADDR(phy, reg);
    OC_ETH.miicommand = OC_ETH_MIICOMMAND_RSTAT;
    if (!mdio_wait()) {
        return 0xFFFFu;
    }
    return (uint16_t)OC_ETH.miirx_data;
}

bool oc_mdio_write(const uint8_t phy, const uint8_t reg, const uint16_t val)
{
    if (!mdio_wait()) {
        return false;
    }
    OC_ETH.miiaddress = OC_ETH_MIIADDR(phy, reg);
    OC_ETH.miitx_data = val;
    OC_ETH.miicommand = OC_ETH_MIICOMMAND_WCTRLDATA;
    return mdio_wait();
}

#if (OC_ETH_DUPLEX == OC_ETH_DUPLEX_HALF)
 #define PHY_ANAR   0x0081u     // 100BASE-TX half duplex, 802.3
 #define DUPLEX_TXT "half"
#elif (OC_ETH_DUPLEX == OC_ETH_DUPLEX_FULL)
 #define PHY_ANAR   0x0101u     // 100BASE-TX full duplex, 802.3
 #define DUPLEX_TXT "full"
#else
 #define PHY_ANAR   0x0181u     // 100BASE-TX full + half duplex, 802.3
 #define DUPLEX_TXT "auto"
#endif

static void mac_set_duplex(const bool full)
{
    moder_val = OC_ETH_MODER_BASE | (full ? OC_ETH_MODER_FULLD : 0u);
    if (mac_enabled) {
        (void)eth_tx_wait();                                     // no frame in transmission
    }
    OC_ETH.ipgt = full ? OC_ETH_IPGT_FD : OC_ETH_IPGT_HD;
    if (mac_enabled) {
        OC_ETH.moder = moder_val;
        ETH_LOG(1, "ETH: MAC %s duplex (MODER %08lX)\r\n", full ? "full" : "half", moder_val);
    }
}

/* resolved link mode (LAN8720 register 31): 100 Mbit only (RMII); duplex for auto, check for fixed duplex */
static bool link_apply(const uint16_t sts)
{
    const uint16_t spd  = (sts >> 2) & 7u;                       // 1: 10HD 5: 10FD 2: 100HD 6: 100FD
    const bool     full = (spd & 4u) != 0u;
    ETH_LOG(1, "ETH: link %s %s\r\n", (spd & 2u) ? "100M" : "10M", full ? "FD" : "HD");
    if ((sts == 0xFFFFu) || !(spd & 2u)) {
        ETH_ERROR("ETH: unsupported link mode (RMII requires 100 Mbit)\r\n");
        return false;
    }
#if (OC_ETH_DUPLEX == OC_ETH_DUPLEX_AUTO)
    mac_set_duplex(full);
#else
    if (full != (OC_ETH_DUPLEX == OC_ETH_DUPLEX_FULL)) {
        ETH_ERROR("ETH: link is %s duplex, but MAC is configured for " DUPLEX_TXT " duplex\r\n",
                  full ? "full" : "half");
        return false;
    }
#endif
    return true;
}

/* LAN8720: find PHY, advertise 100 Mbit (RMII is fixed to 100 Mbit) with the duplex mode of OC_ETH_DUPLEX,
 * restart autonegotiation, wait for link. Returns false if the PHY is not accessible or the link mode does
 * not fit. No link (cable) is only reported; eth_link_check() follows the link later. */
static bool phy_init(void)
{
    for (uint8_t a = 0u; a < 32u; a++) {
        const uint16_t id1 = oc_mdio_read(a, 2u);
        if ((id1 != 0xFFFFu) && (id1 != 0x0000u)) {
            phy_addr = a;
            ETH_LOG(1, "ETH: PHY @%u ID %04X:%04X, duplex " DUPLEX_TXT "\r\n", a, id1, oc_mdio_read(a, 3u));
            break;
        }
    }
    if (phy_addr == 0xFFu) {
        ETH_ERROR("ETH: no PHY found on MDIO\r\n");
        return false;
    }

    if (!oc_mdio_write(phy_addr, 0u, 0x8000u)) {                 // soft reset
        ETH_ERROR("ETH: failed to start PHY reset (MDIO)\r\n");
        return false;
    }
    clock_t start = now();
    uint16_t bmcr;
    while ((bmcr = oc_mdio_read(phy_addr, 0u)) & 0x8000u) {      // also 0xFFFF on MDIO error
        if (elapsed(start, PHY_RESET_MS)) {
            ETH_ERROR("ETH: PHY reset timed out (BMCR %04X)\r\n", bmcr);
            return false;
        }
    }
    if (!oc_mdio_write(phy_addr, 4u, PHY_ANAR) ||                // ANAR
        !oc_mdio_write(phy_addr, 0u, 0x1200u)) {                 // BMCR: AN enable + restart
        ETH_ERROR("ETH: failed to configure PHY autonegotiation (MDIO)\r\n");
        return false;
    }
    const uint16_t anar = oc_mdio_read(phy_addr, 4u);
    if ((anar & 0x01E0u) != (PHY_ANAR & 0x01E0u)) {
        ETH_ERROR("ETH: PHY did not accept autonegotiation settings (ANAR %04X)\r\n", anar);
        return false;
    }

    ETH_LOG(1, "ETH: wait for link");
    start = now();
    clock_t dot = start;
    uint16_t bmsr = 0u;
    do {
        bmsr = oc_mdio_read(phy_addr, 1u);
        if ((bmsr != 0xFFFFu) && (bmsr & 0x0024u) == 0x0024u) {  // link up + AN complete
            break;
        }
        if (elapsed(dot, 500u)) {
            dot = now();
            ETH_LOG(1, ".");
        }
    } while (!elapsed(start, LINK_TIMEOUT_MS));
    ETH_LOG(1, "\r\n");

    if (bmsr == 0xFFFFu) {
        ETH_ERROR("ETH: MDIO read failed while waiting for link\r\n");
        return false;
    }
    link_up = ((bmsr & 0x0024u) == 0x0024u);
    if (!link_up) {
        ETH_ERROR("ETH: warning: no link detected (BMSR %04X); starting MAC with " DUPLEX_TXT " duplex\r\n",
                  bmsr);
        return true;
    }
    return link_apply(oc_mdio_read(phy_addr, 31u));
}

void eth_link_check(void)
{
    static bool mdio_error_reported;
    if (!mac_enabled || (phy_addr == 0xFFu)) {
        return;
    }
    (void)oc_mdio_read(phy_addr, 1u);                            // link status bit is latched low
    const uint16_t bmsr = oc_mdio_read(phy_addr, 1u);
    if (bmsr == 0xFFFFu) {
        if (!mdio_error_reported) {
            ETH_ERROR("ETH: MDIO read failed during link monitoring\r\n");
            mdio_error_reported = true;
        }
        return;
    }
    mdio_error_reported = false;
    const bool up = ((bmsr & 0x0024u) == 0x0024u);
    if (up == link_up) {
        return;
    }
    link_up = up;
    if (!up) {
        ETH_ERROR("ETH: warning: link down\r\n");
        return;
    }
    if (!link_apply(oc_mdio_read(phy_addr, 31u))) {
        ETH_ERROR("ETH: link mode mismatch; frames may be lost\r\n");
    }
}

/* -------------------------------------------- MAC -------------------------------------------- */

/* Is the OpenCores MAC present? Write/read test with the hash registers (only used with MODER.IAM,
 * reset value 0). Crossed patterns, so a data bus that keeps the last written value does not pass.
 * Without the MAC (FPGA without Ethernet) the address is not decoded: the access ends immediately,
 * writes are ignored - no hang, no memory affected. */
static bool mac_present(void)
{
    static const uint32_t p0 = 0x5AA5C33CuL;
    static const uint32_t p1 = 0xA55A3CC3uL;
    OC_ETH.hash0 = p0;
    OC_ETH.hash1 = p1;
    const uint32_t r0 = OC_ETH.hash0;
    const uint32_t r1 = OC_ETH.hash1;
    OC_ETH.hash0 = p1;
    OC_ETH.hash1 = p0;
    const uint32_t r2 = OC_ETH.hash0;
    const uint32_t r3 = OC_ETH.hash1;
    OC_ETH.hash0 = 0u;
    OC_ETH.hash1 = 0u;
    const bool ok = (r0 == p0) && (r1 == p1) && (r2 == p1) && (r3 == p0);
    if (!ok) {
        ETH_ERROR("ETH: MAC register test failed (%08lX %08lX %08lX %08lX)\r\n", r0, r1, r2, r3);
    }
    return ok;
}

/* Stop all DMA of the MAC. MODER.RST has no function in this ethmac, so: let a running transmission
 * finish, disable RX/TX, take all BDs away from the MAC (status 0: no TX READY, no RX EMPTY) and wait
 * until a frame in reception and the RX FIFO have been written to memory. Afterwards the MAC does not
 * write to RAM anymore. Also used at init: a previous (aborted) program may have left the MAC running. */
static void mac_quiesce(void)
{
    clock_t start = now();
    uint32_t loops = 0u;
    while ((OC_ETH.moder & OC_ETH_MODER_TXEN) && (BD_TX->status & OC_ETH_TX_BD_READY) &&
           !elapsed(start, TX_TIMEOUT_MS) && (++loops < 500000uL)) {
    }
    OC_ETH.moder = 0u;                                           // RX/TX disabled
    mac_enabled  = false;
    for (uint8_t i = 0u; i < OC_ETH_BD_TOTAL; i++) {
        OC_ETH_BD[i].status = 0u;
    }
    start = now();
    loops = 0u;
    while (!elapsed(start, QUIESCE_MS) && (++loops < 200000uL)) {
    }
    OC_ETH.int_source = OC_ETH_INT_ALL;
}

uint8_t eth_init(void)
{
    memset(&oc_eth_stats, 0, sizeof(oc_eth_stats));

    // always reported (also with ETH_LOG_LEVEL 0)
    if (!mac_present()) {
        iprintf("Error: no OpenCores Ethernet MAC at %08lX (FPGA without Ethernet?)\r\n", (uint32_t)OC_ETH_BASE);
        return 2u;
    }

    mac_quiesce();                                               // RX/TX disabled during setup

#ifndef OC_ETH_NO_NC_WINDOW
    OC_NC_WINDOW.start = (uint32_t)&oc_eth_mem;
    OC_NC_WINDOW.end   = (uint32_t)&oc_eth_mem + sizeof(oc_eth_mem);
    ETH_LOG(1, "ETH: buffers %08lX..%08lX (NC window %08lX..%08lX)\r\n",
            (uint32_t)&oc_eth_mem, (uint32_t)&oc_eth_mem + sizeof(oc_eth_mem),
            OC_NC_WINDOW.start, OC_NC_WINDOW.end);
#else
    ETH_LOG(1, "ETH: buffers %08lX..%08lX (no NC window)\r\n",
            (uint32_t)&oc_eth_mem, (uint32_t)&oc_eth_mem + sizeof(oc_eth_mem));
#endif

    OC_ETH.int_mask   = 0u;                                      // polling
    OC_ETH.int_source = OC_ETH_INT_ALL;
    OC_ETH.tx_bd_num  = OC_ETH_TXBD_NUM;
    OC_ETH.packetlen  = OC_ETH_PACKETLEN_DEF;
    mac_enabled       = false;
    mac_set_duplex(OC_ETH_DUPLEX != OC_ETH_DUPLEX_HALF);         // IPGT; auto starts with full duplex
    OC_ETH.ipgr1      = OC_ETH_IPGR1_DEF;
    OC_ETH.ipgr2      = OC_ETH_IPGR2_DEF;
    OC_ETH.collconf   = OC_ETH_COLLCONF_DEF;
    OC_ETH.ctrlmoder  = 0u;
    OC_ETH.miimoder   = OC_ETH_MIIMODER_VAL;

    // MAC address: ADDR0 = bytes 2..5, ADDR1 = bytes 0..1
    OC_ETH.mac_addr0 = ((uint32_t)my_mac[2] << 24) | ((uint32_t)my_mac[3] << 16) |
                       ((uint32_t)my_mac[4] << 8)  |  (uint32_t)my_mac[5];
    OC_ETH.mac_addr1 = ((uint32_t)my_mac[0] << 8)  |  (uint32_t)my_mac[1];

    // TX BD0: buffer pointer is set per frame
    BD_TX->addr   = (uint32_t)oc_eth_mem.tx[ETH_TXBUF_APP];
    BD_TX->len    = 0u;
    BD_TX->status = TX_BD_CTRL & ~OC_ETH_TX_BD_IRQ;
    // RX BDs (the MAC starts with the first RX BD when RXEN is set)
    for (uint8_t i = 0u; i < OC_ETH_RXBD_NUM; i++) {
        BD_RX(i)->addr   = (uint32_t)oc_eth_mem.rx[i];
        BD_RX(i)->status = RX_BD_CTRL(i);
    }
    rx_idx     = 0u;
    rx_pending = false;
    tx_len     = 0u;
    tx_frame   = oc_eth_mem.tx[ETH_TXBUF_APP];
    oc_eth_tx_ptr = tx_frame;

    if (!phy_init()) {
        ETH_ERROR("ETH: PHY initialization failed\r\n");
        mac_quiesce();
#ifndef OC_ETH_NO_NC_WINDOW
        OC_NC_WINDOW.start = 0u;
        OC_NC_WINDOW.end   = 0u;
#endif
        return 1u;
    }

    DMA_BARRIER();
    OC_ETH.moder = moder_val;
    mac_enabled  = true;
    ETH_LOG(1, "ETH: MAC %02X:%02X:%02X:%02X:%02X:%02X MODER %08lX\r\n",
            my_mac[0], my_mac[1], my_mac[2], my_mac[3], my_mac[4], my_mac[5], OC_ETH.moder);

    if (!initialized) {
        initialized = true;
        atexit(eth_shutdown);                                    // only for exit(), not for return from main
    }
    return 0u;
}

void eth_shutdown(void)
{
    if (!initialized) {
        return;
    }
    mac_quiesce();                                               // no DMA to RAM afterwards
#ifndef OC_ETH_NO_NC_WINDOW
    OC_NC_WINDOW.start = 0u;
    OC_NC_WINDOW.end   = 0u;
#endif
    initialized = false;
    ETH_LOG(1, "ETH: stopped\r\n");
    eth_print_stats();
}

void eth_print_stats(void)
{
    ETH_LOG(1, "ETH: RX %lu (err %lu, busy %lu) TX %lu (err %lu, timeout %lu, len %lu)\r\n",
            oc_eth_stats.rx_frames, oc_eth_stats.rx_errors, oc_eth_stats.rx_busy,
            oc_eth_stats.tx_frames, oc_eth_stats.tx_errors, oc_eth_stats.tx_timeouts,
            oc_eth_stats.tx_len_errors);
}

/* -------------------------------------------- RX --------------------------------------------- */

static inline void rx_release(void)
{
    volatile OC_ETH_BD_T* const bd = BD_RX(rx_idx);
    bd->status = RX_BD_CTRL(rx_idx);                             // EMPTY -> back to the MAC
    rx_idx = (uint8_t)((rx_idx + 1u) % OC_ETH_RXBD_NUM);
}

uint16_t eth_rx_poll(void)
{
    if (rx_pending) {
        DMA_BARRIER();
        rx_pending = false;
        rx_release();
    }

    const uint32_t isrc = OC_ETH.int_source & OC_ETH_INT_ALL;
    if (isrc) {
        OC_ETH.int_source = isrc;
        if (isrc & OC_ETH_INT_BUSY) {
            oc_eth_stats.rx_busy++;
            ETH_ERROR("ETH: RX buffer ring full; frame was lost\r\n");
        }
    }

    for (uint8_t n = 0u; n < OC_ETH_RXBD_NUM; n++) {
        volatile OC_ETH_BD_T* const bd = BD_RX(rx_idx);
        const uint16_t status = bd->status;
        if (status & OC_ETH_RX_BD_EMPTY) {
            return 0u;
        }
        const uint16_t len = bd->len;                            // incl. 4 bytes CRC
        if ((status & OC_ETH_RX_BD_ERRORS) || (len < 18u) || (len > OC_ETH_BUF_SIZE)) {
            oc_eth_stats.rx_errors++;
            ETH_ERROR("ETH: invalid RX frame on descriptor %u (status %04X, length %u)\r\n",
                      rx_idx, status, len);
            rx_release();
            continue;
        }
        DMA_BARRIER();
        oc_eth_rx_ptr = oc_eth_mem.rx[rx_idx];
        oc_eth_rx_end = oc_eth_rx_ptr + len - 4u;                // without CRC
        rx_pending    = true;
        oc_eth_stats.rx_frames++;
        ETH_LOG(2, "ETH: RX BD%u len %u type %04X from %02X:%02X:%02X:%02X:%02X:%02X\r\n",
                rx_idx, len, *(const uint16_t*)&oc_eth_rx_ptr[12],
                oc_eth_rx_ptr[6], oc_eth_rx_ptr[7], oc_eth_rx_ptr[8],
                oc_eth_rx_ptr[9], oc_eth_rx_ptr[10], oc_eth_rx_ptr[11]);
        hexdump("ETH: RX frame", oc_eth_rx_ptr, len);
        return (uint16_t)(len - 4u);                             // frame length without CRC
    }
    return 0u;
}

/* -------------------------------------------- TX --------------------------------------------- */

uint8_t* eth_tx_buf_addr(const uint8_t buf)
{
    return oc_eth_mem.tx[(buf < OC_ETH_TXBUF_NUM) ? buf : ETH_TXBUF_APP];
}

bool eth_tx_wait(void)
{
    // the single TX BD must be free before a frame buffer in use may be overwritten
    const clock_t start = now();
    uint32_t loops = 0u;
    uint16_t status;
    for (;;) {
        status = BD_TX->status;
        if (!(status & OC_ETH_TX_BD_READY)) {
            tx_done_status = status;
            break;
        }
        if (elapsed(start, TX_TIMEOUT_MS) || (++loops > 500000uL)) {
            oc_eth_stats.tx_timeouts++;
            ETH_ERROR("ETH: transmit timed out (BD status %04X); restarting MAC TX\r\n", status);
            OC_ETH.moder = moder_val & ~OC_ETH_MODER_TXEN;       // TXEN 0->1 resets the TX BD pointer
            BD_TX->status = TX_BD_CTRL;
            tx_done_status = TX_BD_CTRL;
            OC_ETH.moder = moder_val;
            DMA_BARRIER();
            return false;   // TX DMA only reads memory: a reused buffer can only corrupt this frame
        }
    }
    DMA_BARRIER();
    return true;
}

bool eth_tx_begin_ext(uint8_t* const frame, const uint16_t len)
{
    (void)eth_tx_wait();
    if (((uint32_t)frame & 1u) || (len > OC_ETH_TX_MAX) || (len < 14u)) {
        // the caller must not write the frame: odd address -> address error, too long -> buffer overflow
        oc_eth_stats.tx_len_errors++;
        ETH_ERROR("ETH: rejected transmit frame at %08lX (length %u)\r\n", (uint32_t)frame, len);
        tx_frame = NULL;
        return false;
    }
    tx_frame      = frame;
    tx_len        = len;
    oc_eth_tx_ptr = frame;
    return true;
}

bool eth_tx_begin(const uint8_t buf, const uint16_t len)
{
    return eth_tx_begin_ext(eth_tx_buf_addr(buf), len);
}

void eth_tx_send(void)
{
    // status of the previous frame (BD is free here, see eth_tx_wait)
    const uint16_t prev = tx_done_status;
    if (prev & (OC_ETH_TX_BD_UNDERRUN | OC_ETH_TX_BD_RETLIM | OC_ETH_TX_BD_LATECOL)) {
        oc_eth_stats.tx_errors++;
        ETH_ERROR("ETH: transmit failed (descriptor status %04X)\r\n", prev);
    }

    uint8_t* const p_buf = tx_frame;
    if (p_buf == NULL) {
        return;                                                  // rejected by eth_tx_begin*
    }
    tx_frame = NULL;
    const uint16_t written = (uint16_t)(oc_eth_tx_ptr - p_buf);
    if (written != tx_len) {
        oc_eth_stats.tx_len_errors++;
        ETH_ERROR("ETH: transmit frame dropped (expected %u bytes, wrote %u)\r\n", tx_len, written);
        return;
    }
    ETH_LOG(2, "ETH: TX @%08lX len %u type %04X to %02X:%02X:%02X:%02X:%02X:%02X\r\n",
            (uint32_t)p_buf, tx_len, *(const uint16_t*)&p_buf[12],
            p_buf[0], p_buf[1], p_buf[2], p_buf[3], p_buf[4], p_buf[5]);
    hexdump("ETH: TX frame", p_buf, tx_len);

    DMA_BARRIER();
    BD_TX->addr   = (uint32_t)p_buf;
    BD_TX->len    = tx_len;
    BD_TX->status = TX_BD_CTRL | OC_ETH_TX_BD_READY;             // status word last
    oc_eth_stats.tx_frames++;
}
