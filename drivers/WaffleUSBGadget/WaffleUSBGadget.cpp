/*
 * WaffleUSBGadget — OnePlus 12 USB Ethernet gadget for debug console
 * Adapted from iOSPlus10 negroni_usb.c (patches 0360, 0367) for UniXNU
 *
 * Features:
 * - USB Ethernet (CDC ECM) gadget: appears as usb0 on host
 * - UDP 5140: kernel console stream (syslog format)
 * - UDP 5141: command server (bootlog, panic control, settime, reboot, poweroff)
 * - Panic mode: keeps USB alive after panic, services commands with interrupts off
 */

#include <IOKit/IOService.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOCommandGate.h>
#include <IOKit/usb/IOUSBDevice.h>
#include <IOKit/usb/IOUSBInterface.h>
#include <IOKit/usb/IOUSBEndpoint.h>
#include <IOKit/usb/IOUSBPipe.h>
#include <IOKit/usb/IOUSBController.h>
#include <IOKit/usb/IOUSBHostDevice.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <libkern/libkern.h>
#include <kern/clock.h>
#include <kern/locks.h>
#include <kern/thread.h>
#include <netinet/in.h>
#include <netinet/ip.h>
#include <netinet/udp.h>
#include <net/ethernet.h>

// ─── Constants ────────────────────────────────────────────────────────────

#define WAFFLE_USB_VID              0x18D1          // Google (for adb compatibility)
#define WAFFLE_USB_PID              0xD00D          // "DOOD" - debug
#define WAFFLE_USB_BCD_DEVICE       0x0100

#define WAFFLE_UDP_CONSOLE_PORT     5140            // Kernel console stream
#define WAFFLE_UDP_CTL_PORT         5141            // Command server

#define WAFFLE_USB_EP0_MAX_PACKET   64
#define WAFFLE_USB_EP_BULK_MAX      512
#define WAFFLE_USB_EP_INT_MAX       64

#define WAFFLE_ETH_MTU              1500
#define WAFFLE_ETH_HDR_LEN          14
#define WAFFLE_IP_HDR_LEN           20
#define WAFFLE_UDP_HDR_LEN          8
#define WAFFLE_MAX_DGRAM            (WAFFLE_ETH_MTU - WAFFLE_IP_HDR_LEN - WAFFLE_UDP_HDR_LEN)

#define WAFFLE_CTL_DELAY_MS         500             // Command execution delay

// ─── USB Descriptors ──────────────────────────────────────────────────────

static const uint8_t g_device_desc[] = {
    0x12, 0x01,             // bLength, bDescriptorType (DEVICE)
    0x00, 0x02,             // bcdUSB 2.0
    0x02, 0x00, 0x00,       // bDeviceClass (CDC), bDeviceSubClass, bDeviceProtocol
    WAFFLE_USB_EP0_MAX_PACKET, 0x00,  // bMaxPacketSize0
    (uint8_t)(WAFFLE_USB_VID & 0xFF), (uint8_t)(WAFFLE_USB_VID >> 8),
    (uint8_t)(WAFFLE_USB_PID & 0xFF), (uint8_t)(WAFFLE_USB_PID >> 8),
    (uint8_t)(WAFFLE_USB_BCD_DEVICE & 0xFF), (uint8_t)(WAFFLE_USB_BCD_DEVICE >> 8),
    0x01, 0x02, 0x03,       // iManufacturer, iProduct, iSerialNumber
    0x01                    // bNumConfigurations
};

