# TFTP loader for JADOS (NKC)
#
#   make                         OpenCores ethmac with DMA (Tang Nano SoC), logging disabled
#   make ETH_DRV=cs8900          CS8900 Ethernet card
#   make NET_ENABLE_TCP=0        Disable TCP and its RX/TX stack buffers (UDP/DHCP/TFTP only)
#   make ETH_LOG_LEVEL=2         0 = optional log off (errors still print), 1 = init/errors, 2 = + every frame, 3 = + hex dumps
#   make ETH_LOG_FILE=1          log into 0:ETHLOG.TXT (RAM disk) from the start (at run time: tftp ... -l [file])
#   make ETH_LOG_CONSOLE=0       log only into the file (if open), not on the console
#   make ETH_LOG_FLUSH=0         do not flush the log file after every line (faster, lost on a crash)
#   make OC_ETH_NO_NC_WINDOW=1   SoC without cache (no non-cacheable window register)
#   make OC_ETH_RXBD_NUM=8       number of RX buffers / BDs (default 4, 1536 bytes each)
#   make OC_ETH_DUPLEX=half      duplex: full (default), half (MODER 0xA043 like the 8051 firmware) or auto
#
#   make load                    download _out/tftp.68k via dl.py (Windows default: COM5, 115200 Bd)
#
# Toolchain: NKC 68k GCC port with nkc_common/nkc.mk, builds for the 68000 (NKC_CPU=2).
#   Linux:   m68k-elf-gcc in PATH (RHEL 9 host)
#   Windows: SysGCC with the NKC delta installed (incl. sys/oc_ethmac.h), default GCCDIR C:/SysGCC/m68k-elf,
#            otherwise e.g. "make GCCDIR=D:/SysGCC/m68k-elf"; MSYS shell or native make with cmd.exe

TARGET  = tftp

ETH_DRV       ?= oc
ETH_LOG_LEVEL ?= 0
ETH_LOG_FILE    ?= 0
ETH_LOG_CONSOLE ?= 0
ETH_LOG_FLUSH   ?= 1
NET_ENABLE_TCP  ?= 1

CSRCS   = boot.c tftp.c crc32.c tcpip/dhcp.c tcpip/net.c tcpip/netutil.c tcpip/eth_log.c
DEFS    = -I. -I./tcpip -I$(GCCDIR)/nkc_common/nkc -DETH_LOG_LEVEL=$(ETH_LOG_LEVEL) \
          -DETH_LOG_FILE=$(ETH_LOG_FILE) -DETH_LOG_CONSOLE=$(ETH_LOG_CONSOLE) -DETH_LOG_FLUSH=$(ETH_LOG_FLUSH) \
          -DNET_ENABLE_TCP=$(NET_ENABLE_TCP)

ifeq ($(ETH_DRV),cs8900)
  CSRCS += tcpip/cs8900_eth.c
  DEFS  += -DETH_DRV_CS8900
else
  CSRCS += tcpip/oc_eth.c
  DEFS  += -DETH_DRV_OC
  ifeq ($(OC_ETH_NO_NC_WINDOW),1)
    DEFS += -DOC_ETH_NO_NC_WINDOW
  endif
  ifneq ($(OC_ETH_RXBD_NUM),)
    DEFS += -DOC_ETH_RXBD_NUM=$(OC_ETH_RXBD_NUM)u
  endif
  OC_ETH_DUPLEX ?= full
  ifeq ($(OC_ETH_DUPLEX),half)
    DEFS += -DOC_ETH_DUPLEX=1
  else ifeq ($(OC_ETH_DUPLEX),auto)
    DEFS += -DOC_ETH_DUPLEX=0
  else
    DEFS += -DOC_ETH_DUPLEX=2
  endif
endif

ifeq ($(OS),Windows_NT)
  GCCDIR      ?= C:/SysGCC/m68k-elf
  DEVC_PREFIX ?= $(GCCDIR)/bin/m68k-elf-
else
  GCCDIR ?= $(patsubst %/bin/,%,$(dir $(shell which m68k-elf-gcc 2>/dev/null)))
  ifeq ($(strip $(GCCDIR)),)
    $(error m68k-elf-gcc not found in PATH - set PATH or GCCDIR=<toolchain>)
  endif
endif
ifeq ($(wildcard $(GCCDIR)/nkc_common/nkc.mk),)
  $(error nkc_common/nkc.mk not found under GCCDIR=$(GCCDIR) - set GCCDIR=<toolchain>)
endif

ifeq ($(OS),Windows_NT)
  PORT   ?= COM5
  PYTHON ?= python
  DL_PY  ?= C:/working/NKC_GIT_Creep/NKC/SW/68k/python/Python_dl/dl.py
endif

include $(GCCDIR)/nkc_common/nkc.mk

# rebuild all objects when the configuration changes (ETH_DRV, log level, ...): obj/build.cfg is
# rewritten only if its content differs and all objects depend on it.
# Not for a plain "make clean"; "make clean all" writes the stamp of the new configuration.
# Shell commands for POSIX (Linux, MSYS) and cmd.exe (native make on Windows), see nkc.mk.
BUILD_CFG := $(strip $(ETH_DRV) $(ETH_LOG_LEVEL) $(OC_ETH_NO_NC_WINDOW) $(OC_ETH_RXBD_NUM) $(NKC_CPU) $(NKC_ARCH) $(DEFS))
CFG_STAMP := $(OBJPATH)/build.cfg
ifneq ($(filter-out clean,$(if $(MAKECMDGOALS),$(MAKECMDGOALS),all)),)
  ifeq ($(OS)$(findstring /,$(SHELL)),Windows_NT)
    CFG_OLD := $(shell if exist "$(subst /,\,$(CFG_STAMP))" type "$(subst /,\,$(CFG_STAMP))")
    ifneq ($(strip $(CFG_OLD)),$(BUILD_CFG))
      CFG_DUMMY := $(shell (if not exist "$(subst /,\,$(OBJPATH))" mkdir "$(subst /,\,$(OBJPATH))") & echo $(BUILD_CFG)> "$(subst /,\,$(CFG_STAMP))")
    endif
  else
    CFG_OLD := $(shell cat $(CFG_STAMP) 2>/dev/null)
    ifneq ($(strip $(CFG_OLD)),$(BUILD_CFG))
      CFG_DUMMY := $(shell mkdir -p $(OBJPATH) && echo '$(BUILD_CFG)' > $(CFG_STAMP))
    endif
  endif
endif
$(OBJS) $(OBJPATH)/crt0.o: $(CFG_STAMP)
$(CFG_STAMP): ;
