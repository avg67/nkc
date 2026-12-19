# m68k-elf tools for NKC / JADOS programs - Windows (SysGCC, MSYS) and Linux
#
# Included by nkc.mk and nkc_common/Makefile.
#   GCCDIR      toolchain directory (bin/, m68k-elf/, nkc_common/); default: from m68k-elf-gcc in PATH
#   NKC_CPU     1: 68008 (8 bit I/O bus), 2: 68000 / 68020 (16 bit I/O bus, Tang Nano SoC) - see ndrcomp/target.h
#   NKC_ARCH    CPU flags: -m68000 (default) or "-m68020 -msoft-float" (68020 without FPU); libnkc.a has to be
#               installed for it (install_nkc.sh), it is in the multilib directory NKC_MULTIDIR

ifeq ($(OS),Windows_NT)
  EXE ?= .exe
else
  EXE ?=
endif

DEVC_PREFIX ?= m68k-elf-
CC      = $(DEVC_PREFIX)gcc$(EXE)
CXX     = $(DEVC_PREFIX)g++$(EXE)
AS      = $(DEVC_PREFIX)as$(EXE)
AR      = $(DEVC_PREFIX)ar$(EXE)
RANLIB  = $(DEVC_PREFIX)ranlib$(EXE)
SIZE    = $(DEVC_PREFIX)size$(EXE)
OBJCOPY = $(DEVC_PREFIX)objcopy$(EXE)
OBJDUMP = $(DEVC_PREFIX)objdump$(EXE)

GCCDIR  ?= $(patsubst %/bin/,%,$(dir $(shell which $(CC) 2>/dev/null)))
NKC_CPU ?= 2
NKC_ARCH ?= -m68000
NKC_MULTIDIR = $(shell $(CC) $(NKC_ARCH) -print-multi-directory)

RM = rm -f
