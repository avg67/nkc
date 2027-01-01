/*- OpenCores Ethernet MAC (ethmac) definitions - NKC Tang Nano 20K SoC
 *
 * Copyright (C) 2026	Andreas Voggeneder
 */
/*-
 * Date		Version	Action						Who
 * 23.12.2026	1.00	created						avg
 *
 * The MAC is a native 32-bit Wishbone device (no PADDING): the 68000 accesses a
 * 32-bit register with two word cycles (A1=0 -> bits 31..16, A1=1 -> bits 15..0,
 * big endian), byte accesses use UDS/LDS. move.l works.
 * Registers at +0x000..0x057, buffer descriptors (BD) at +0x400..0x7FF
 * (128 BDs, the first TX_BD_NUM are TX BDs, the remaining ones RX BDs).
 * With DMA (use_eth_dma_c=true) the BD buffer pointer is a normal CPU RAM address.
 * The ethmac interrupt is not connected to the CPU -> poll INT_SOURCE / BD status.
 */

#ifndef _SYS_OC_ETHMAC_H
#define _SYS_OC_ETHMAC_H

#include <stdint.h>

/* NKC Tang Nano 20K SoC register and memory map. */
#define OC_ETH_BASE             0xffffc000L
#define OC_ETH_BD_BASE          0xffffc400L
#define OC_NC_WINDOW_BASE       0xffffa000L

#define OC_ETH_MODER            (OC_ETH_BASE+0x00)
#define OC_ETH_INT_SOURCE       (OC_ETH_BASE+0x04)
#define OC_ETH_INT_MASK         (OC_ETH_BASE+0x08)
#define OC_ETH_IPGT             (OC_ETH_BASE+0x0C)
#define OC_ETH_IPGR1            (OC_ETH_BASE+0x10)
#define OC_ETH_IPGR2            (OC_ETH_BASE+0x14)
#define OC_ETH_PACKETLEN        (OC_ETH_BASE+0x18)
#define OC_ETH_COLLCONF         (OC_ETH_BASE+0x1C)
#define OC_ETH_TX_BD_NUM        (OC_ETH_BASE+0x20)
#define OC_ETH_CTRLMODER        (OC_ETH_BASE+0x24)
#define OC_ETH_MIIMODER         (OC_ETH_BASE+0x28)
#define OC_ETH_MIICOMMAND       (OC_ETH_BASE+0x2C)
#define OC_ETH_MIIADDRESS       (OC_ETH_BASE+0x30)
#define OC_ETH_MIITX_DATA       (OC_ETH_BASE+0x34)
#define OC_ETH_MIIRX_DATA       (OC_ETH_BASE+0x38)
#define OC_ETH_MIISTATUS        (OC_ETH_BASE+0x3C)
#define OC_ETH_MAC_ADDR0        (OC_ETH_BASE+0x40)   /* MAC bytes 2..5 */
#define OC_ETH_MAC_ADDR1        (OC_ETH_BASE+0x44)   /* MAC bytes 0..1 */
#define OC_ETH_HASH0            (OC_ETH_BASE+0x48)
#define OC_ETH_HASH1            (OC_ETH_BASE+0x4C)
#define OC_ETH_TXCTRL           (OC_ETH_BASE+0x50)
#define OC_ETH_RXCTRL           (OC_ETH_BASE+0x54)
#define OC_ETH_BD_ADDR(i)       (OC_ETH_BD_BASE+8L*(i))
#define OC_NC_WINDOW_START      (OC_NC_WINDOW_BASE+0x00)  /* .l, inclusive */
#define OC_NC_WINDOW_END        (OC_NC_WINDOW_BASE+0x04)  /* .l, exclusive */

