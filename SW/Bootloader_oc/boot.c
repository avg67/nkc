#include <ndrcomp/target.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <malloc.h>
//#include <sys/ndrclock.h>
#include <time.h>

#include "net.h"
#include "netutil.h"
#include "dhcp.h"
#include "eth_drv.h"
#include "nkc/nkc.h"
#include "tftp.h"

#ifndef ETH_LOG_FILE
 #define ETH_LOG_FILE 0
#endif

extern clock_t _clock(void (*clock_fu)(void));
#define TIME (_clock(NULL))
#define HZ CLOCKS_PER_SEC

static const char* p_tx_file_name = NULL;
static const char* p_rx_file_name = NULL;
static const char* p_server_ip_string = NULL;
static bool dry_run = false;
static bool host_mode = false;
static bool use_rtc_timing = false;
static bool log_to_file = (ETH_LOG_FILE != 0);
static const char* p_log_file_name = NULL;   // NULL: ETH_LOG_DEFAULT_FILE


static inline const char* parse_string(const int argc, char **argp, const uint16_t index)
{
    const char* p_string = NULL;
    if (argc>(index+1u)) {
        p_string = argp[index + 1u];
    }
    return p_string;
}

static bool parse_ip_string(const char* const ip_str, IP_ADR* const ip)
{
    const char* p = ip_str;
    if (p == NULL || ip == NULL) {
        return false;
    }

    for (uint8_t part = 0u; part < 4u; part++) {
        uint16_t value = 0u;
        uint8_t digits = 0u;
        while ((*p >= '0') && (*p <= '9') && (digits < 3u)) {
            value = (uint16_t)(value * 10u + (uint16_t)(*p - '0'));
            p++;
            digits++;
        }
        if ((digits == 0u) || ((*p >= '0') && (*p <= '9')) || (value > 255u)) {
            return false;
        }
        ip->bytes[part] = (uint8_t)value;

        if (part < 3u) {
            if (*p != '.') {
                return false;
            }
            p++;
        } else if (*p != '\0') {
            return false;
        }
    }
    return true;
}

static bool parse_args(const int argc, char **argp)
{
    uint16_t i = 1u;
    // 5 parameters max possible in Jados
    while(i<argc)
    {
        //iprintf("arg: %u: %s\r\n",i, argp[i]);
        if (argp[i][0] == '-'){
            switch(argp[i][1]) {
                case 'T':
                    // Transmit file to TFTP-Server
                    p_tx_file_name = parse_string(argc, argp, i);
                    //i++;
                    break;
                case 'R':
                    p_rx_file_name = parse_string(argc, argp, i);
                    //i++;
                    break;
                case 'D':
                    // do not write anything to Jados disk
                    dry_run = true;
                    break;
                case 'S':
                    // specify Server IP
                    p_server_ip_string = parse_string(argc, argp, i);
                    break;
                case 'H':
                    host_mode = true;
                    break;
                case 'U':
                    use_rtc_timing = true;
                    break;
                case 'L':
                    // log into a file (default 0:ETHLOG.TXT on the RAM disk)
                    log_to_file = true;
                    if ((argc > (i + 1)) && (argp[i + 1][0] != '-')) {
                        p_log_file_name = argp[i + 1];
                    }
                    break;
            }
        }
        i++;
    }
    return (host_mode || (p_rx_file_name!=NULL) || (p_tx_file_name!=NULL));
}

static void usage(void) {
    iprintf("Usage client-mode: 'tftp -[r,t] <filename> [-s <server-ip>] [-d] [-u]'\r\n");
    iprintf("Usage server-mode: 'tftp -h [-d] [-u]'\r\n");
    iprintf("Option '-d': dry run; do not create, delete, or write JADOS files\r\n");
    iprintf("Option '-u': use RTC clock for transfer timing (default: timer)\r\n");
#if (ETH_LOG_LEVEL > 0)
    iprintf("Option '-l [file]': log into a file (default " ETH_LOG_DEFAULT_FILE ")\r\n");
#endif
}

int main(int argc, char **argp, char **envp)
{

    setvbuf(stdin, NULL, _IONBF, 0);
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    iprintf("TFTP Loader\r\n");
    //iprintf("Compiliert am "__DATE__" um "__TIME__"\r\n");
    //iprintf("Compiliert mit GCC Version "__VERSION__"\r\n");

    if (!(parse_args(argc, argp))) {
        usage();
        return -1;
    }

    IP_ADR server_ip = {
        .bytes[0]= 192,
        .bytes[1]= 168,
        .bytes[2]= 0,
        .bytes[3]= 166
    };
    if ((p_server_ip_string != NULL) && !parse_ip_string(p_server_ip_string, &server_ip)) {
        iprintf("Invalid server IP address: %s\r\n", p_server_ip_string);
        usage();
        return -1;
    }

    if (log_to_file) {
        (void)eth_log_open(p_log_file_name);
    }

    if(Init_net()) {
        puts("Network startup aborted; see Ethernet diagnostics above.");
        eth_shutdown();
        eth_log_close();
        return -1;
    }


    DHCP_SetIP();

    iprintf("IP:  %u.%u.%u.%u\r\n",my_ip.bytes[0],my_ip.bytes[1],my_ip.bytes[2],my_ip.bytes[3]);

    bool success = false;
    if(host_mode) {
        iprintf("Starting TFTP-Server\npress 'x' to abort\n");
        success = TftpServer(dry_run, use_rtc_timing);
    }else if (p_tx_file_name!=NULL) {
        iprintf("TFTP1 %s from %u.%u.%u.%u", p_tx_file_name,server_ip.bytes[0],server_ip.bytes[1],server_ip.bytes[2],server_ip.bytes[3] );
        success = tftp_transm_int(server_ip.ipl,TFTP_CLIENT_PORT, TFTP_SERVER_PORT, p_tx_file_name, false, use_rtc_timing, NULL);
    }else if (p_rx_file_name!=NULL) {
        iprintf("TFTP1 %s to %u.%u.%u.%u", p_rx_file_name,server_ip.bytes[0],server_ip.bytes[1],server_ip.bytes[2],server_ip.bytes[3] );
        //success = TftpRecv(server_ip.ipl, p_rx_file_name, dry_run);
        success = tftp_recv_int(server_ip.ipl, TFTP_CLIENT_PORT, TFTP_SERVER_PORT, p_rx_file_name, false, dry_run, use_rtc_timing, NULL);
    }
    if (success) {
        iprintf("\nTFTP done\r\n");
    }
    // stop the MAC: with DMA it would otherwise keep writing into the RAM of the next program
    eth_shutdown();
    eth_log_close();


  /*char ch=' ';
  while(ch!='x') {

    const uint16_t res=poll_net();



    if(gp_csts()) {
      ch=getchar();
    }
  }*/

  return 0;
}