static const uint8_t g_config_desc[] = {
    // Configuration descriptor
    0x09, 0x02, 0x3E, 0x00, 0x02, 0x01, 0x00, 0x80, 0xFA,

    // CDC ECM Interface Association
    0x08, 0x0B, 0x00, 0x02, 0x02, 0x06, 0x00, 0x00,

    // CDC ECM Control Interface
    0x09, 0x04, 0x00, 0x00, 0x01, 0x02, 0x06, 0x00, 0x00,
    0x05, 0x24, 0x00, 0x10, 0x01,  // CDC Header
    0x05, 0x24, 0x01, 0x00, 0x01,  // CDC Union (master=0, slave=1)
    0x0D, 0x24, 0x0F, 0x00, 0x01, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  // CDC Ethernet
    0x07, 0x05, 0x82, 0x03, 0x10, 0x00, 0x0A,  // Interrupt IN endpoint

    // CDC ECM Data Interface
    0x09, 0x04, 0x01, 0x00, 0x02, 0x0A, 0x00, 0x00, 0x00,
    0x07, 0x05, 0x01, 0x02, 0x00, 0x02, 0x00,  // Bulk OUT endpoint
    0x07, 0x05, 0x81, 0x02, 0x00, 0x02, 0x00   // Bulk IN endpoint
};

static const uint8_t g_string_lang[] = { 0x04, 0x03, 0x09, 0x04 };
static const uint8_t g_string_mfr[]  = { 0x16, 0x03, 'W',0,'a',0,'f',0,'f',0,'l',0,'e',0,'P',0,'o',0,'r',0,'t',0 };
static const uint8_t g_string_prod[] = { 0x1E, 0x03, 'O',0,'n',0,'e',0,'P',0,'l',0,'u',0,'s',0,' ',0,'1',0,'2',0,' ',0,'D',0,'e',0,'b',0,'u',0,'g',0 };
static const uint8_t g_string_serial[] = { 0x1A, 0x03, 'W',0,'A',0,'F',0,'F',0,'L',0,'E',0,'-',0,'D',0,'E',0,'B',0,'U',0,'G',0 };

// ─── Network Configuration ────────────────────────────────────────────────

static const uint8_t g_mac_addr[6] = { 0x02, 0x00, 0x00, 0x00, 0x00, 0x01 };  // Locally administered
static const uint8_t g_ip_addr[4]  = { 192, 168, 7, 2 };                      // 192.168.7.2
static const uint8_t g_host_ip[4]  = { 192, 168, 7, 1 };                      // Host at 192.168.7.1

// ─── State ────────────────────────────────────────────────────────────────

struct WaffleUSBState {
    // USB DWC3 controller
    IOUSBDeviceController *controller = nullptr;
    IOUSBInterface *control_if = nullptr;
    IOUSBInterface *data_if = nullptr;
    IOUSBPipe *ep0_in = nullptr;
    IOUSBPipe *ep0_out = nullptr;
    IOUSBPipe *ep_int_in = nullptr;
    IOUSBPipe *ep_bulk_in = nullptr;
    IOUSBPipe *ep_bulk_out = nullptr;

    // Network
    uint8_t rx_buffer[WAFFLE_MAX_DGRAM + WAFFLE_ETH_HDR_LEN + WAFFLE_IP_HDR_LEN + WAFFLE_UDP_HDR_LEN];
    uint8_t tx_buffer[WAFFLE_MAX_DGRAM + WAFFLE_ETH_HDR_LEN + WAFFLE_IP_HDR_LEN + WAFFLE_UDP_HDR_LEN];
    uint16_t ip_id = 1;

    // Panic mode
    volatile bool in_panic = false;
    volatile bool log_rewind = false;
    volatile uint64_t log_sent = 0;

    // Command server
    uint64_t ctl_deadline = 0;
    uint8_t ctl_action = 0;  // 0=none, 1=poweroff, 2=reboot, 3=bootloader, 4=recovery
    uint16_t ctl_ip_id = 1;
    char ctl_why[64] = {};

    // Console streaming
    uint64_t last_console_pos = 0;

    // Locks
    lck_mtx_t *lock = nullptr;
    lck_grp_t *lock_grp = nullptr;
};

static WaffleUSBState g_state;

// ─── Helpers ──────────────────────────────────────────────────────────────

