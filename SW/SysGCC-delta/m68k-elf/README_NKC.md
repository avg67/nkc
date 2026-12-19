# NKC / JADOS layer for the m68k-elf GCC

This directory is a delta for a m68k-elf GCC with newlib (Windows: SysGCC `C:\SysGCC\m68k-elf`, GCC 4.8.0;
Linux: see [Linux toolchain](#linux-toolchain)). It contains the NKC headers, the start code, the linker script and
`libnkc.a` (JADOS system calls for newlib) and common build rules for programs that run under JADOS.

| Path | Contents |
|---|---|
| `m68k-elf/include`, `m68k-elf/sys-include` | NKC headers (`ndrcomp/target.h`, `sys/*.h`), copied into the toolchain |
| `nkc_common/crt0.c`, `rm_ram1.ld` | start code and linker script of JADOS programs (`.68K`, loaded at 0x400) |
| `nkc_common/nkc/nkc.h` | Grundprogramm (trap #1) and JADOS (trap #6) calls as inline functions |
| `nkc_common/system/*.c`, `newlib_stubs.c` | `libnkc.a`: open / read / write / ... for the console, the serial port and JADOS files |
| `nkc_common/nothrow.cpp` | C++ support without exceptions (part of `libnkc.a`) |
| `nkc_common/nkc.mk`, `nkc_tools.mk` | build rules for programs |
| `install_nkc.sh` | installs this layer into a toolchain |
| `build_m68k_toolchain.sh` | builds the toolchain on Linux |
| `Examples/` | mine (C++), Tetris, file_test, ... |

## Installation

Windows (MSYS shell of SysGCC) or Linux, after copying this directory over the toolchain directory (Windows):

    sh ./install_nkc.sh /c/SysGCC/m68k-elf          # Windows
    ./install_nkc.sh $HOME/tools/m68k-elf-4.8.0      # Linux

The script copies the headers and `nkc_common` into the toolchain and builds `libnkc.a` for the 68000
(`m68k-elf/lib/m68000`) and the 68020 without FPU (`m68k-elf/lib/softfp`). Options: second argument `NKC_CPU`
(1 = 68008 with 8 bit I/O bus, 2 = 68000 / 68020 with 16 bit I/O bus, default 2), environment `NKC_ARCHS`
(default `"-m68000;-m68020 -msoft-float"`).

## Building programs (nkc.mk)

A program needs only a short Makefile:

    TARGET   = mine                  # -> _out/mine.68k (+ .elf .map .lst .s19)
    CSRCS    = gp_helper.c
    CPPSRCS  = mine.cpp board.cpp
    ASM_SRCS =
    DEFS     = -DUSE_SURROUND        # additional defines / flags
    GCCDIR  ?= $(patsubst %/bin/,%,$(dir $(shell which m68k-elf-gcc)))
    include $(GCCDIR)/nkc_common/nkc.mk

`m68k-elf-gcc` must be in the `PATH` (Linux tcsh: `setenv PATH <toolchain>/bin:$PATH`). `make` builds the program,
`make clean`, `make clean_all`; `make load DL_PY=<nkc>/SW/Python_dl/dl.py PORT=/dev/ttyUSB0` (Windows `COMx`)
downloads it via the serial interface.

| Variable | Default | Meaning |
|---|---|---|
| `NKC_CPU` | 2 | 1: 68008, 2: 68000 / 68020 (I/O addresses; `libnkc.a` has to be built with the same value) |
| `NKC_ARCH` | `-m68000` | `"-m68020 -msoft-float"`: 68020 without FPU |
| `NKC_GC` | 1 | 0: no `--gc-sections` |
| `DEFS`, `ISEARCH` | | additional compiler options / include paths |

`nkc.mk` compiles with `-Os`, `-Dndrcomp -DUSE_JADOS -Dcpu=$(NKC_CPU)`, `-I$(GCCDIR)/nkc_common` (so
`#include "nkc/nkc.h"` works) and links with `-lnkc` behind the objects and `-Wl,--wrap=fopen,--wrap=freopen`.

### C++

C++ programs are compiled with `-fno-exceptions`. libstdc++ still reports errors (e.g. `std::vector` length,
`operator new` without memory) by throwing exceptions and its throw functions pull in the whole exception handling
(approx. 80 KB). `nothrow.cpp` in `libnkc.a` replaces them: the program stops with `abort()` instead, `operator new` /
`delete` use `malloc` / `free`. This needs `-lnkc` in front of libstdc++ (done by `nkc.mk`). Programs with `iostream`
still need the exception handling.

## Files (ANSI C, JADOS)

The C library works with JADOS files: `fopen`, `fclose`, `fread`, `fwrite`, `fgets`, `fputs`, `fprintf`, `fscanf`,
`fseek`, `ftell`, `rewind`, `feof`, `remove`, `rename`, `stat`, `fstat` and the POSIX functions `open`, `read`,
`write`, `lseek`, `close`, `unlink`.

    FILE *f = fopen("C:SCORE.DAT", "wb");
    fwrite(&score, sizeof score, 1, f);
    fclose(f);

* **Names**: `[drive:]NAME.EXT` (8.3), converted to upper case (JADOS commands only see upper case names).
  Without drive: the current drive. Names that are no device (`tty0`, `tty1`) are files.
* **Modes**: `r`, `w` (creates / truncates), `a` (appends), `r+`, `w+`, `a+`, each with `b` for binary mode.
* **Text mode** (without `b`), like DOS: `\n` is written as CR LF, CR LF is read as `\n`; the file ends with 0x00 like
  the files of the JADOS editor / assembler, a 0x00 ends the text when reading. JADOS text files can be read directly.
  `ftell()` in text mode is only valid as argument for `fseek()`.
* **Binary mode** (`b`): 1:1. Files opened with `open()` are binary (`O_TEXT` = 0x20000 selects the text mode).
  The text / binary selection of `fopen` needs the linker option `--wrap=fopen,--wrap=freopen` (`nkc.mk`);
  programs linked without it open all files in binary mode.
* **Length**: JADOS stores files in sectors of 1 KB. The exact length is kept in the unused directory field
  "endbyte" (bytes 20-21, bit 15 set = bytes used in the last sector); JADOS keeps it on CLOSE / OPEN (not checked:
  JADOS COPY). Files of JADOS
  (endbyte 0) have the length of all sectors; JADOS `dir` shows the length in KB.
* **Positioning**: `fseek` in both directions and behind the end (the gap is filled with zeros when writing).
* **Memory**: approx. 1.1 KB per open file (`malloc`) plus the stdio buffer (1 KB). At most 8 open files /
  devices including stdin, stdout, stderr.
* **Errors** (`errno`): `ENOENT` (file / name), `EEXIST` (`rename` to an existing name, `O_EXCL`), `ENOSPC`
  (drive or directory full), `EXDEV` (`rename` to another drive), `EIO` (access error; afterwards no further writes
  to the file), `EBADF`, `EMFILE`, `ENOMEM`.
* **Not supported**: `dup()` of files, directories (`mkdir`, `opendir`), truncation of an open file (only
  `fopen(..., "w")`), file times (JADOS stores the date only).
* **Size**: the file functions (`system/jfile.c`, approx. 2.5 KB) are only linked if the program uses `fopen`,
  `freopen`, `stat`, `remove` or `rename` (or `-u _jf_open` with `open()`).

### JADOS traps: additionally changed registers

The JADOS traps change registers that are not documented in the manual (measured with `SW/FS_regtest`):
all traps set `a6`, `SETREC` (93) destroys `d6.w`. `jd_setrec` in `nkc.h` declares d6 as clobbered, the file
functions use their own trap function. Own assembler code has to save these registers. See also the addendum to
the JADOS manual (part 6, traps) and the notes there: `READREC` / `WRITEREC` increase the DTA by 1024 (call
`SETDTA` before each access), `SETREC n` positions on sector n, FCBs need an even address.

### Tests

* `SW/FS_test` (`ftest.68k`): 43 checks of the file functions, result `RESULT.TXT` on the current drive.
  Test 11 reads `C:RAWTEST.ASM` (any JADOS text file on C: with that name).
* `SW/FS_regtest` (`regs.68k`): registers changed by the JADOS traps, result `REGS.TXT`.
* In the emulator (68k-NKCEmu) without a window:
  `tools/headless/run_jados.sh -r RESULT.TXT -e ' tests, 0 failed' -t 70 ftest.68k`

## Linux toolchain

`build_m68k_toolchain.sh [PREFIX] [WORKDIR]` builds GCC 4.8.0 (C, C++, LTO), binutils 2.23.2 and newlib 2.0.0 like
SysGCC (approx. 1-2 h), keeps the multilibs 68000, CPU32 and 68020 without FPU and installs this layer. The tools run
on Linux systems with the glibc of the build host or newer (built on RHEL 9: glibc 2.34; build on RHEL 7 for older
systems). The work directory can be deleted afterwards (approx. 345 MB remain).

Old Makefiles (with `gcc.exe`, `gccdir = /c/SysGCC/...`) run on Linux with
`make CC=m68k-elf-gcc CPP=m68k-elf-g++ AS=m68k-elf-as SIZE=m68k-elf-size OBJCOPY=m68k-elf-objcopy OBJDUMP=m68k-elf-objdump gccdir=<toolchain>`.

## Changes (2026-12)

* `nkc.mk` / `nkc_tools.mk`: common build rules, Windows and Linux.
* ANSI C file functions on JADOS files (`system/jfile.c`), `path.h`: `PATH.file`, `PATH.fops`.
* `nothrow.cpp`: C++ without exception handling code.
* `rm_ram1.ld`: the `/DISCARD/` of `libgcc.a:unwind-dw2.o` is disabled (it only worked on Linux, libstdc++
  needs the unwinder).
* `nkc.h`: `jd_setrec` declares d6; `jdfcb_t`, `jdfile_info_t`, `jddisk_info_t` with `aligned(2)`.
* `target.h`: `cpu` from `-Dcpu=$(NKC_CPU)` (default 2); include of `sys/FPGATimer.h` with the correct case.
* `newlib_stubs.c`: `#include "fifo.h"` (relative path).
