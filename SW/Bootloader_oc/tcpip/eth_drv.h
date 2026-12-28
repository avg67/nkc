/*
 * eth_drv.h - Ethernet driver interface of the TCP/IP stack (net.c)
 *
 * Selects the driver at compile time:
 *   ETH_DRV_OC      OpenCores ethmac with DMA (NKC Tang Nano SoC)   -> oc_eth.c   (default)
 *   ETH_DRV_CS8900  CS8900 in 8 bit mode (NKC Ethernet card)        -> cs8900_eth.c
 *
 * Frame access is sequential (like a FIFO):
 *   RX: len = eth_rx_poll(); eth_rd_word()/eth_rd_long()/eth_rd_data() from the destination MAC on.
 *       The frame stays valid until the next eth_rx_poll().
 *   TX: eth_tx_begin(buf, len); eth_wr_word()/eth_wr_long()/eth_wr_data() ...; eth_tx_send();
 *       buf: ETH_TXBUF_APP (UDP/TCP) or ETH_TXBUF_STACK (ARP/ICMP replies of the stack).
 * Words/longs are in network byte order (big endian).
 *
 * ETH_ZERO_COPY (only OC ethmac): additionally eth_rd_ptr/eth_rd_skip/eth_rd_avail (use the RX frame in
 * place), eth_tx_buf_addr/eth_wr_skip (frame built in place) and eth_tx_begin_ext (frame in any RAM buffer).
 * eth_tx_begin*() return false if the frame is rejected (then do not write/send it).
 * eth_tx_wait() waits until the last frame has been sent (no-op for the CS8900).
 *
 * Logging (console and/or file, switchable): see eth_log.h
 */
#ifndef _ETH_DRV_H_
#define _ETH_DRV_H_

#include <stdint.h>
#include <stdio.h>
#include <stdbool.h>

#include "eth_log.h"

#define ETH_TXBUF_APP    0u
#define ETH_TXBUF_STACK  1u

#if !defined(ETH_DRV_OC) && !defined(ETH_DRV_CS8900)
 #define ETH_DRV_OC
#endif

#if defined(ETH_DRV_OC)

 #include "oc_eth.h"

#elif defined(ETH_DRV_CS8900)

 #include "cs8900_eth.h"

 #define eth_init()          cs_init()
 #define eth_shutdown()      do { } while (0)
 #define eth_print_stats()   do { } while (0)
 #define eth_rd_word         Read_Frame_word_8900
 #define eth_rd_long         Read_Frame_long_8900
 #define eth_rd_data         read_frame_data_8900
 #define eth_wr_word         Write_Frame_word_8900
 #define eth_wr_long         Write_Frame_long_8900
 #define eth_wr_data         write_frame_data_8900
 #define eth_tx_begin(buf, len) (RequestSend_8900(len), true)
 #define eth_tx_send()       do { } while (0)       // CS8900 starts TX when all bytes are written
 #define eth_tx_wait()       (true)
 #define eth_link_check()    do { } while (0)

 // returns the frame length (0: no frame); the CS8900 RX header (status, length) is consumed
 static inline uint16_t eth_rx_poll(void)
 {
     if (!(Read_PP_8900(PP_RxEvent) & RX_OK)) {
         return 0u;
     }
     (void)Read_FrameHL_word_8900();     // status
     return Read_FrameHL_word_8900();    // length
 }

#else
 #error "no Ethernet driver selected"
#endif

#endif // _ETH_DRV_H_
