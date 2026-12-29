# TFTP loader for JADOS (NKC) – OpenCores Ethernet MAC / CS8900

TFTP client and server for JADOS. It transfers files between a PC (TFTP server/client) and the NKC.
Two Ethernet drivers:

- **OpenCores ethmac with DMA** (NKC Tang Nano 20K SoC, LAN8720 PHY via RMII, 100 Mbit) – default
- **CS8900** (old NKC Ethernet card)

Status 2026-12-25: builds on Linux and Windows; **CS8900 hardware tested, multiple file transfers successful**.
OpenCores SoC hardware is not yet tested.

## Files

| File | Contents |
|---|---|
| `boot.c` | main program, command line, DHCP, start of the TFTP transfer |
| `tftp.c`, `tftp.h` | TFTP client / server (lock step, retransmission, JADOS file access) |
| `tcpip/net.c`, `net.h`, `netutil.*` | TCP/IP stack (ARP, ICMP, UDP, TCP) |
| `tcpip/dhcp.c`, `dhcp.h` | DHCP client, fallback 192.168.0.200/24 (gateway .1) after 4 x 2 s |
| `tcpip/eth_drv.h` | driver interface of the stack, selects OC ethmac or CS8900 |
| `tcpip/oc_eth.c`, `oc_eth.h` | OpenCores ethmac driver (DMA, PHY/MDIO, zero copy) |
| `tcpip/cs8900_eth.c`, `cs8900_eth.h` | CS8900 driver |
| `tcpip/eth_log.c`, `eth_log.h` | logging to the console and/or a file |

## Requirements

NKC 68k GCC port (m68k-elf GCC 4.8.0 + NKC layer `nkc_common`) **including the headers for the OpenCores MAC**
(`m68k-elf/include/sys/oc_ethmac.h`, `ndrcomp/target.h`, `nkc_common/nkc/nkc.h` from the SysGCC delta 2026-12-23).
The program is built for the 68000 (`NKC_CPU=2`, `-m68000`).

## Build

### Linux

The Linux toolchain needs a RHEL 9 host (glibc >= 2.34), `m68k-elf-gcc` must be in `PATH`:

    make

Via LSF on a RHEL 9 machine (the job runs with `/bin/sh`, so pass the PATH with `env`):

    bsub -I -R "select[osrel==90]" env PATH=<toolchain>/bin:/usr/bin:/bin make
    bsub -I -R "select[osrel==90]" env PATH=<toolchain>/bin:/usr/bin:/bin make ETH_LOG_LEVEL=2

### Windows (SysGCC)

SysGCC in `C:/SysGCC/m68k-elf` with the NKC delta installed. Build from the MSYS32 terminal
(`C:/msys32/usr/bin`), using its `make` and shell rather than a `sh` found earlier on the Windows `PATH`:

    cd /c/SysGCC/m68k-elf/Examples/Bootloader_oc
    export GCCDIR=/c/SysGCC/m68k-elf
    export PATH="$GCCDIR/bin:/usr/bin:/bin"
    make
    make clean all ETH_DRV=cs8900       # build for the CS8900 card
    make ETH_DRV=oc ETH_LOG_LEVEL=0 ETH_LOG_FILE=0 # OC Ethernet MAC without optional logging
    make ETH_DRV=oc NET_ENABLE_TCP=0    # UDP/DHCP/TFTP only; TCP and its stack buffers omitted

For a different SysGCC installation, set `GCCDIR` to its MSYS path, for example
`/d/SysGCC/m68k-elf`.

The NKC `nkc.mk` build uses `m68k-elf-gcc` with `-m68000`, `-Dndrcomp`, `-DUSE_JADOS`, and
`-Dcpu=2`, then links with `nkc_common/rm_ram1.ld`. The result is a 68000/JADOS binary, not a
Windows `.exe`; for this project it is `_out/tftp.68k`, loaded at address `0x400`.

### Result

`_out/tftp.68k` (JADOS program, loaded at 0x400), additionally `.elf`, `.map`, `.lst`, `.s19`.
`make load` downloads the program via `dl.py` (needs a POSIX shell; Windows default `COM5`, 115200 Bd,
`PORT=`, `DL_PY=`, `PYTHON=` can be overridden). `make clean` deletes the build results.

