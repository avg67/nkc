#!/bin/bash
# Builds the m68k-elf cross toolchain for NKC / JADOS programs on Linux, like SysGCC m68k-elf 4.8.0 on Windows:
#   GCC 4.8.0 (C, C++, LTO) + binutils 2.23.2 + newlib 2.0.0
# Kept CPU variants (multilibs): 68000 (-m68000), CPU32 (-mcpu=cpu32), 68020 without FPU (-m68020 -msoft-float).
# Afterwards the NKC layer (headers, nkc_common, libnkc.a) is installed with install_nkc.sh.
#
# Usage: build_m68k_toolchain.sh [PREFIX] [WORKDIR]
#   PREFIX    installation directory      (default: $HOME/tools/m68k-elf-4.8.0, approx. 345 MB)
#   WORKDIR   sources and build directory (default: ./m68k-build, approx. 3 GB, can be deleted afterwards)
# Environment:
#   HOST_GCC      directory of a GCC 4.x host compiler (default /opt/gcc_4.8.3/linux60_64 if it exists,
#                 otherwise the gcc in PATH; GCC 4.8 does not build with a current host GCC without patches)
#   GITHUB_TOKEN  optional, for the git clones behind a restricting proxy
#   JOBS          parallel make jobs (default: number of CPUs)
#
# Duration: approx. 1 - 2 hours with 2 CPUs.
set -e

PREFIX=$(realpath -m "${1:-$HOME/tools/m68k-elf-4.8.0}")
B=$(realpath -m "${2:-./m68k-build}")
S=$B/src
HERE=$(cd "$(dirname "$0")" && pwd)
JOBS=${JOBS:-$(nproc)}
if [ -z "$HOST_GCC" ] && [ -x /opt/gcc_4.8.3/linux60_64/bin/gcc ]; then HOST_GCC=/opt/gcc_4.8.3/linux60_64; fi

GCC_TAG=releases/gcc-4.8.0;     GCC_REPO=gcc-mirror/gcc
BINUTILS_TAG=binutils-2_23_2;   BINUTILS_REPO=gnutools/binutils-gdb
NEWLIB_TAG=newlib-2_0_0;        NEWLIB_REPO=mirror/newlib-cygwin

echo "== prefix $PREFIX, work dir $B, host compiler ${HOST_GCC:-$(command -v gcc)}, $JOBS jobs"
mkdir -p "$S"

# ---------------------------------------------------------------- 1. sources (shallow git clones from GitHub)
clone() {   # repo tag dir
   [ -d "$S/$3" ] && return
   local auth=()
   [ -n "$GITHUB_TOKEN" ] && auth=(-c "http.extraHeader=Authorization: Basic $(printf 'x:%s' "$GITHUB_TOKEN" | base64 -w0)")
   echo "== clone $1 $2"
   GIT_TERMINAL_PROMPT=0 git "${auth[@]}" -c advice.detachedHead=false clone -q --depth 1 --branch "$2" \
      "https://github.com/$1.git" "$S/$3"
}
clone $NEWLIB_REPO   $NEWLIB_TAG   newlib-2.0.0
clone $BINUTILS_REPO $BINUTILS_TAG binutils-2.23.2
clone $GCC_REPO      $GCC_TAG      gcc-4.8.0

# ---------------------------------------------------------------- 2. host compiler setup
# Static GMP / MPFR / MPC / libfl: the tools must not depend on libraries of the host compiler installation.
L=$B/hostlibs
mkdir -p "$L/include" "$L/lib"
if [ -n "$HOST_GCC" ] && [ -f "$HOST_GCC/ext/lib/libmpc.a" ]; then
   cp "$HOST_GCC"/ext/include/{gmp,mpfr,mpf2mpfr,mpc}.h "$L/include/"
   cp "$HOST_GCC"/ext/lib/lib{gmp,mpfr,mpc}.a "$L/lib/"
   GMP_OPTS="--with-gmp=$L --with-mpfr=$L --with-mpc=$L"
else
   GMP_OPTS=""   # system GMP / MPFR / MPC (needs the -devel packages)
fi
for f in "$HOST_GCC/lib/libfl.a" /usr/lib64/libfl.a /usr/lib/x86_64-linux-gnu/libfl.a; do
   [ -f "$f" ] && { cp "$f" "$L/lib/"; break; }
done
LEXLIB=$L/lib/libfl.a
[ -f "$LEXLIB" ] || LEXLIB=-lfl

