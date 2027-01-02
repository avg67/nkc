#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>
#include <assert.h>
#include "net.h"
#include "tftp.h"
#include <sys/ndrclock.h>
#include "nkc/nkc.h"
#include "crc32.h"
#include "eth_log.h"


//#define TFTP_DEBUG iprintf
#define TFTP_DEBUG(...)

#ifndef TFTP_RETRIES
 #define TFTP_RETRIES 5u      // retransmissions of a DATA packet / request on timeout (5 s each)
#endif

#define RX_BUF_SIZE (JD_BLOCKSIZE*32u)   // RX-Buffer for 32 Blocks

//#define USE_CRC

typedef struct {
    bool use_rtc;
    clock_t start_clock;
    time_t start_time;
} tftp_measurement_t;

static tftp_measurement_t tftp_measurement_start(const bool use_rtc)
{
    tftp_measurement_t measurement = {use_rtc, 0, 0};
    if (use_rtc) {
        measurement.start_time = _gettime();
    } else {
        measurement.start_clock = _times(NULL);
    }
    return measurement;
}

static uint32_t tftp_measurement_elapsed_ms(const tftp_measurement_t* const measurement)
{
    if (measurement->use_rtc) {
        return (uint32_t)(_gettime() - measurement->start_time) * 1000uL;
    }
    return (uint32_t)(1000uL * (_times(NULL) - measurement->start_clock) / CLOCKS_PER_SEC);
}

static uint32_t tftp_rate_kib_per_sec(const uint32_t total_size, const uint32_t duration_ms)
{
    if (duration_ms == 0u) {
        return 0u;
    }
    const uint32_t kib_per_sec_x_ms =
        (total_size / 1024uL) * 1000uL +
        ((total_size % 1024uL) * 1000uL) / 1024uL;
    return kib_per_sec_x_ms / duration_ms;
}


/*static inline uint16_t min(const uint16_t a, const uint16_t b) {
    return (a<=b)?a:b;
}*/

//extern const volatile clock_t _clock_value;

static bool fn_valid(const char* const p_filename)
{
    bool valid=false;
    const char* p_name = p_filename;
    const char* const p_colon = strchr(p_filename,':');
    // check if filename starts with an drive letter (e.g. A:xy.ext)
    if(p_colon && (p_filename[1u]==':')) {
        p_name = &p_filename[2u];
    }
    if (strpbrk(p_name, "*?") != NULL) {
        return false;
    }
    // filename neet to follow 8.3 rule
    const size_t len = strlen(p_name);
    if (len<=12u) {
        const char* const p_dot = strchr(p_name,'.');
        if (p_dot) {
            if (strlen(&p_dot[1u])<=3u) {
                const uint16_t n = (uint16_t)(p_dot - p_name);
                if(n<=8u) {
                    valid=true;
                }
            }
        }else if(len<=8u){
            // filename without extension
            valid=true;
        }
    }
    return valid;
}

// TFTP header in front of the data of a DATA packet
#define TFTP_HDR_SIZE    4u
// headroom in front of the file data for sending DATA packets in place (UDP/IP/Ethernet + TFTP header)
#define TFTP_TX_HEADROOM (UDP_TX_HEADROOM + TFTP_HDR_SIZE)

// The messages are built directly in the UDP TX buffer (udp_tx_buf(): OC ethmac -> DMA frame buffer, no copy)

static void tftp_send_udp(const uchar* const packet, const uint16_t len)
{
    const uint16_t result = send_socket_udp(UDP_SOCK, packet, len);
    if (result != 0u) {
        ETH_ERROR("TFTP: UDP send failed (network error 0x%04X)\r\n", result);
    }
}

static void tftp_send_udp_inplace(uchar* const packet, const uint16_t len)
{
    const uint16_t result = send_socket_udp_inplace(UDP_SOCK, packet, len);
    if (result != 0u) {
        ETH_ERROR("TFTP: in-place UDP send failed (network error 0x%04X)\r\n", result);
    }
}