typedef struct oc_ethmac {
    volatile uint32_t moder;        // 0x00 mode
    volatile uint32_t int_source;   // 0x04 interrupt source (write 1 to clear)
    volatile uint32_t int_mask;     // 0x08 interrupt mask
    volatile uint32_t ipgt;         // 0x0C back to back inter packet gap
    volatile uint32_t ipgr1;        // 0x10 non back to back inter packet gap 1
    volatile uint32_t ipgr2;        // 0x14 non back to back inter packet gap 2
    volatile uint32_t packetlen;    // 0x18 [31:16] min. / [15:0] max. frame length
    volatile uint32_t collconf;     // 0x1C [19:16] max. retry, [5:0] collision window
    volatile uint32_t tx_bd_num;    // 0x20 number of TX BDs (0..128)
    volatile uint32_t ctrlmoder;    // 0x24 control module mode
    volatile uint32_t miimoder;     // 0x28 MII mode (MDC clock divider)
    volatile uint32_t miicommand;   // 0x2C MII command
    volatile uint32_t miiaddress;   // 0x30 MII address ([12:8] RGAD, [4:0] FIAD)
    volatile uint32_t miitx_data;   // 0x34 MII transmit data
    volatile uint32_t miirx_data;   // 0x38 MII receive data
    volatile uint32_t miistatus;    // 0x3C MII status
    volatile uint32_t mac_addr0;    // 0x40 MAC address bytes 2..5 (byte 2 = bits 31..24)
    volatile uint32_t mac_addr1;    // 0x44 MAC address bytes 0..1 (byte 0 = bits 15..8)
    volatile uint32_t hash0;        // 0x48 hash register 0
    volatile uint32_t hash1;        // 0x4C hash register 1
    volatile uint32_t txctrl;       // 0x50 TX control (pause frames)
    volatile uint32_t rxctrl;       // 0x54 RX control
} OC_ETHMAC;

/* buffer descriptor: word0 [31:16] LEN, [15:0] status; word1 buffer pointer */
typedef struct oc_eth_bd {
    volatile uint16_t len;          // +0 length (TX: frame length, RX: received length incl. CRC)
    volatile uint16_t status;       // +2 status/control (write it last: READY/EMPTY)
    volatile uint32_t addr;         // +4 buffer address (CPU RAM address with DMA)
} OC_ETH_BD_T;

/* non-cacheable window of the cache SoC (start inclusive, end exclusive, 4-byte granularity) */
typedef struct oc_eth_nc_window {
    volatile uint32_t start;        // +0
    volatile uint32_t end;          // +4
} OC_NC_WINDOW_T;

#define OC_ETH_BD_TOTAL         128u
#define OC_ETH_MAX_FRAME        1536u       // default PACKETLEN max (0x600)
#define OC_ETH_PACKETLEN_DEF    0x00400600uL
#define OC_ETH_IPGT_HD          0x12u       // half duplex (reset value)
#define OC_ETH_IPGT_FD          0x15u       // full duplex
#define OC_ETH_IPGR1_DEF        0x0Cu
#define OC_ETH_IPGR2_DEF        0x12u
#define OC_ETH_COLLCONF_DEF     0x000F003FuL

/* MODER */
#define OC_ETH_MODER_RXEN       0x00000001uL /* receive enable */
#define OC_ETH_MODER_TXEN       0x00000002uL /* transmit enable */
#define OC_ETH_MODER_NOPRE      0x00000004uL /* no preamble */
#define OC_ETH_MODER_BRO        0x00000008uL /* reject broadcast */
#define OC_ETH_MODER_IAM        0x00000010uL /* use individual hash */
#define OC_ETH_MODER_PRO        0x00000020uL /* promiscuous */
#define OC_ETH_MODER_IFG        0x00000040uL /* min. IFG not required */
#define OC_ETH_MODER_LOOPBCK    0x00000080uL /* loop back */
#define OC_ETH_MODER_NOBCKOF    0x00000100uL /* no backoff */
#define OC_ETH_MODER_EXDFREN    0x00000200uL /* excess defer */
#define OC_ETH_MODER_FULLD      0x00000400uL /* full duplex */
#define OC_ETH_MODER_RST        0x00000800uL /* reset MAC */
#define OC_ETH_MODER_DLYCRCEN   0x00001000uL /* delayed CRC */
#define OC_ETH_MODER_CRCEN      0x00002000uL /* CRC enable */
#define OC_ETH_MODER_HUGEN      0x00004000uL /* huge frames */
#define OC_ETH_MODER_PAD        0x00008000uL /* pad short frames */
#define OC_ETH_MODER_RECSMALL   0x00010000uL /* receive small frames */
#define OC_ETH_MODER_RESET_VAL  0x0000A000uL /* PAD|CRCEN */

/* INT_SOURCE / INT_MASK */
#define OC_ETH_INT_TXB          0x00000001uL /* transmit buffer */
#define OC_ETH_INT_TXE          0x00000002uL /* transmit error */
#define OC_ETH_INT_RXB          0x00000004uL /* receive frame */
#define OC_ETH_INT_RXE          0x00000008uL /* receive error */
#define OC_ETH_INT_BUSY         0x00000010uL /* no free RX BD */
#define OC_ETH_INT_TXC          0x00000020uL /* control frame transmitted */
#define OC_ETH_INT_RXC          0x00000040uL /* control frame received */
#define OC_ETH_INT_ALL          0x0000007FuL