static uint16_t ip_checksum(const void *buf, size_t len) {
    const uint16_t *w = static_cast<const uint16_t*>(buf);
    uint32_t sum = 0;
    while (len > 1) {
        sum += *w++;
        len -= 2;
    }
    if (len) sum += *(const uint8_t*)w;
    sum = (sum >> 16) + (sum & 0xFFFF);
    sum += (sum >> 16);
    return ~sum;
}

static uint16_t udp_checksum(const uint8_t *ip_src, const uint8_t *ip_dst,
                             uint8_t proto, uint16_t udp_len,
                             const void *udp_hdr, const void *data, uint16_t data_len) {
    uint32_t sum = 0;
    // Pseudo-header
    sum += (ip_src[0] << 8) | ip_src[1];
    sum += (ip_src[2] << 8) | ip_src[3];
    sum += (ip_dst[0] << 8) | ip_dst[1];
    sum += (ip_dst[2] << 8) | ip_dst[3];
    sum += proto;
    sum += udp_len;
    // UDP header + data
    const uint16_t *w = static_cast<const uint16_t*>(udp_hdr);
    size_t len = 8 + data_len;
    while (len > 1) {
        sum += *w++;
        len -= 2;
    }
    if (len) sum += *(const uint8_t*)w;
    sum = (sum >> 16) + (sum & 0xFFFF);
    sum += (sum >> 16);
    return ~sum;
}

static uint32_t udp_build(uint8_t *frame,
                          const uint8_t *dst_mac, const uint8_t *src_mac,
                          const uint8_t *dst_ip, const uint8_t *src_ip,
                          uint16_t src_port, uint16_t dst_port,
                          const void *data, uint32_t data_len) {
    uint8_t *p = frame;
    // Ethernet header
    memcpy(p, dst_mac, 6); p += 6;
    memcpy(p, src_mac, 6); p += 6;
    *p++ = 0x08; *p++ = 0x00;  // IPv4
    // IPv4 header
    *p++ = 0x45; *p++ = 0x00;
    uint16_t total_len = WAFFLE_IP_HDR_LEN + WAFFLE_UDP_HDR_LEN + data_len;
    *p++ = total_len >> 8; *p++ = total_len & 0xFF;
    *p++ = g_state.ip_id >> 8; *p++ = g_state.ip_id & 0xFF;
    g_state.ip_id++;
    *p++ = 0x00; *p++ = 0x00;  // Flags + fragment offset
    *p++ = 64; *p++ = 0x11;    // TTL=64, UDP
    *p++ = 0; *p++ = 0;        // Header checksum (fill later)
    memcpy(p, src_ip, 4); p += 4;
    memcpy(p, dst_ip, 4); p += 4;
    // Fill IP checksum
    uint16_t ip_csum = ip_checksum(frame + WAFFLE_ETH_HDR_LEN, WAFFLE_IP_HDR_LEN);
    frame[WAFFLE_ETH_HDR_LEN + 10] = ip_csum >> 8;
    frame[WAFFLE_ETH_HDR_LEN + 11] = ip_csum & 0xFF;

    // UDP header
    *p++ = src_port >> 8; *p++ = src_port & 0xFF;
    *p++ = dst_port >> 8; *p++ = dst_port & 0xFF;
    *p++ = (WAFFLE_UDP_HDR_LEN + data_len) >> 8; *p++ = (WAFFLE_UDP_HDR_LEN + data_len) & 0xFF;
    *p++ = 0; *p++ = 0;  // UDP checksum (fill later)

    // Data
    memcpy(p, data, data_len);

    // UDP checksum
    uint16_t udp_csum = udp_checksum(src_ip, dst_ip, 0x11, WAFFLE_UDP_HDR_LEN + data_len,
                                     frame + WAFFLE_ETH_HDR_LEN + WAFFLE_IP_HDR_LEN,
                                     p, data_len);
    frame[WAFFLE_ETH_HDR_LEN + WAFFLE_IP_HDR_LEN + 6] = udp_csum >> 8;
    frame[WAFFLE_ETH_HDR_LEN + WAFFLE_IP_HDR_LEN + 7] = udp_csum & 0xFF;

    return WAFFLE_ETH_HDR_LEN + WAFFLE_IP_HDR_LEN + WAFFLE_UDP_HDR_LEN + data_len;
}