//Sendet TFTP messages
static void tftp_message (unsigned short request, const char * name, const char * mode)
{
    char * const tx_buf = (char *)udp_tx_buf();
    TFTPHDR *msg = (TFTPHDR *)tx_buf;

    memset(msg,0,sizeof (TFTPHDR));

    msg->th_opcode = request;
    //strcpy(msg->th_u.tu_stuff,name);
    register char * cp = msg->th_u.tu_stuff;
    while(*name){
        *cp++ = *name++;
    }
    *cp++ = 0;
    while(*mode) {
        *cp++ = *mode++;
    }
	*cp++ = 0;
    const uint16_t len = (uint16_t)(cp - tx_buf);
    tftp_send_udp((const uchar* const)tx_buf,len);
}


static inline void __attribute__((optimize("-O3"))) tftp_ack (unsigned short block_nr)
{
    char * const tx_buf = (char *)udp_tx_buf();
    TFTPHDR *msg = (TFTPHDR *)tx_buf;

    //memset(msg,0,sizeof (TFTPHDR));

    msg->th_opcode = TFTP_ACK;
    msg->th_u.tu_block = block_nr;
    tftp_send_udp((const uchar * const)tx_buf,4u);
}

static inline void tftp_error (const uint16_t tu_code, const char* const err_msg)
{
    char * const tx_buf = (char *)udp_tx_buf();
    TFTPHDR *msg = (TFTPHDR *)tx_buf;

    //memset(msg,0,sizeof (TFTPHDR));

    msg->th_opcode = TFTP_ERROR;
    msg->th_u.tu_code = tu_code;
    const uint16_t len = strlen(err_msg);
    strcpy(msg->th_data, err_msg);
    tftp_send_udp((const uchar * const)tx_buf,len+1u+4u);
}


// sends a DATA packet in place: p_data needs TFTP_TX_HEADROOM bytes in front of it (even address).
// The TFTP/UDP/IP/Ethernet headers overwrite the end of the previous block, which has already been
// acknowledged (lock step) - so the file buffer is sent without copying (OC ethmac).
static inline void __attribute__((optimize("-O3"))) tftp_data_inplace (unsigned short block_nr, char* const p_data, const size_t len)
{
    udp_tx_flush();     // the previous frame (overlaps the header area) must have been sent
    TFTPHDR * const msg = (TFTPHDR *)(p_data - TFTP_HDR_SIZE);

    msg->th_opcode     = TFTP_DATA;
    msg->th_u.tu_block = block_nr;
    tftp_send_udp_inplace((uchar *)msg, TFTP_HDR_SIZE+len);
}