export PATH=$PREFIX/bin:/usr/bin:/bin
if [ -n "$HOST_GCC" ]; then
   # The Infineon GCC 4.8.3 reads a "specs" file from the current directory, i.e. the m68k specs
   # of the GCC build dir -> wrappers which force its own specs (+ /usr/lib64 for crt1.o / crti.o).
   W=$B/hostbin
   mkdir -p "$W"
   (cd / && "$HOST_GCC/bin/gcc" -dumpspecs) > "$W/host.specs"
   for t in gcc g++; do
      printf '#!/bin/sh\nexec %s/bin/%s -specs=%s/host.specs -B/usr/lib64/ "$@"\n' "$HOST_GCC" $t "$W" > "$W/$t"
      chmod +x "$W/$t"
   done
   export PATH=$W:$HOST_GCC/bin:$PATH
   export LD_LIBRARY_PATH=$HOST_GCC/lib64:$HOST_GCC/ext/lib
   export LDFLAGS="-L$HOST_GCC/lib64" LDFLAGS_FOR_BUILD="-L$HOST_GCC/lib64"
fi
# system m4 / bison / flex (the ones of the host compiler installation are too old), no info documentation
export CC=gcc CXX=g++ MAKEINFO=true M4=/usr/bin/m4 BISON=/usr/bin/bison YACC="/usr/bin/bison -y" LEX=/usr/bin/flex
echo "== host: $(gcc --version | head -1)"

# ---------------------------------------------------------------- 3. binutils
mkdir -p "$B/obj-binutils" && cd "$B/obj-binutils"
[ -f Makefile ] || "$S/binutils-2.23.2/configure" --target=m68k-elf --prefix="$PREFIX" \
   --disable-nls --disable-werror --enable-lto --enable-plugins
make -j"$JOBS" MAKEINFO=true LEXLIB="$LEXLIB"
make install MAKEINFO=true

# ---------------------------------------------------------------- 4. GCC + newlib (combined tree)
cd "$S/gcc-4.8.0"
[ -e newlib ]   || ln -s ../newlib-2.0.0/newlib newlib
[ -e libgloss ] || ln -s ../newlib-2.0.0/libgloss libgloss
mkdir -p "$B/obj-gcc" && cd "$B/obj-gcc"
# shellcheck disable=SC2086
[ -f Makefile ] || "$S/gcc-4.8.0/configure" --target=m68k-elf --prefix="$PREFIX" \
   --enable-languages=c,c++ --with-newlib --enable-lto --disable-nls --disable-shared \
   --disable-threads --disable-libssp --disable-libgomp --disable-libmudflap --disable-libquadmath \
   $GMP_OPTS --with-pkgversion="NKC m68k-elf 4.8.0 (Linux)"
make -j"$JOBS" MAKEINFO=true LEXLIB="$LEXLIB"
make install MAKEINFO=true

# ---------------------------------------------------------------- 5. keep only 68000, CPU32, 68020 without FPU
# (GCC still lists all variants with -print-multi-lib; without -m option = 68020 with FPU: not available any more)
for d in "$PREFIX/m68k-elf/lib" "$PREFIX/lib/gcc/m68k-elf/4.8.0"; do
   for m in m68040 m68060 m51qe m5206 m5206e m5208 m5307 m5329 m5407 m54455 m5475 mfidoa; do rm -rf "${d:?}/$m"; done
done
(cd "$PREFIX/m68k-elf/lib" && rm -f ./*.a ./*.o ./*.la ./*.py ./*.ld)
(cd "$PREFIX/lib/gcc/m68k-elf/4.8.0" && rm -f libgcc.a libgcov.a crtbegin.o crtend.o)

# ---------------------------------------------------------------- 6. checks
echo "== runtime libraries not from the system (must be empty):"
unset LD_LIBRARY_PATH
for f in "$PREFIX"/bin/* "$PREFIX"/libexec/gcc/m68k-elf/4.8.0/{cc1,cc1plus,lto1,collect2}; do
   ldd "$f" 2>/dev/null | grep -E 'not found|/opt/' | sed "s#^#$(basename "$f"): #" || true
done
"$PREFIX/bin/m68k-elf-gcc" --version | head -1
du -sh "$PREFIX"

# ---------------------------------------------------------------- 7. NKC layer
if [ -x "$HERE/install_nkc.sh" ]; then
   "$HERE/install_nkc.sh" "$PREFIX"
fi
echo "== done. Use: export PATH=$PREFIX/bin:\$PATH   (work dir $B can be deleted)"