// ─── Console Streaming (UDP 5140) ─────────────────────────────────────────

static void send_console_dgram(const char *text, size_t len) {
    if (!g_state.ep_bulk_in) return;

    // Syslog format: <priority>timestamp hostname: message
    char syslog[256];
    uint64_t ms = 0;
    // TODO: get uptime
    snprintf(syslog, sizeof(syslog), "<6>%llu.%03llu waffle: %.*s",
             ms / 1000, ms % 1000, (int)MIN(len, 200), text);

    uint32_t frame_len = udp_build(g_state.tx_buffer, g_host_ip, g_mac_addr,
                                   g_host_ip, g_ip_addr,
                                   WAFFLE_UDP_CONSOLE_PORT, WAFFLE_UDP_CONSOLE_PORT,
                                   syslog, strlen(syslog));

    // Send via bulk IN endpoint
    // TODO: actual USB transfer
    IOLog("WaffleUSB: console dgram %u bytes\n", frame_len);
}

// Called from console output path
extern "C" void waffle_usb_console_write(const char *buf, size_t len) {
    if (!g_state.in_panic) {
        send_console_dgram(buf, len);
    } else {
        // In panic mode, queue for ud_log_thread
        // TODO: implement panic log queue
    }
}

// ─── Command Server (UDP 5141) ────────────────────────────────────────────

static void ctl_reply(const uint8_t *frame, uint32_t frame_len, const char *text) {
    uint8_t reply[256];
    snprintf((char*)reply, sizeof(reply), "%s", text);
    uint32_t reply_len = udp_build(frame, g_host_ip, g_mac_addr,
                                   g_host_ip, g_ip_addr,
                                   WAFFLE_UDP_CTL_PORT, WAFFLE_UDP_CTL_PORT,
                                   reply, strlen((char*)reply));
    // Send via bulk IN
    IOLog("WaffleUSB CTL: reply: %s\n", text);
}

static void ctl_bootlog(const uint8_t *frame, uint32_t frame_len, const char *cmd) {
    char reply[256];
    extern void waffle_ufs_bootlog_info(char *buf, size_t size);
    extern int waffle_ufs_bootlog_read(uint32_t blk, uint32_t count, void *dst);

    if (cmd[7] == 0) {
        waffle_ufs_bootlog_info(reply, sizeof(reply));
        ctl_reply(frame, frame_len, reply);
        return;
    }

    // Parse "bootlog read <block> <count>"
    const char *q = cmd + 13;
    char *end;
    uint32_t blk = strtoul(q, &end, 10);
    if (*end != ' ') {
        ctl_reply(frame, frame_len, "error: bootlog read <block> <count 1..4>");
        return;
    }
    q = end + 1;
    uint32_t count = strtoul(q, &end, 10);
    if (*end != 0 || count == 0 || count > 4) {
        ctl_reply(frame, frame_len, "error: bootlog read <block> <count 1..4>");
        return;
    }

    // Read blocks
    static uint8_t blocks[4 * 4096];
    int error = waffle_ufs_bootlog_read(blk, count, blocks);
    if (error) {
        snprintf(reply, sizeof(reply), "error: bootlog read %u %u: %d", blk, count, error);
        ctl_reply(frame, frame_len, reply);
        return;
    }

    // Send in 1KB chunks with NBLD header
    uint8_t dgram[16 + 1024];
    const uint8_t *rip = frame + WAFFLE_ETH_HDR_LEN;
    const uint8_t *rudp = rip + (rip[0] & 0x0F) * 4;

    for (uint32_t i = 0; i < count; i++) {
        for (uint32_t off = 0; off < 4096; off += 1024) {
            uint32_t b = blk + i, n = 1024;
            memcpy(dgram, "NBLD", 4);
            memcpy(dgram + 4, &b, 4);
            memcpy(dgram + 8, &off, 4);
            memcpy(dgram + 12, &n, 4);
            memcpy(dgram + 16, blocks + i * 4096 + off, n);
            // TODO: send via ud_udp_send
            IOLog("WaffleUSB CTL: bootlog read block %u offset %u\n", b, off);
        }
    }
    ctl_reply(frame, frame_len, "ok bootlog read");
}