bool __attribute__((optimize("-O3"))) tftp_recv_int(const unsigned long remote_ip, const uint16_t remote_port, const uint16_t local_port, const char* const p_file_name, const bool server, const bool dry_run, const bool use_rtc_timing, const uchar *const remote_mac)
{
    unsigned short block = 0u;

    if (server && remote_mac == NULL) {
        ETH_ERROR("TFTP: server transfer has no peer MAC address\r\n");
        return false;
    }

    if (dry_run) {
        iprintf(" with a dry-run!");
    }
    iprintf("\r\n");

    // Buffer for one sector

    bool done = false;
    bool error = false;
    bool file_setup_error = false;
    uint32_t total_size = 0u;

    bool fnvalid = fn_valid(p_file_name);
#ifdef USE_CRC
    uint32_t crc32=0xffffffffu;
    uint32_t crc32_table[256]={0u};
    if (!dry_run) {
        gen_crc32_lookup_table(crc32_table, 0x04C11DB7u,32u);
    }
#endif

    jdfcb_t myfcb={0u};
    bool file_opened = false;
    uint8_t result = 0u;
    if (!dry_run && fnvalid) {
        result = jd_fillfcb(&myfcb,p_file_name);
        if(result!=0) {
            ETH_ERROR("TFTP: JADOS could not prepare destination file (error %u)\r\n", result);
            fnvalid = false;
            file_setup_error = true;
        }
        if (fnvalid) {
            result = jd_erase(&myfcb);
            // JADOS returns 2 when the erase target does not exist.
            if (result != 0u && result != 2u) {
                ETH_ERROR("TFTP: JADOS could not delete existing destination (error %u)\r\n", result);
                fnvalid = false;
                file_setup_error = true;
            }
        }
        if (fnvalid) {
            memset(&myfcb, 0, sizeof(myfcb));
            result = jd_fillfcb(&myfcb,p_file_name);
            if(result!=0) {
                ETH_ERROR("TFTP: JADOS could not recreate destination file control block (error %u)\r\n",
                          result);
                fnvalid = false;
                file_setup_error = true;
            }
        }
        if (fnvalid) {
            result = jd_create(&myfcb);
            if(result!=0) {
                ETH_ERROR("TFTP: JADOS could not create destination file (error %u)\r\n", result);
                fnvalid = false;
                file_setup_error = true;
            }else{
                file_opened = true;
            }
        }
    }

    //Port in Anwendungstabelle eintragen für eingehende TFTP Daten!
    SOCKET_SETUP(UDP_SOCK, SOCKET_UDP, local_port, FLAG_PASSIVE_OPEN);
    const uint16_t socket_error = open_socket_udp(UDP_SOCK, remote_ip, remote_port);
    if(socket_error != 0u) {
        ETH_ERROR("TFTP: cannot open UDP socket (error 0x%04X)\r\n", socket_error);
        if (file_opened) {
            jd_close(&myfcb);
        }
        return 0u;
    }
    if (server) {
        memcpy(uc_socket[UDP_SOCK].sremote_mac, remote_mac,
               sizeof(uc_socket[UDP_SOCK].sremote_mac));
    }
    if (!server) {
        uc_socket[UDP_SOCK].udp_remote_port_mode = UDP_REMOTE_PORT_FIRST;
    }

    const tftp_measurement_t measurement = tftp_measurement_start(use_rtc_timing);

    if (!fnvalid) {
        if (file_setup_error) {
            tftp_error(3u, "Cannot prepare destination file");
            puts("File system error!");
        } else {
            tftp_error(16u,"Invalid file name");
            puts("Invalid file name!");
        }
        error = true;
    }else{

        char* block_buf = malloc(RX_BUF_SIZE);
        if (block_buf == NULL) {
            tftp_error(3u,"Out of memory");
            ETH_ERROR("TFTP: not enough memory for receive buffer (%u bytes)\r\n",
                      (unsigned int)RX_BUF_SIZE);
            if (!dry_run && fnvalid) {
                jd_close(&myfcb);
            }
            udp_tx_flush();
            close_socket_udp(UDP_SOCK);
            return false;
        }

        if(server) {
            tftp_ack(block);
        }else{
            tftp_message(TFTP_RRQ, (const char *)p_file_name, (const char *)"octet");
        }

        /*
        * Loop until we receive a packet with less than 512 bytes of data.
        */
        uint16_t block_size = 0u;
        do {
            const clock_t timeout =  _times(NULL) + ((clock_t)(5u * CLOCKS_PER_SEC));
            bool data_ready = false;

            do {
                const uint16_t res=poll_net();
                if((res & 0xff00)==EVENT_UDP_DATARECEIVED) {
                    //iprintf("Event: 0x%04X %u\n",res,rcv_len);
                    data_ready=true;
                    break;
                }

                /*if(gp_csts()) {
                    const char ch = gp_ci();
                    if (ch=='i') {
                        iprintf("Frame #%u %u < %u %u ",block, now, timeout, data_ready);
                    }
                }*/


            }while(_times(NULL)<timeout);

            if (!data_ready) {
                ETH_ERROR("TFTP: receive timed out waiting for block %u\r\n", block + 1u);
                if(server) {
                    tftp_error(16u,"Timeout");
                    error = true;
                    done=false;
                    //continue;
                }else{
                    error = true;
                    done=false;
                    //break; //return false;
                }
                break;
            } else {
                /*
                * Send file request or acknowledge and receive
                * a data block.
                */
                data_ready = false;
                TFTPHDR  *msg = (TFTPHDR *)rcv_buf;
                if(rcv_len < 4u) {
                    gp_co('i');
                    ETH_ERROR("TFTP: ignored short response packet (%u bytes)\r\n", rcv_len);
                    continue;
                }
                if(msg->th_opcode == TFTP_ERROR) {
                    if(!server) {
                        iprintf("TFTP-Error %u: '%s'\n", msg->th_u.tu_code, msg->th_data);
                    }else{
                        iprintf("TFTP-Error %u\n", msg->th_u.tu_code);
                    }
                    ETH_LOG(1, "TFTP: RX error packet %u\r\n", msg->th_u.tu_code);
                    error=true;
                    break;
                }else if(msg->th_opcode != TFTP_DATA) {
                    //iprintf("No data-block - ignore\r\n");
                    //return -1;
                    gp_co('i');
                    ETH_ERROR("TFTP: ignored unexpected response opcode %u\r\n", msg->th_opcode);
                    continue;
                }
                //iprintf("Received %u Port %u\r\n", msg->th_u.tu_block, uc_socket[sock].sremote_port);
                /*
                * If this block is out of sequence, we ignore it.
                * However, if we missed the first block, return
                * with an error.
                */
                if(msg->th_u.tu_block != (block + 1u)) {
                    // Is is prev. block again -> Ack was lost on remote side
                    if(msg->th_u.tu_block == block ) {
                        tftp_ack(block);
                        gp_co('r');
                        ETH_LOG(1, "TFTP: RX duplicate block %u, ACK repeated\r\n", block);
                    }else{
                        ETH_ERROR("TFTP: received block %u, expected block %u\r\n",
                                  msg->th_u.tu_block, block + 1u);
                        ETH_LOG(1, "TFTP: RX block %u, expected %u\r\n", msg->th_u.tu_block, block + 1u);
                        if(block == 0u){
                            error = true;
                            break; //return false;
                        }
                    }
                    continue;
                }
                // ignore a package when it's too big
                if(rcv_len<=(TFTP_BLOCKSIZE+4u)) {
                    done = ((uint16_t)(rcv_len - 4u) < TFTP_BLOCKSIZE);
                    // ack the block to remote
                    block++;
                    //msg->th_u.tu_block = block;
                    tftp_ack(block);
                    //bool store = false;
                    if(rcv_len > 4u) {
                        const uint16_t rx_data_len = rcv_len - 4u;
                        total_size += (uint32_t)rx_data_len;
                        //TFTP_DEBUG("TFTP-RX %d: %u Bytes ", block, (unsigned int)(rx_data_len));
                        memcpy(&block_buf[block_size],msg->th_data, rx_data_len);
#ifdef USE_CRC
                        //crc32=crc32_calc(crc32, msg->th_data, rx_data_len, crc32_table);
                        if (!dry_run) {
                            crc32=crc32_calc(crc32, &block_buf[block_size], rx_data_len, crc32_table);
                        }
#endif
                        block_size+=rx_data_len;
                        //store = ((block_size>=JD_BLOCKSIZE) || done);
                    }

                    // In the meanwhile write block to disk
                    if ((block_size>=RX_BUF_SIZE) || done) {
                        uint16_t nr_blocks = RX_BUF_SIZE / JD_BLOCKSIZE;
                        if(done) {
                            nr_blocks = block_size / JD_BLOCKSIZE;
                            if ((block_size % JD_BLOCKSIZE)!=0u) {
                                nr_blocks++;
                            }
                        }
                        if (!dry_run) {
                            result = jd_blockwrite(&myfcb, block_buf, nr_blocks);
                            if(result!=0u) {
                                error=true;
                                ETH_ERROR("TFTP: JADOS failed to write received data (error %u)\r\n", result);
                                ETH_LOG(1, "TFTP: JADOS write error %u\r\n", result);
                                break;
                            }
                        }
                        TFTP_DEBUG("disk write: 0x%X %u blocks, remaining: %u\r\n", result, nr_blocks, block_size);
                        block_size -= min(RX_BUF_SIZE,block_size);
                        gp_co('.');
                        assert(block_size==0u);
                    }else{
                        //TFTP_DEBUG("Append %u\r\n",block_size);
                    }
                }
            }
        } while(!done);
        free(block_buf); block_buf=NULL;
    }
    udp_tx_flush();
    close_socket_udp(UDP_SOCK);
    if (file_opened) {
        jd_close(&myfcb);
    }
    if (!error && fnvalid) {
        const uint32_t duration_ms = tftp_measurement_elapsed_ms(&measurement);
        const uint32_t kib_per_sec = tftp_rate_kib_per_sec(total_size, duration_ms);
        iprintf("\r\nDuration for %lu Bytes: %lu ms with %lu KiB/s\r\n",
                (unsigned long)total_size, (unsigned long)duration_ms, (unsigned long)kib_per_sec);
        ETH_LOG(1, "TFTP: RX done, %lu bytes, %lu ms\r\n",
                (unsigned long)total_size, (unsigned long)duration_ms);
#ifdef USE_CRC
        if (!dry_run) {
            iprintf("\rCRC32: 0x%08X  \r\n",(unsigned int)crc32);
        }
#endif
    }
    //iprintf("\ndone with %u\n",error);
    ETH_LOG(1, "TFTP: RX end, error %u\r\n", error);
    return !error;
}