A change of the options below automatically rebuilds all objects (`obj/build.cfg`), no `make clean` needed.

With `NET_ENABLE_TCP=0`, incoming TCP packets are not processed and the TCP socket API is unavailable.
The TCP receive buffer and retransmission TX-buffer pool are omitted; DHCP builds its request packets
in the UDP TX buffer instead. With the default OC zero-copy driver, the separate UDP receive buffer is
also omitted because received UDP data is read directly from the MAC RX frame buffer. The CS8900
driver still needs a separate UDP receive buffer. Set `NET_ENABLE_TCP=1` (the default) for builds
that use TCP; switching this option automatically rebuilds the objects.

## Options

| Option | Default | Meaning |
|---|---|---|
| `ETH_DRV=oc\|cs8900` | `oc` | Ethernet driver: OpenCores ethmac (Tang Nano SoC) or CS8900 card |
| `NET_ENABLE_TCP=0\|1` | `1` | 0 = compile out TCP processing and TCP-only stack storage; use for UDP-only applications such as this TFTP loader |
| `ETH_LOG_LEVEL=0..3` | `1` | 0 = optional logging off (errors still print to the console), 1 = init, errors, statistics, TFTP events, 2 = + every frame (RX/TX, ARP, UDP), 3 = + hex dump of the first 64 bytes of each frame |
| `ETH_LOG_FILE=0\|1` | `0` | 1 = log into `0:ETHLOG.TXT` (RAM disk) from the start |
| `ETH_LOG_CONSOLE=0\|1` | `1` | 0 = optional log only into the file (if one is open); errors still print to the console |
| `ETH_LOG_FLUSH=0\|1` | `1` | 1 = write the log file after every line (nothing lost on a crash), 0 = buffered (faster) |
| `OC_ETH_NO_NC_WINDOW=1` | – | SoC variant without cache: the non-cacheable window (0xFFFFA000) is not set |
| `OC_ETH_RXBD_NUM=n` | `4` | number of RX buffers / RX buffer descriptors (1536 bytes each) |
| `OC_ETH_DUPLEX=full\|half\|auto` | `full` | full: PHY advertises 100 Mbit full duplex, MODER `0xA443`; half: 100 Mbit half duplex, MODER `0xA043` (like the 8051 firmware); auto: PHY advertises both, the MAC (FULLD, IPGT) follows the result of the autonegotiation |

Further defines (only in the sources / with `DEFS=-D...`): `DHCP_TIMEOUT_MS` (2000), `DHCP_RETRIES` (4),
`TFTP_RETRIES` (5), `ETH_LOG_DEFAULT_FILE` (`"0:ETHLOG.TXT"`, `tcpip/eth_log.h`).

Examples:

    make ETH_LOG_LEVEL=2 ETH_LOG_FILE=1        # bring-up: every frame, log file on the RAM disk
    make ETH_LOG_LEVEL=2 ETH_LOG_FILE=1 ETH_LOG_CONSOLE=0   # same, without console output
    make ETH_LOG_LEVEL=0                       # release: optional logs off; errors still print
    make ETH_DRV=cs8900                        # old Ethernet card

## OpenCores MAC address map (Tang Nano SoC)