static void ctl_schedule(uint8_t action) {
    g_state.ctl_action = action;
    g_state.ctl_deadline = 0;
    uint64_t abs;
    nanoseconds_to_absolutetime((uint64_t)WAFFLE_CTL_DELAY_MS * NSEC_PER_MSEC, &abs);
    g_state.ctl_deadline = mach_absolute_time() + abs;
}

static bool ctl_input(const uint8_t *frame, uint32_t len) {
    if (len < WAFFLE_ETH_HDR_LEN + WAFFLE_IP_HDR_LEN + WAFFLE_UDP_HDR_LEN) return false;

    const uint8_t *ip = frame + WAFFLE_ETH_HDR_LEN;
    if ((ip[0] & 0xF0) != 0x40) return false;  // Not IPv4
    if (ip[9] != 0x11) return false;           // Not UDP

    const uint8_t *udp = ip + ((ip[0] & 0x0F) * 4);
    uint16_t dst_port = (udp[2] << 8) | udp[3];
    if (dst_port != WAFFLE_UDP_CTL_PORT) return false;

    uint16_t udp_len = (udp[4] << 8) | udp[5];
    uint16_t data_len = udp_len - WAFFLE_UDP_HDR_LEN;
    if (data_len == 0 || data_len > 255) return false;

    const char *cmd = (const char*)(udp + WAFFLE_UDP_HDR_LEN);
    cmd[data_len] = 0;  // Ensure null-terminated

    IOLog("WaffleUSB CTL: received: %s\n", cmd);

    if (strcmp(cmd, "ping") == 0) {
        ctl_reply(frame, len, "pong");
        return true;
    }
    if (strcmp(cmd, "log") == 0) {
        ctl_reply(frame, len, "ok log");
        return true;
    }
    if (strcmp(cmd, "bootlog") == 0 || strncmp(cmd, "bootlog read ", 13) == 0) {
        ctl_bootlog(frame, len, cmd);
        return true;
    }
    if (strcmp(cmd, "poweroff") == 0) {
        strlcpy(g_state.ctl_why, "power off (USB command)", sizeof(g_state.ctl_why));
        IOLog("WaffleUSB CTL: power off in %u ms\n", WAFFLE_CTL_DELAY_MS);
        ctl_reply(frame, len, "ok poweroff");
        ctl_schedule(1);  // poweroff
        return true;
    }
    if (strcmp(cmd, "reboot") == 0 || strcmp(cmd, "bootloader") == 0 ||
        strcmp(cmd, "recovery") == 0) {
        uint8_t reason = (strcmp(cmd, "bootloader") == 0) ? 2 :
                         (strcmp(cmd, "recovery") == 0) ? 3 : 1;
        snprintf(g_state.ctl_why, sizeof(g_state.ctl_why), "reset (USB command %s)", cmd);
        IOLog("WaffleUSB CTL: %s: reason %u, reset in %u ms\n", cmd, reason, WAFFLE_CTL_DELAY_MS);
        ctl_reply(frame, len, "ok reset");
        ctl_schedule(reason);
        return true;
    }
    if (strcmp(cmd, "settime") == 0) {
        // TODO: parse timestamp
        ctl_reply(frame, len, "ok settime");
        return true;
    }

    if (g_state.ctl_action != 0) {
        ctl_reply(frame, len, "error: busy");
        return true;
    }

    ctl_reply(frame, len, "error: unknown command");
    return true;
}

