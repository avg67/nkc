/*-
 * Copyright (C) 1991	Andreas Voggeneder
 */
/*- NDR definitions */

#ifndef TARGET_H
#define TARGET_H

//#include "nkc/nkc.h"
/* 1 (68008), 2 (68000), 4 (68020) */

#ifndef cpu            // normally set by nkc.mk: -Dcpu=$(NKC_CPU)
 #define cpu 2
 //#define cpu 2
#endif

#if (cpu==2)
 #define PADDING         1  // 16bit bis (68000)
#elif (cpu == 1)
 #define PADDING         0  // 8bit bis (68008)
#else 
 #error "Not supported Configuration"
#endif


//#define VIA_PADDING     PADDING
//#include <sys/via6522.h>
#define FPGA_TIMER_PADDING     PADDING
#include <sys/FPGATimer.h>
#define SC_PADDING     PADDING
#include <sys/sc6551.h>
#define GDP_PADDING     PADDING
#include <sys/gdp9366.h>
//#define RTC_PADDING         PADDING
#define SOUNDCHIP_PADDING   PADDING
#include <sys/soundchip.h>
#define KEY_PADDING   PADDING
#include <sys/key.h>
#define IOE_PADDING   PADDING
#include <sys/ioe.h>
#define CS_PADDING   PADDING
#include <sys/cs8900.h>
#include <sys/oc_ethmac.h>      // OpenCores ethmac (Tang Nano SoC), 32 bit, no PADDING

#define INST_PER_SEC    300000L
#define VECTOR_NUMBER   64

#define RAM_BASE        0x0L
#define RAM_MINSIZE     0x8000L
#define RAM_MAXSIZE     0x80000L
#define RAM             ( *(unsigned char(*)[RAM_MAXSIZE])RAM_BASE )

#define ROM_BASE        0x400L
#define ROM_MINSIZE     0x10000L
#define ROM_MAXSIZE     0x7c000L
#define ROM             ( *(const unsigned char(*)[ROM_MAXSIZE])ROM_BASE )

#define TARGET_NAME     "ndrcomp"
#ifndef ndrcomp
#define ndrcomp
#endif
#ifndef __MC68000__
#define __MC68000__
#endif

/* special */
//#define VIA             (*(volatile VIA6522 *)(0xffffff90L <<CPUTYPE))
#define FPGAT1          (*(volatile FPGA_TIMER *)(0xfffffff4L <<PADDING))
#define GDP_Ctrl        (*(volatile GDP_Page *)(0xffffff60L <<PADDING))
#define GDP             (*(volatile GDP9366 *)(0xffffff70L <<PADDING))
#define GDP_Col         (*(volatile GDP_Col *)(0xffffffA0L <<PADDING))
#define GDP_Clut        (*(volatile GDP_Clut *)(0xffffffA4L <<PADDING))
#define SC              (*(volatile SC6551 *)(0xfffffff0L <<PADDING))
#define SOUND           (*(volatile SOUNDCHIP *)(0xffffff50L <<PADDING))
#define KEY             (*(volatile KEY *)(0xffffff68L <<PADDING))
#define IOE             (*(volatile IOE *)(0xffffff30L <<PADDING))
//#define IOE             (*(volatile IOE *)(0xffffff48L <<PADDING))
#define CS8900          (*(volatile CS8900 *)(0xffffffD0L <<PADDING))

/* Tang Nano 20K SoC (68000/TG68, 16 bit bus): OpenCores Ethernet MAC + non-cacheable window */
#define OC_ETH          (*(volatile OC_ETHMAC *)OC_ETH_BASE)
#define OC_ETH_BD       ((volatile OC_ETH_BD_T *)OC_ETH_BD_BASE)          // OC_ETH_BD[i], TX: 0..tx_bd_num-1
#define OC_ETH_RX_BD    ((volatile OC_ETH_BD_T *)OC_ETH_BD_BASE + OC_ETH.tx_bd_num) // first RX BD
#define OC_NC_WINDOW    (*(volatile OC_NC_WINDOW_T *)OC_NC_WINDOW_BASE)




#define DEVICE_NAMES    {"tty0", (char *)0}; 
 
/*
 * used vectors
 */
#define VEC_GPI0    48
#define VEC_GPI1    49
#define VEC_GPI2    50
#define VEC_GPI3    51
#define VEC_TIMD    52
#define VEC_TIMC    53
#define VEC_GPI4    54
#define VEC_GPI5    55
#define VEC_TIMB    56
#define VEC_TX_ERR  57
#define VEC_TX_DAT  58
#define VEC_RX_ERR  59
#define VEC_RX_DAT  60
#define VEC_TIMA    61
#define VEC_GPI6    62
#define VEC_GPI7    63

#endif
