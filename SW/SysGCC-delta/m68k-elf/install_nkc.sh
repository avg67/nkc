#!/bin/sh
# Installs the NKC / JADOS layer into an m68k-elf toolchain (GCC + newlib), Linux or MSYS:
#   headers (m68k-elf/include, sys-include), nkc_common (crt0, linker script, nkc.mk)
#   and libnkc.a for 68000 (m68k-elf/lib/m68000) and 68020 without FPU (m68k-elf/lib/softfp).
# Usage: install_nkc.sh [GCCDIR] [NKC_CPU]
#   GCCDIR     toolchain directory, default: from m68k-elf-gcc in PATH
#   NKC_CPU    1 = 68008, 2 = 68000 / 68020 (default)
#   NKC_ARCHS  environment: CPU variants, default "-m68000;-m68020 -msoft-float"
set -e
SRC=$(cd "$(dirname "$0")" && pwd)
GCCDIR=${1:-$(dirname "$(dirname "$(command -v m68k-elf-gcc)")")}
NKC_CPU=${2:-2}
[ -d "$GCCDIR/m68k-elf/lib/m68000" ] || { echo "no m68k-elf toolchain (with m68000 multilib) in '$GCCDIR'"; exit 1; }
PATH="$GCCDIR/bin:$PATH"
echo "NKC layer -> $GCCDIR (NKC_CPU=$NKC_CPU)"
cp -r "$SRC/m68k-elf/include/." "$GCCDIR/m68k-elf/include/"
mkdir -p "$GCCDIR/m68k-elf/sys-include"
cp -r "$SRC/m68k-elf/sys-include/." "$GCCDIR/m68k-elf/sys-include/"
rm -rf "$GCCDIR/nkc_common"
cp -r "$SRC/nkc_common" "$GCCDIR/nkc_common"
cd "$GCCDIR/nkc_common"
IFS=';'
for ARCH in ${NKC_ARCHS:--m68000;-m68020 -msoft-float}; do
  unset IFS
  echo "== libnkc.a $ARCH -> m68k-elf/lib/$(m68k-elf-gcc $ARCH -print-multi-directory)"
  make clean >/dev/null
  make NKC_CPU="$NKC_CPU" NKC_ARCH="$ARCH" GCCDIR="$GCCDIR"
  make install NKC_ARCH="$ARCH" GCCDIR="$GCCDIR"
done
make clean >/dev/null
echo "done: $(m68k-elf-gcc --version | head -1)"