bool __attribute__((optimize("-O3"))) tftp_transm_int(const unsigned long remote_ip, const uint16_t remote_port, const uint16_t local_port, const char* const p_file_name, const bool server, const bool use_rtc_timing, const uchar *const remote_mac)
{
    unsigned short block = 0u;
    bool error = false;

    if (server && remote_mac == NULL) {
        ETH_ERROR("TFTP: server transfer has no peer MAC address\r\n");
        return false;
    }
    bool done = false;

    const bool fnvalid = fn_valid(p_file_name);

    jdfcb_t myfcb={0u};
    jdfile_info_t info __attribute__ ((aligned (4))) = {0u};
    uint8_t result = 0xFFu;
    bool fcb_filled = false;
    bool fcb_closed = false;
    bool source_file_error = false;
    if(fnvalid) {
        result = jd_fillfcb(&myfcb,p_file_name);
        if(result!=0) {
            ETH_ERROR("TFTP: JADOS could not open source file '%s' (error %u)\r\n",
                      p_file_name, result);
            source_file_error = true;
        }else{
            fcb_filled = true;
            result = jd_fileinfo(&myfcb, &info);
            if (result != 0u) {
                ETH_ERROR("TFTP: JADOS could not read source file information for '%s' (error %u)\r\n",
                          p_file_name, result);
                source_file_error = true;
            }else{
                iprintf("\r\nFileinfo-Result: 0x%X length: %u date:0x%lX, att:0x%X\r\n",
                        result, (unsigned int)info.length, info.date, info.attribute);
            }
        }
    }

    //Port in Anwendungstabelle eintragen für eingehende TFTP Daten!
    SOCKET_SETUP(UDP_SOCK, SOCKET_UDP, local_port, FLAG_PASSIVE_OPEN);
    const uint16_t socket_error = open_socket_udp(UDP_SOCK, remote_ip, remote_port);
    if(socket_error != 0u) {
        ETH_ERROR("TFTP: cannot open UDP socket (error 0x%04X)\r\n", socket_error);
        if (fcb_filled) {
            jd_close(&myfcb);
            fcb_closed = true;
        }
        return false;
    }
    if (server) {
        memcpy(uc_socket[UDP_SOCK].sremote_mac, remote_mac,
               sizeof(uc_socket[UDP_SOCK].sremote_mac));
    }
    if (!server) {
        uc_socket[UDP_SOCK].udp_remote_port_mode = UDP_REMOTE_PORT_FIRST;
    }
    if (!fnvalid) {
        tftp_error(16u,"Invalid file name");
        ETH_ERROR("TFTP: invalid source file name '%s'\r\n", p_file_name);
        error = true;
    }else if (source_file_error) {
        if (server) {
            tftp_error(1u, "Source file unavailable");
        }
        error = true;
    }else if (result==0u) {
        // TFTP_TX_HEADROOM in front of the file data: DATA packets are sent in place (tftp_data_inplace)
        char * const p_alloc = malloc(info.length + TFTP_TX_HEADROOM);
        if (p_alloc == NULL) {
            ETH_ERROR("TFTP: not enough memory for source file buffer (%lu bytes)\r\n",
                      (unsigned long)(info.length + TFTP_TX_HEADROOM));
            jd_close(&myfcb);
            fcb_closed = true;
            close_socket_udp(UDP_SOCK);
            return false;
        }
        char * const p_buf = p_alloc + TFTP_TX_HEADROOM;
        iprintf("Buffer @0x%X\n",(unsigned int)p_buf);

        result = jd_fileload(&myfcb, p_buf);
        jd_close(&myfcb);
        fcb_closed = true;
        //p_buf[100]=0;
        //iprintf("Fileread-Result: 0x%X\r\n%s\r\n",result, p_buf);
        if (result!=0) {
            ETH_ERROR("TFTP: JADOS could not read source file '%s' (error %u)\r\n",
                      p_file_name, result);
            free(p_alloc);
            close_socket_udp(UDP_SOCK);
            return false;
        }

        const tftp_measurement_t measurement = tftp_measurement_start(use_rtc_timing);
        const char* p_fn_temp = p_file_name;
        if(p_fn_temp[1]==':') {
            p_fn_temp = &p_file_name[2];
        }
        // lock step: block "block" (length cur_len, at p_buf[total_size]) is outstanding until its ACK.
        // Client: block 0 = WRQ (answered with ACK 0). total_size counts acknowledged bytes.
        uint32_t total_size = 0u;
        size_t cur_len = 0u;
        bool last = false;
        if(server) {
            block = 1u;
            cur_len = (size_t)min((info.length - total_size),TFTP_BLOCKSIZE);
            last = (cur_len < TFTP_BLOCKSIZE);
            tftp_data_inplace(block,&p_buf[total_size],cur_len);
        }else{
            block = 0u;
            tftp_message(TFTP_WRQ, (const char *)p_fn_temp, (const char *)"octet");
        }

        uint8_t retries = 0u;
        // retransmission deadline: set when the outstanding packet is (re)sent, not by ignored packets
        const clock_t rto = ((clock_t)5000u * CLOCKS_PER_SEC)/1000u;
        clock_t sent_at = _times(NULL);
        do {
            bool data_ready = false;
            do {
                const uint16_t res=poll_net();
                if((res&0xff00)==EVENT_UDP_DATARECEIVED) {
                    data_ready=true;
                    break;
                }
            }while((clock_t)(_times(NULL)-sent_at)<rto);
            if (!data_ready) {
                if (++retries > TFTP_RETRIES) {
                    ETH_ERROR("TFTP: transmit timed out waiting for ACK of block %u after %u retries\r\n",
                              block, TFTP_RETRIES);
                    error = true;
                    break;
                }
                gp_co('r');
                ETH_ERROR("TFTP: ACK timeout for block %u; retry %u/%u\r\n",
                          block, retries, TFTP_RETRIES);
                // retransmit the outstanding packet (DATA: headers are still in place)
                if (block == 0u) {
                    tftp_message(TFTP_WRQ, (const char *)p_fn_temp, (const char *)"octet");
                }else{
                    tftp_data_inplace(block,&p_buf[total_size],cur_len);
                }
                sent_at = _times(NULL);
                continue;
            }

            TFTPHDR  *msg = (TFTPHDR *)rcv_buf;
            if((rcv_len >= 4u) && (msg->th_opcode == TFTP_ERROR)) {
                if(!server) {
                    iprintf("TFTP-Error %u: '%s'\n", msg->th_u.tu_code, msg->th_data);
                }else{
                    iprintf("TFTP-Error %u\n", msg->th_u.tu_code);
                }
                ETH_LOG(1, "TFTP: TX error packet %u\r\n", msg->th_u.tu_code);
                error=true;
                break;
            }
            if((rcv_len < 4u) || (msg->th_opcode != TFTP_ACK)) {
                TFTP_DEBUG("No matching ack - ignore\r\n");
                gp_co('i');
                ETH_ERROR("TFTP: ignored invalid ACK packet (opcode %u, length %u)\r\n",
                          (rcv_len >= 2u) ? msg->th_opcode : 0u, rcv_len);
                continue;
            }
            if (msg->th_u.tu_block != block) {
                // Ignore a duplicate ACK of the previous block to avoid retransmitting twice.
                if ((block == 0u) || (msg->th_u.tu_block != (uint16_t)(block - 1u))) {
                    ETH_ERROR("TFTP: ignored ACK for unexpected block %u (waiting for %u)\r\n",
                              msg->th_u.tu_block, block);
                }
                continue;
            }
            retries = 0u;
            if (block != 0u) {
                total_size += (uint32_t)cur_len;      // block acknowledged
            }
            if (last) {
                done = true;                          // ACK of the last block received
                break;
            }
            block++;
            cur_len = (size_t)min((info.length - total_size),TFTP_BLOCKSIZE);
            last = (cur_len < TFTP_BLOCKSIZE);        // a file of n*512 bytes ends with an empty block
            tftp_data_inplace(block,&p_buf[total_size],cur_len);
            sent_at = _times(NULL);
            TFTP_DEBUG("TFTP-TX %d: %u Bytes, total_size: %u %u\r\n", block, (unsigned int)(cur_len), total_size, info.length);
        } while(!done);

        // the last DATA packet is sent from p_buf: free it only when the MAC has finished reading it
        if (udp_tx_flush()) {
            free(p_alloc);
        }else{
            ETH_ERROR("TFTP: Ethernet TX timed out; retaining file buffer while DMA may still use it\r\n");
        }
        if (!error) {
            const uint32_t duration_ms = tftp_measurement_elapsed_ms(&measurement);
            const uint32_t kib_per_sec = tftp_rate_kib_per_sec(total_size, duration_ms);
            iprintf("\r\nDuration for %lu Bytes: %lu ms with %lu KiB/s\r\n",
                    (unsigned long)total_size, (unsigned long)duration_ms, (unsigned long)kib_per_sec);
            ETH_LOG(1, "TFTP: TX done, %lu bytes, %lu ms\r\n",
                    (unsigned long)total_size, (unsigned long)duration_ms);
        }

    }else{
        tftp_error(16u,"Invalid file name");
        ETH_ERROR("TFTP: invalid source file name '%s'\r\n", p_file_name);
        error=true;
    }
    if (fcb_filled && !fcb_closed) {
        jd_close(&myfcb);
    }
    udp_tx_flush();
    close_socket_udp(UDP_SOCK);
    return !error;
}