OpenCores reference: [Ethernet MAC specification (PDF)](https://github.com/xfguo/ethmac/blob/c5d009d4ea21ac10f8bb6ab3236eefeef96c27f8/doc/eth_speci.pdf).

The CPU-visible MAC base is **`0xFFFFC000`** (`OC_ETH_BASE` in `sys/oc_ethmac.h`), chosen for
68000 absolute-short addressing: the 16-bit address `0xC000` sign-extends to `0xFFFFC000`.
The Gowin top-level decodes the low 24 address bits (`eab[23:12] = 0xFFC`), so the bus sees
`0xFFC000`. The MAC is a native 32-bit Wishbone peripheral with no NKC `PADDING`/CPU scaling. Use the
`volatile` register and descriptor types from `sys/oc_ethmac.h`, included by `ndrcomp/target.h`:
`OC_ETH`, `OC_ETH_BD[]`, and `OC_NC_WINDOW`.

| Address (`0xFFFFC000` + offset) | Register | Notes |
|---|---|---|
| `0xFFFFC000` + `0x00` | `MODER` | MAC mode and RX/TX enable |
| `0xFFFFC000` + `0x04` | `INT_SOURCE` | Interrupt/status source; write 1 bits to clear |
| `0xFFFFC000` + `0x08` | `INT_MASK` | Interrupt mask |
| `0xFFFFC000` + `0x0C..0x14` | `IPGT`, `IPGR1`, `IPGR2` | Inter-packet gap |
| `0xFFFFC000` + `0x18` | `PACKETLEN` | Minimum/maximum frame length |
| `0xFFFFC000` + `0x1C` | `COLLCONF` | Collision configuration |
| `0xFFFFC000` + `0x20` | `TX_BD_NUM` | Number of TX descriptors |
| `0xFFFFC000` + `0x24` | `CTRLMODER` | Control-frame mode |
| `0xFFFFC000` + `0x28..0x3C` | `MIIMODER`, `MIICOMMAND`, `MIIADDRESS`, `MIITX_DATA`, `MIIRX_DATA`, `MIISTATUS` | PHY management (MDIO/MII) |
| `0xFFFFC000` + `0x40`, `0x44` | `MAC_ADDR0`, `MAC_ADDR1` | Station address; bytes 2..5 and 0..1 respectively |
| `0xFFFFC000` + `0x48`, `0x4C` | `HASH0`, `HASH1` | Multicast hash filter |
| `0xFFFFC000` + `0x50`, `0x54` | `TXCTRL`, `RXCTRL` | Pause/control registers |

Buffer descriptors occupy `0xFFFFC400..0xFFFFC7FF`: 128 entries, 8 bytes each
(`OC_ETH_BD_BASE + 8 * index`). Each has a 16-bit length, 16-bit status, and 32-bit buffer
pointer. The current driver configures one TX descriptor (`BD0`) and four RX descriptors
(`BD1..BD4` by default). The RTL connects the MAC interrupt to the CPU and the hardware is
prepared for interrupt-driven operation. In `nkc_gowin_top_tg68_40MHz_cache_MUX.vhd`, the MAC
interrupt drives `IPLn` to level 6; the 68000 uses autovector 30 (decimal, vector number `0x1E`,
vector-table entry at address `0x78`). The current driver does not use that path: it masks MAC
interrupts (`INT_MASK = 0`) and polls descriptor status and `INT_SOURCE` from `poll_net()` /
`eth_rx_poll()` and `eth_tx_wait()`.

With the current RTL (`use_eth_dma_c = true` in `gdp_global-p.vhd`), descriptor buffer pointers
are CPU RAM addresses and the MAC DMA reaches SDRAM through the GDP VRAM DMA port. The driver
keeps its static RX/TX buffers in `oc_eth_mem` and writes their range to the cache non-cacheable
area registers before enabling the MAC.

The non-cacheable area registers are separate SoC registers, not MAC registers:

| C lvalue | 68000 address | Meaning |
|---|---|---|
| `OC_NC_WINDOW.start` | `0xFFFFA000` | First byte of the non-cacheable range (inclusive) |
| `OC_NC_WINDOW.end` | `0xFFFFA004` | First byte after the range (exclusive) |

The base `0xFFFFA000` is likewise selected for 68000 absolute-short addressing (`0xA000`
sign-extends to `0xFFFFA000`). Both boundaries have 4-byte granularity. On the cache-enabled SoC,
include every DMA-written RX buffer in this range so CPU reads cannot use stale cache lines.
`eth_init()` sets the range
to cover the driver's whole `oc_eth_mem` block; `OC_ETH_NO_NC_WINDOW=1` skips this for a
SoC variant without that cache window. The register layout is defined in
`m68k-elf/include/sys/oc_ethmac.h` and `m68k-elf/include/ndrcomp/target.h`; the address decode
and DMA route are in `nkc_gowin_top_tg68_40MHz_cache_MUX.vhd` and `gdp_vram_cache.vhd`.

## Usage on the NKC

    tftp -r <file> [-s <server-ip>] [-d] [-u] receive a file from the TFTP server (default server 192.168.0.166)
    tftp -t <file> [-s <server-ip>] [-u]      send a file to the TFTP server
    tftp -h [-d] [-u]                         TFTP server mode (answers ping), 'x' = end
    -d                                         dry run: nothing is written to the JADOS disk
    -u                                         use the DS12887 RTC instead of the default 200 Hz timer for timing
    -l [file]                                  log into a file (default 0:ETHLOG.TXT), needs ETH_LOG_LEVEL >= 1

The timer gives 5 ms resolution but JADOS disk access can pause its interrupt; `-u` uses the RTC
with one-second resolution. Both modes report elapsed time in ms and throughput in KiB/s.
On a normal receive, an existing destination file is deleted before the new file is created;
`-d` leaves the filesystem untouched.

The IP address comes from DHCP; without DHCP server 192.168.0.200 is used after approx. 8 s.

At the start the program checks whether the OpenCores MAC is present (write/read test of the hash registers;
without Ethernet the FPGA returns 0xFFFFFFFF). If not: "Error: no OpenCores Ethernet MAC at FFFFC000 (FPGA without
Ethernet?)" and the program ends. A PHY that is not accessible, a 10 Mbit link or (with fixed duplex) a link with the
other duplex mode also ends the program; no link (cable) is only a warning. About twice a second the driver checks the
PHY link (`ETH: link down` / `ETH: link 100M FD`); with `OC_ETH_DUPLEX=auto` it switches the MAC duplex mode.

