# Test of the ANSI C file functions on JADOS (fopen, fread, fwrite, fseek, remove, rename, ...)
# Build: make (Windows / SysGCC and Linux), see $(GCCDIR)/nkc_common/nkc.mk
# Run under JADOS: ftest (creates and deletes test files on the current drive, needs C:RAWTEST.ASM for test 11)

TARGET   = ftest
CSRCS    = ftest.c
CPPSRCS  =
ASM_SRCS =
DEFS     =

GCCDIR  ?= $(patsubst %/bin/,%,$(dir $(shell which m68k-elf-gcc)))
include $(GCCDIR)/nkc_common/nkc.mk