/* CTRLMODER */
#define OC_ETH_CTRLMODER_PASSALL 0x00000001uL
#define OC_ETH_CTRLMODER_RXFLOW  0x00000002uL
#define OC_ETH_CTRLMODER_TXFLOW  0x00000004uL

/* MIIMODER */
#define OC_ETH_MIIMODER_CLKDIV  0x000000FFuL /* MDC = Wishbone clock / CLKDIV (40 MHz) */
#define OC_ETH_MIIMODER_NOPRE   0x00000100uL

/* MIICOMMAND */
#define OC_ETH_MIICOMMAND_SCANSTAT  0x00000001uL
#define OC_ETH_MIICOMMAND_RSTAT     0x00000002uL /* read */
#define OC_ETH_MIICOMMAND_WCTRLDATA 0x00000004uL /* write */

/* MIIADDRESS */
#define OC_ETH_MIIADDRESS_FIAD  0x0000001FuL /* PHY address */
#define OC_ETH_MIIADDRESS_RGAD  0x00001F00uL /* register address */
#define OC_ETH_MIIADDR(phy, reg)    ((((uint32_t)(reg) & 0x1Fu) << 8) | ((uint32_t)(phy) & 0x1Fu))

/* MIISTATUS */
#define OC_ETH_MIISTATUS_LINKFAIL 0x00000001uL
#define OC_ETH_MIISTATUS_BUSY     0x00000002uL
#define OC_ETH_MIISTATUS_NVALID   0x00000004uL

/* TXCTRL */
#define OC_ETH_TXCTRL_TXPAUSERQ 0x00010000uL
#define OC_ETH_TXCTRL_TXPAUSETV 0x0000FFFFuL

/* TX BD status (16 bit, OC_ETH_BD_T.status) */
#define OC_ETH_TX_BD_READY      0x8000u /* ready / in use by MAC */
#define OC_ETH_TX_BD_IRQ        0x4000u
#define OC_ETH_TX_BD_WRAP       0x2000u /* last BD */
#define OC_ETH_TX_BD_PAD        0x1000u
#define OC_ETH_TX_BD_CRC        0x0800u
#define OC_ETH_TX_BD_UNDERRUN   0x0100u
#define OC_ETH_TX_BD_RETRY      0x00F0u
#define OC_ETH_TX_BD_RETLIM     0x0008u
#define OC_ETH_TX_BD_LATECOL    0x0004u
#define OC_ETH_TX_BD_DEFER      0x0002u
#define OC_ETH_TX_BD_CARRIER    0x0001u
#define OC_ETH_TX_BD_STATS      (OC_ETH_TX_BD_UNDERRUN | OC_ETH_TX_BD_RETRY | OC_ETH_TX_BD_RETLIM | \
                                 OC_ETH_TX_BD_LATECOL | OC_ETH_TX_BD_DEFER | OC_ETH_TX_BD_CARRIER)

/* RX BD status (16 bit, OC_ETH_BD_T.status) */
#define OC_ETH_RX_BD_EMPTY      0x8000u /* empty / owned by MAC */
#define OC_ETH_RX_BD_IRQ        0x4000u
#define OC_ETH_RX_BD_WRAP       0x2000u /* last BD */
#define OC_ETH_RX_BD_CF         0x0100u /* control frame */
#define OC_ETH_RX_BD_MISS       0x0080u
#define OC_ETH_RX_BD_OVERRUN    0x0040u
#define OC_ETH_RX_BD_INVSIMB    0x0020u
#define OC_ETH_RX_BD_DRIBBLE    0x0010u
#define OC_ETH_RX_BD_TOOLONG    0x0008u
#define OC_ETH_RX_BD_SHORT      0x0004u
#define OC_ETH_RX_BD_CRCERR     0x0002u
#define OC_ETH_RX_BD_LATECOL    0x0001u
#define OC_ETH_RX_BD_ERRORS     (OC_ETH_RX_BD_OVERRUN | OC_ETH_RX_BD_INVSIMB | OC_ETH_RX_BD_DRIBBLE | \
                                 OC_ETH_RX_BD_TOOLONG | OC_ETH_RX_BD_SHORT | OC_ETH_RX_BD_CRCERR | \
                                 OC_ETH_RX_BD_LATECOL)

#endif /* _SYS_OC_ETHMAC_H */