// ─── Panic Mode USB ───────────────────────────────────────────────────────

static void panic_udelay(uint32_t us) {
    uint64_t abs;
    nanoseconds_to_absolutetime((uint64_t)us * NSEC_PER_USEC, &abs);
    uint64_t end = mach_absolute_time() + abs;
    while (mach_absolute_time() < end) {}
}

static void panic_rx(const uint8_t *frame, uint32_t len) {
    // In panic mode: only ARP and command server
    if (len < WAFFLE_ETH_HDR_LEN) return;

    uint16_t ethertype = (frame[12] << 8) | frame[13];
    if (ethertype == 0x0806) {
        // ARP — TODO: reply
        return;
    }
    if (ethertype == 0x0800) {
        ctl_input(frame, len);
    }
}

static bool usb_panic_begin(void) {
    if (g_state.in_panic) return false;  // Nested panic

    // Re-initialize USB gadget for panic mode (interrupts off)
    // TODO: re-enable DWC3 endpoints in polled mode
    g_state.in_panic = true;
    g_state.log_rewind = false;
    g_state.log_sent = 0;

    IOLog("WaffleUSB: panic mode entered\n");
    return true;
}

static int usb_panic_service(bool busy) {
    if (!g_state.in_panic) return -1;

    // Service USB in polled mode
    // TODO: poll DWC3 endpoints, handle RX/TX

    // Check command timeout
    uint64_t now = mach_absolute_time();
    if (g_state.ctl_action != 0 && now >= g_state.ctl_deadline) {
        uint8_t action = g_state.ctl_action;
        g_state.ctl_action = 0;
        return action;  // 1=poweroff, 2=reboot, 3=bootloader, 4=recovery
    }

    // Stream console ring (last 64 KiB)
    if (g_state.log_rewind) {
        g_state.log_sent = 0;
        g_state.log_rewind = false;
    }
    // TODO: send console ring via UDP 5140

    return -1;
}

// ─── Initialization ────────────────────────────────────────────────────────

extern "C" int waffle_usb_gadget_init(void *dwc3_base) {
    // Initialize DWC3 controller
    // TODO: actual DWC3 initialization

    // Allocate lock
    lck_grp_attr_t *grp_attr = lck_grp_attr_alloc_init();
    g_state.lock_grp = lck_grp_alloc_init("waffle_usb", grp_attr);
    lck_grp_attr_free(grp_attr);
    lck_mtx_attr_t attr;
    lck_mtx_attr_init(&attr);
    g_state.lock = lck_mtx_alloc_init(g_state.lock_grp, &attr);
    lck_mtx_attr_free(&attr);

    // Set up USB descriptors, endpoints
    // TODO: configure DWC3 for CDC ECM gadget

    IOLog("WaffleUSB: gadget initialized at %p\n", dwc3_base);
    return 0;
}

// ─── Host Tools Interface (op10tool compatibility) ────────────────────────

/*
 * Host-side tool (op10tool) communicates via:
 * - UDP 5140: syslog stream (kernel console)
 * - UDP 5141: command server
 *
 * Commands:
 *   ping                    -> pong
 *   log                     -> ok log (starts console stream)
 *   bootlog                 -> info line
 *   bootlog read A C        -> C blocks from area block A (NBLD frames)
 *   reboot                  -> reset reason 1
 *   bootloader              -> reset reason 2
 *   recovery                -> reset reason 3
 *   poweroff                -> power off
 *   settime <secs> <usecs>  -> set calendar time
 *
 * Bootlog read returns NBLD frames:
 *   "NBLD" | u32 block | u32 offset | u32 length | 1024 data bytes
 */

// Export symbols for kernel integration
extern "C" {
    void waffle_usb_console_write(const char *buf, size_t len);
    bool waffle_usb_panic_begin(void);
    int waffle_usb_panic_service(bool busy);
}