bool check_wr_rd_command(const char* const p_buf, char* const p_filename, const size_t buffer_size) {
    const size_t name_len = strnlen(p_buf, buffer_size);
    bool success = false;
    if(name_len < buffer_size) {
        if (strcmp(&p_buf[name_len+1u],"octet")!=0) {
            puts("TFTP: unsupported transfer mode; only octet is supported");
            success = false;
        }else{
            strcpy(p_filename, p_buf);
            success = true;
        }
    }else{
        iprintf("TFTP: file name too long (%u bytes; maximum %u)\r\n",
                (unsigned int)name_len, (unsigned int)buffer_size - 1u);
        success = false;
    }
    return success;
}

bool TftpServer(const bool dry_run, const bool use_rtc_timing)
{
    bool success = false;
    //SOCKET_SETUP(UDP_SOCK, SOCKET_UDP, TFTP_CLIENT_PORT, FLAG_PASSIVE_OPEN);
    SOCKET_SETUP(UDP_SERVER_SOCK, SOCKET_UDP, TFTP_CLIENT_PORT, FLAG_PASSIVE_OPEN);
    uint16_t res = open_socket_udp(UDP_SERVER_SOCK, 0xffffffff, TFTP_SERVER_PORT);
    if(res!=0) {
        ETH_ERROR("TFTP: cannot start server UDP socket (error 0x%04X)\r\n",res);
        return 0;
    }
    uc_socket[UDP_SERVER_SOCK].udp_remote_port_mode = UDP_REMOTE_PORT_ANY;
    char ch=0;
    do {

        //bool data_ready = false;
        uint32_t remote_ip=0;
        uint16_t remote_port=0;
        uchar remote_mac[sizeof(uc_socket[UDP_SERVER_SOCK].sremote_mac)];
        do {
            res=poll_net();
            if((res&0xff00)==EVENT_UDP_DATARECEIVED) {
                const uchar sock = res & 0xffu;
                if (sock != UDP_SERVER_SOCK) {
                    continue;
                }
                remote_port = uc_socket[sock].sremote_port;
                remote_ip   = uc_socket[sock].sremote_ip;
                memcpy(remote_mac, uc_socket[sock].sremote_mac, sizeof(remote_mac));
                //iprintf("Event: 0x%04X socket:%u 0x%08X Port:%u\n",res,sock,uc_socket[sock].sremote_ip,uc_socket[sock].sremote_port);
                //data_ready=true;
                break;
            }
            if(gp_csts()) {
                ch=gp_ci();
            }
        }while(ch!='x');
        if(ch=='x') {
            break;
        }
        TFTPHDR  *msg = (TFTPHDR *)rcv_buf;
        char filename[128]={0};
        TFTP_DEBUG("Request: %u, payload %s\n",msg->th_opcode, msg->th_u.tu_stuff);
        {
            switch(msg->th_opcode) {
                case TFTP_RRQ:
                    // client read-request (server -> client transfer)
                    //success = tftp_server_rrq(filename, remote_ip, remote_port);
                    if (check_wr_rd_command(msg->th_u.tu_stuff, filename, sizeof(filename))) {
                        iprintf("Transmit '%s'",filename);
                        success = tftp_transm_int(remote_ip, remote_port, TFTP_CLIENT_PORT, filename, true, use_rtc_timing, remote_mac);
                    }else{
                        success=false;
                    }
                    break;
                case TFTP_WRQ:
                    // client write-request (client -> server transfer)
                    //success = tftp_server_wrq(filename, remote_ip, remote_port, dry_run);
                    if (check_wr_rd_command(msg->th_u.tu_stuff, filename, sizeof(filename))) {
                        iprintf("Receive '%s'",filename);
                        success = tftp_recv_int(remote_ip, remote_port, TFTP_CLIENT_PORT, filename, true, dry_run, use_rtc_timing, remote_mac);
                    }
                    break;
                default:
                    ETH_ERROR("TFTP: ignored unsupported server request opcode %u\r\n", msg->th_opcode);
                    break;
            }
        }
    }while(1);

    return success;
}