## Logging

- Every line in the log file starts with the time in timer ticks (200 per second). JADOS disk accesses stop the
  timer interrupt, so the time can be too small.
- The file is written in binary mode (the messages contain CR LF). It is closed at the end of the program, also
  after an init error; with `ETH_LOG_FLUSH=1` all complete lines are in the file after a crash.
- Log file and TFTP file may be open at the same time, also both on the RAM disk 0: (tested with
  `temp/FS_mixtest` in the JADOS emulator).
- File logging adds approx. 7 KB (JADOS file functions of libnkc); `ETH_LOG_LEVEL=0` disables optional logging, while error diagnostics remain on the console.
- At the end of the program the driver prints a statistics line (RX/TX frames, errors, busy, timeouts).

Prefixes: `ETH:` driver (init, PHY, frames, errors), `NET:` stack (ARP, ping, UDP), `TFTP:` transfer events.

## First test (bring-up)

1. `make ETH_LOG_LEVEL=2 ETH_LOG_FILE=1`, load `tftp.68k` to the NKC
2. `tftp -h` – expected: PHY ID, `link 100M FD`, buffer addresses, `MODER 0000A443`, DHCP OFFER/ACK, IP address
3. ping from the PC (payload max. 32 bytes: Windows `ping` default, Linux `ping -s 32`) – expected
   `ETH: RX ... type 0806`, `NET: ARP reply`, `NET: PING from ...`
4. `x`, then check `0:ETHLOG.TXT`; afterwards TFTP transfers (`-r`, `-t`, server mode, large files)

## Notes / limitations

- The MAC writes received frames into the RAM via DMA. Before the program ends `eth_shutdown()` stops the MAC
  (also on `exit()`). After a hard abort (reset/break) the MAC may still write into the old buffers until the next
  start of the program or a hardware reset.
- MODER.RST has no function in this ethmac: stopping the DMA uses a wait time, there is no hardware "DMA idle" status.
- Duplex: default full duplex (MODER `$A443`, IPGT 0x15). In half duplex the MAC evaluates COL/CRS, which the RMII
  converter (Gowin IP) derives from CRS_DV - with a full duplex link this causes false collisions, so half duplex only
  makes sense with a half duplex partner. The 8051 firmware used MODER `$A043` (half) without configuring the PHY.
- Ping answers are limited to 32 bytes payload (header buffer of the stack).
- TFTP server mode: request and transfer use port 69 (behaviour of the original).
- The TCP part of the stack is not used by the TFTP loader and not tested. It can be omitted with
  `NET_ENABLE_TCP=0`; TCP remains enabled by default for other applications.
