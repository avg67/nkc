/*
 * eth_log.c - logging of the Ethernet driver and the TCP/IP stack (console and/or file), see eth_log.h
 */
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <errno.h>
#include <time.h>
#include "eth_log.h"
#include "nkc/nkc.h"        // _clock()

#if (ETH_LOG_LEVEL > 0)

static FILE* log_fp;
static bool  line_start = true;

bool eth_log_open(const char* name)
{
    if (name == NULL) {
        name = ETH_LOG_DEFAULT_FILE;
    }
    eth_log_close();
    // binary: the messages contain "\r\n" already (text mode would write "\r\r\n")
    log_fp = fopen(name, "wb");
    if (log_fp == NULL) {
        iprintf("ETH: log file %s: error %d\r\n", name, errno);
        return false;
    }
    line_start = true;
    fiprintf(log_fp, "TFTP loader log, built " __DATE__ " " __TIME__ ", level %d, ticks/s %lu\r\n",
             ETH_LOG_LEVEL, (unsigned long)CLOCKS_PER_SEC);
    if (ETH_LOG_FLUSH) {
        fflush(log_fp);
    }
    if (ETH_LOG_CONSOLE) {
        iprintf("ETH: logging into %s\r\n", name);
    }
    return true;
}

void eth_log_close(void)
{
    if (log_fp != NULL) {
        fclose(log_fp);
        log_fp = NULL;
    }
}

void eth_log_printf(const char* fmt, ...)
{
    va_list ap;
    if (ETH_LOG_CONSOLE) {
        va_start(ap, fmt);
        viprintf(fmt, ap);
        va_end(ap);
    }
    if (log_fp != NULL) {
        if (line_start) {
            fiprintf(log_fp, "%7lu ", (unsigned long)_clock(NULL));
        }
        va_start(ap, fmt);
        vfiprintf(log_fp, fmt, ap);
        va_end(ap);
        const size_t len = strlen(fmt);
        line_start = (len > 0u) && (fmt[len - 1u] == '\n');
        if (ETH_LOG_FLUSH && line_start) {
            fflush(log_fp);
        }
    }
}

#endif
