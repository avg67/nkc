/*
 * eth_log.h - logging of the Ethernet driver and the TCP/IP stack (console and/or file)
 *
 * Compile time (Makefile variables / defines):
 *   ETH_LOG_LEVEL   0 = optional logging off (errors still print), 1 = init/errors/statistics, 2 = + every frame, 3 = + hex dumps
 *   ETH_LOG_CONSOLE 1 = output on the console (default), 0 = only into the log file if one is open
 *                   (less timing impact; without open file the console is used)
 *   ETH_LOG_FILE    1 = log into ETH_LOG_DEFAULT_FILE (drive 0: = RAM disk) from the start, 0 = no (default)
 *   ETH_LOG_FLUSH   1 = flush the file after every line (default, nothing lost on a crash), 0 = buffered
 * Run time: "tftp ... -L [file]" logs into the file (default ETH_LOG_DEFAULT_FILE).
 *
 * File lines start with the time in clock ticks (CLOCKS_PER_SEC per second; JADOS disk accesses stop
 * the timer interrupt, so the time can be too small).
 */
#ifndef _ETH_LOG_H_
#define _ETH_LOG_H_

#include <stdbool.h>
#include <stdio.h>

/* Errors are user-facing diagnostics and stay on the console when optional logging is off. */
#define ETH_ERROR(...) do { iprintf(__VA_ARGS__); } while (0)

#ifndef ETH_LOG_LEVEL
 #define ETH_LOG_LEVEL 1
#endif
#ifndef ETH_LOG_CONSOLE
 #define ETH_LOG_CONSOLE 1
#endif
#ifndef ETH_LOG_FLUSH
 #define ETH_LOG_FLUSH 1
#endif
#define ETH_LOG_DEFAULT_FILE "0:ETHLOG.TXT"

#if (ETH_LOG_LEVEL > 0)
 void eth_log_printf(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
 bool eth_log_open(const char* name);    // NULL: ETH_LOG_DEFAULT_FILE; false: error (logging continues on the console)
 void eth_log_close(void);
 #define ETH_LOG(lvl, ...) do { if (ETH_LOG_LEVEL >= (lvl)) { eth_log_printf(__VA_ARGS__); } } while (0)
#else
 #define ETH_LOG(lvl, ...) do { } while (0)
 #define eth_log_open(name) (false)
 #define eth_log_close()    do { } while (0)
#endif

#endif // _ETH_LOG_H_
