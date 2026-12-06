/*
 * WaffleUfs — OnePlus 12 (waffle) UFS 4.0 Driver with Bootlog Persistence
 * SM8650 UFS controller, UFS 4.0 (2-lane HS-Gear 4), bootlog area at partition end
 * Adapted from iOSPlus10 negroni_ufs.c (patches 0367, 0360) for UniXNU
 */

#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOCommandPool.h>
#include <IOKit/IOCommandGate.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOInterruptEventSource.h>
#include <IOKit/IOUserClient.h>
#include <libkern/libkern.h>
#include <libkern/crypto/crc32.h>
#include <kern/clock.h>
#include <kern/locks.h>
#include <kern/thread.h>
#include <mach/mach_types.h>
#include <vm/vm_kern.h>

// ─── UFS Register Definitions (SM8650 UFS Controller) ────────────────────

#define UFS_BASE                  0x0A000000
#define UFS_SIZE                  0x00100000

// UFS Host Controller Registers (JESD220)
#define REG_HC_CAP                0x00
#define REG_HC_VER                0x04
#define REG_HC_DEV_CAP            0x08
#define REG_HC_PROD_CAP           0x0C
#define REG_HC_RPM_CAP            0x10
#define REG_HC_RPM_IDLE_CAP       0x14
#define REG_HC_RPM_ACTIVE_CAP     0x18
#define REG_HC_VS_CAP             0x1C
#define REG_HC_VS_INFO            0x20

#define REG_HC_CTRL               0x30
#define REG_HC_STATUS             0x34
#define REG_HC_ERR_STATUS         0x38
#define REG_HC_TEST               0x3C

#define REG_UTRLBA                0x40
#define REG_UTRLBAU               0x44
#define REG_UTRLDBR               0x48
#define REG_UTRLCLR               0x4C

#define REG_UTRLRSV               0x50
#define REG_UTRLRSVU              0x54

#define REG_UCDLBA                0x60
#define REG_UCDLBAU               0x64
#define REG_UCDLDBR               0x68
#define REG_UCDLCLR               0x6C

#define REG_UCDLRSV               0x70
#define REG_UCDLRSVU              0x74

#define REG_IS                    0x80
#define REG_IE                    0x84
#define REG_UTRLRDY               0x88
#define REG_UCDLRDY               0x8C

#define REG_HC_CAP2               0x90

// Command/Response
#define REG_UTP_CMD               0x100
#define REG_UTP_RESP              0x200

// UTP Command Descriptor
#define UTP_CMD_SIZE              32
#define UTP_RESP_SIZE             16
#define UTP_PRDT_SIZE             16

// UFS Commands
#define UFS_CMD_NOP               0x00
#define UFS_CMD_READ_10           0x28
#define UFS_CMD_WRITE_10          0x2A
#define UFS_CMD_SYNC_CACHE        0x35
#define UFS_CMD_READ_CAP_16       0x9E
#define UFS_CMD_REPORT_LUNS       0xA0
#define UFS_CMD_INQUIRY           0x12
#define UFS_CMD_MODE_SENSE_10     0x5A
#define UFS_CMD_MODE_SELECT_10    0x55
#define UFS_CMD_LOG_SENSE         0x4D
#define UFS_CMD_SECURITY_PROTOCOL_IN  0xA3
#define UFS_CMD_SECURITY_PROTOCOL_OUT 0xB5

// UFS Device Management
#define UFS_DME_GET               0x01
#define UFS_DME_SET               0x02
#define UFS_DME_PEER_GET          0x03
#define UFS_DME_PEER_SET          0x04

// UFS Attributes
#define ATTR_BOOT_LUN_EN          0x00
#define ATTR_CURRENT_POWER_MODE   0x02
#define ATTR_ACTIVE_ICC_LEVEL     0x03
#define ATTR_DEVICE_TYPE          0x10
#define ATTR_NUM_LU               0x11
#define ATTR_BOOT_LUN_ID          0x12
#define ATTR_PWR_ON_WP_EN         0x13
#define ATTR_ACTIVE_HPB_REGION    0x14
#define ATTR_HPB_REGION_SIZE      0x15
#define ATTR_HPB_MASTER_KEY       0x16

// ─── Bootlog Constants ──────────────────────────────────────────────────

#define WAFFLE_UFS_BLOCK_SIZE     4096
#define WAFFLE_LOG_RING_SIZE      (4 << 20)           // 4 MiB
#define WAFFLE_LOG_RING_BLOCKS    (1 + WAFFLE_LOG_RING_SIZE / WAFFLE_UFS_BLOCK_SIZE)  // 1025
#define WAFFLE_BOOTLOG_AREA_BLOCKS 9216               // 36 MiB
#define WAFFLE_BOOTLOG_FROM_END   28673               // area start = partition end - this
#define WAFFLE_BOOTLOG_SLOTS      8
#define WAFFLE_BOOTLOG_SLOT_BLOCKS WAFFLE_LOG_RING_BLOCKS
#define WAFFLE_BOOTLOG_VERSION    1
#define WAFFLE_BOOTLOG_HEARTBEAT_SECS 30
#define WAFFLE_BOOTLOG_EARLY_SECS 300
#define WAFFLE_BOOTLOG_LATE_SECS  5
#define WAFFLE_BOOTLOG_BUDGET_BYTES (256 << 10)
#define WAFFLE_BOOTLOG_BUDGET_SECS 10
#define WAFFLE_BOOTLOG_SLOW_SECS  10

enum BootLogState {
    NBL_RUNNING = 1,
    NBL_PANIC   = 2,
    NBL_HALT    = 3,
    NBL_RESTART = 4
};

#define NBL_F_SPRINGBOARD   0x1u
#define NBL_F_PANICLOG      0x2u

// ─── Structures ─────────────────────────────────────────────────────────

struct __attribute__((packed)) nbl_super {
    char    magic[8];          // "WAFLBOOT"
    uint32_t version;          // 1
    uint32_t slots;            // 8
    uint32_t slot_blocks;      // 1025
    uint32_t area_blocks;      // 9216
    uint32_t ring_size;        // 4 MiB
    uint32_t from_end;         // 28673
    uint32_t crc;              // CRC-32 of bytes before it
};

struct __attribute__((packed)) nbl_slot {
    char    magic[8];          // "WAFLBOOT"
    uint32_t version;          // 1
    uint32_t hdr_size;         // sizeof(nbl_slot)
    uint64_t boot;             // boot counter
    uint32_t state;            // NBL_RUNNING...
    uint32_t flags;            // NBL_F_*
    uint32_t ring_size;        // 4 MiB
    uint32_t flush_secs;       // flush interval
    uint64_t total;            // console bytes this boot
    uint64_t seq;              // flush count
    uint64_t start_cal;        // calendar at slot start
    uint64_t last_cal;         // calendar at last flush
    uint64_t last_up_ms;       // uptime at last flush (ms)
    uint64_t sb_up_ms;         // uptime when SpringBoard ran
    uint64_t end_up_ms;        // uptime at end
    char    uuid[40];          // kernel UUID
    char    kversion[256];     // kernel version
    char    bootargs[1024];    // boot-args
    char    pon[256];          // PMIC PON log summary
    char    end[256];          // end text
    uint32_t crc;              // CRC-32 of bytes 0..1927
};

struct UfsUtrd {
    uint32_t dword0;
    uint32_t dword1;
    uint32_t dword2;
    uint32_t dword3;
    uint32_t dword4;
    uint32_t dword5;
    uint32_t dword6;
    uint32_t dword7;
};

struct UfsUcd {
    uint32_t dword0;
    uint32_t dword1;
    uint32_t dword2;
    uint32_t dword3;
};

struct UfsPrdt {
    uint64_t base_addr;
    uint32_t reserved;
    uint32_t size;
};

// ─── Global State ────────────────────────────────────────────────────────

static char g_console_ring[WAFFLE_LOG_RING_SIZE];
static _Atomic(uint64_t) g_console_total{0};
static uint64_t g_console_flushed = 0;
static bool g_log_running = false;

static struct {
    bool ok = false;
    volatile bool panic = false;
    uint64_t lo = 0;
    uint64_t hfs_end = 0;
    uint32_t slot = 0;
    uint64_t last_write = 0;
    nbl_slot hdr = {};
} g_bootlog;

static lck_mtx_t *g_ufs_lock = nullptr;
static thread_t g_log_thread = nullptr;

static struct {
    // UFS Controller
    uint32_t ufs_base;
    uint32_t ufs_size;
    
    // Command/Response queues
    IOBufferMemoryDescriptor *utrd_desc;
    IOBufferMemoryDescriptor *ucd_desc;
    IOBufferMemoryDescriptor *prdt_desc;
    UfsUtrd *utrd;
    UfsUcd *ucd;
    UfsPrdt *prdt;
    
    // Device info
    uint32_t block_size;
    uint64_t total_blocks;
    uint8_t num_lu;
    
    // Partition info (userdata)
    uint64_t partition_first_block;
    uint64_t partition_nblocks;
    bool partition_ready;
    
    // Lock
    lck_mtx_t *lock;
    
    // Workloop
    IOWorkLoop *workloop;
    IOCommandGate *cmd_gate;
    IOInterruptEventSource *interrupt;
    
    // Initialized
    bool initialized;
} g_ufs = {};

// ─── Forward Declarations ──────────────────────────────────────────────

extern "C" void waffle_ufs_init(void);
extern "C" void waffle_ufs_shutdown(void);
extern "C" int waffle_ufs_read_blocks(uint64_t lba, uint32_t count, void *dst);
extern "C" int waffle_ufs_write_blocks(uint64_t lba, uint32_t count, const void *src);
extern "C" int waffle_ufs_sync_cache(void);
extern "C" int waffle_ufs_bootlog_init(uint64_t partition_first_block, uint64_t partition_nblocks);
extern "C" int waffle_ufs_bootlog_read(uint32_t blk, uint32_t count, void *dst);
extern "C" void waffle_ufs_bootlog_info(char *buf, size_t size);
extern "C" void waffle_ufs_write_console(const char *buf, size_t len);
extern "C" void waffle_ufs_panic(const char *text, size_t len);
extern "C" void waffle_ufs_end(uint32_t kind, const char *why);

// ─── Helpers ────────────────────────────────────────────────────────────

static inline uint32_t ufs_read_reg(uint32_t reg) {
    return *(volatile uint32_t*)(g_ufs.ufs_base + reg);
}

static inline void ufs_write_reg(uint32_t reg, uint32_t val) {
    *(volatile uint32_t*)(g_ufs.ufs_base + reg) = val;
}

static inline uint32_t nbl_crc32(const void *buf, size_t n) {
    return crc32(buf, n);
}

static uint64_t nbl_uptime_ms(void) {
    uint64_t ns;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns / NSEC_PER_MSEC;
}

static uint64_t nbl_slot_base(uint32_t slot) {
    return g_bootlog.lo + 1 + (uint64_t)slot * WAFFLE_BOOTLOG_SLOT_BLOCKS;
}

static bool nbl_slot_valid(const nbl_slot *h) {
    return memcmp(h->magic, "WAFLBOOT", 8) == 0 &&
           h->version == WAFFLE_BOOTLOG_VERSION &&
           h->hdr_size == sizeof(nbl_slot) &&
           h->crc == nbl_crc32(h, offsetof(nbl_slot, crc));
}

static const char *nbl_state_name(uint32_t state) {
    switch (state) {
        case NBL_RUNNING: return "running";
        case NBL_PANIC:   return "panic";
        case NBL_HALT:    return "halt";
        case NBL_RESTART: return "restart";
        default:          return "?";
    }
}

static inline bool nbl_core_in_partition(uint64_t first, uint64_t nblocks, uint64_t lba, uint32_t count) {
    return nblocks != 0 && count != 0 && lba >= first && lba - first < nblocks &&
           count <= nblocks - (lba - first) && lba + count - 1 <= 0xffffffffull;
}

static inline bool nbl_core_in_window(uint64_t lo, uint64_t hi, uint64_t lba, uint32_t count) {
    return hi != 0 && hi > lo && count != 0 && lba >= lo && count <= hi - lo && lba <= hi - count;
}

// ─── UFS Command Execution ──────────────────────────────────────────────

static int ufs_send_command(uint8_t *cdb, uint32_t cdb_len, void *data, uint32_t data_len, bool write) {
    if (!g_ufs.initialized) return ENXIO;
    
    lck_mtx_lock(g_ufs.lock);
    
    // Build UTRD
    UfsUtrd *utrd = &g_ufs.utrd[0];
    utrd->dword0 = (cdb_len << 16) | (write ? 0x80000000 : 0) | 0x00000001;  // Command, direction, LUN=0
    utrd->dword1 = data_len;
    utrd->dword2 = (uint32_t)(uint64_t)g_ufs.prdt;  // PRDT address
    utrd->dword3 = 1;  // PRDT count
    utrd->dword4 = 0;
    utrd->dword5 = 0;
    utrd->dword6 = 0;
    utrd->dword7 = 0;
    
    // Copy CDB
    memcpy(&utrd->dword4, cdb, cdb_len);
    
    // Build PRDT if data transfer
    if (data && data_len > 0) {
        UfsPrdt *prdt = g_ufs.prdt;
        prdt->base_addr = (uint64_t)(uintptr_t)data;
        prdt->reserved = 0;
        prdt->size = data_len;
    }
    
    // Build UCD
    UfsUcd *ucd = &g_ufs.ucd[0];
    ucd->dword0 = 0;
    ucd->dword1 = 0;
    ucd->dword2 = 0;
    ucd->dword3 = 0;
    
    // Ring doorbell
    ufs_write_reg(REG_UTRLDBR, 1);
    
    // Wait for completion
    uint64_t deadline;
    nanoseconds_to_absolutetime(10 * NSEC_PER_SEC, &deadline);
    deadline += mach_absolute_time();
    
    int error = 0;
    while (true) {
        uint32_t is = ufs_read_reg(REG_IS);
        if (is & 0x1) {  // UTRD complete
            ufs_write_reg(REG_IS, 0x1);
            break;
        }
        if (mach_absolute_time() > deadline) {
            error = ETIMEDOUT;
            ufs_write_reg(REG_UTRLCLR, ~1u);
            break;
        }
    }
    
    // Check response
    if (!error) {
        UfsUcd *resp = &g_ufs.ucd[0];
        if (resp->dword0 & 0xFF) {  // Response code
            error = EIO;
        }
    }
    
    lck_mtx_unlock(g_ufs.lock);
    return error;
}

// ─── UFS READ/WRITE ─────────────────────────────────────────────────────

static int ufs_read_blocks_internal(uint64_t lba, uint32_t count, void *dst) {
    if (count == 0) return 0;
    if (count > 65535) return EINVAL;
    
    uint8_t cdb[16] = {0};
    cdb[0] = UFS_CMD_READ_10;
    cdb[2] = (lba >> 24) & 0xFF;
    cdb[3] = (lba >> 16) & 0xFF;
    cdb[4] = (lba >> 8) & 0xFF;
    cdb[5] = lba & 0xFF;
    cdb[7] = (count >> 8) & 0xFF;
    cdb[8] = count & 0xFF;
    
    return ufs_send_command(cdb, 10, dst, count * g_ufs.block_size, false);
}

static int ufs_write_blocks_internal(uint64_t lba, uint32_t count, const void *src) {
    if (count == 0) return 0;
    if (count > 65535) return EINVAL;
    
    uint8_t cdb[16] = {0};
    cdb[0] = UFS_CMD_WRITE_10;
    cdb[2] = (lba >> 24) & 0xFF;
    cdb[3] = (lba >> 16) & 0xFF;
    cdb[4] = (lba >> 8) & 0xFF;
    cdb[5] = lba & 0xFF;
    cdb[7] = (count >> 8) & 0xFF;
    cdb[8] = count & 0xFF;
    
    return ufs_send_command(cdb, 10, (void*)src, count * g_ufs.block_size, true);
}

// ─── UFS SYNC CACHE ─────────────────────────────────────────────────────

static int ufs_sync_cache_internal(void) {
    uint8_t cdb[16] = {0};
    cdb[0] = UFS_CMD_SYNC_CACHE;
    cdb[1] = 0x02;  // Immediate
    return ufs_send_command(cdb, 10, nullptr, 0, false);
}

// ─── Bootlog Write Gate ─────────────────────────────────────────────────

static uint64_t ufs_log_lo = 0, ufs_log_hi = 0;

static int ufs_write_checked(uint64_t lba, uint32_t count, const void *src, bool allowed) {
    if (!allowed || !nbl_core_in_partition(0, UINT64_MAX, lba, count)) {
        return EPERM;
    }
    return ufs_write_blocks_internal(lba, count, src);
}

static int ufs_log_write_blocks(uint64_t lba, uint32_t count, const void *src) {
    return ufs_write_checked(lba, count, src, nbl_core_in_window(ufs_log_lo, ufs_log_hi, lba, count));
}

// ─── Console Ring ───────────────────────────────────────────────────────

extern "C" void waffle_ufs_write_console(const char *buf, size_t len) {
    if (!g_log_running) return;
    uint64_t pos = os_atomic_load(&g_console_total, relaxed);
    size_t n = MIN(len, WAFFLE_LOG_RING_SIZE);
    if (pos + n >= WAFFLE_LOG_RING_SIZE) {
        size_t first = WAFFLE_LOG_RING_SIZE - pos;
        memcpy(g_console_ring + pos, buf, first);
        memcpy(g_console_ring, buf + first, n - first);
    } else {
        memcpy(g_console_ring + pos, buf, n);
    }
    os_atomic_add(&g_console_total, n, relaxed);
}

// ─── Log Flush Thread ───────────────────────────────────────────────────

static void negroni_log_write(uint64_t flushed, uint64_t total) {
    uint64_t base = nbl_slot_base(g_bootlog.slot);
    void *bounce = IOBufferMemoryDescriptor::withCapacity(WAFFLE_UFS_BLOCK_SIZE, kIODirectionOut);
    if (!bounce) return;
    uint8_t *bounce_ptr = static_cast<uint8_t*>(bounce->getBytesNoCopy());

    uint64_t pos = total - flushed >= WAFFLE_LOG_RING_SIZE ? total - WAFFLE_LOG_RING_SIZE : flushed;
    int error = 0;

    // Write ring blocks
    while (pos < total && !error) {
        uint64_t off = pos % WAFFLE_LOG_RING_SIZE;
        uint32_t blk = (uint32_t)(pos / WAFFLE_UFS_BLOCK_SIZE);
        uint32_t need = (uint32_t)(total - pos);
        uint32_t n = MIN(MIN(need, (uint64_t)(WAFFLE_LOG_RING_SIZE / WAFFLE_UFS_BLOCK_SIZE - blk)),
                         (uint64_t)(WAFFLE_UFS_BLOCK_SIZE / WAFFLE_UFS_BLOCK_SIZE));
        memcpy(bounce_ptr, g_console_ring + off, n * WAFFLE_UFS_BLOCK_SIZE);
        error = ufs_log_write_blocks(base + 1 + blk, n, bounce_ptr);
        pos += (uint64_t)(blk + n) * WAFFLE_UFS_BLOCK_SIZE - off;
    }

    // Write slot header
    if (!error) {
        g_bootlog.hdr.total = total;
        g_bootlog.hdr.seq++;
        g_bootlog.hdr.last_up_ms = nbl_uptime_ms();
        if (!g_bootlog.panic) {
            clock_sec_t s; clock_usec_t us;
            clock_get_calendar_microtime(&s, &us);
            g_bootlog.hdr.last_cal = (uint64_t)s;
        }
        g_bootlog.hdr.crc = nbl_crc32(&g_bootlog.hdr, offsetof(nbl_slot, crc));
        memcpy(bounce_ptr, &g_bootlog.hdr, sizeof(g_bootlog.hdr));
        error = ufs_log_write_blocks(base, 1, bounce_ptr);
    }

    if (!error) {
        error = ufs_sync_cache_internal();
    }
    g_bootlog.last_write = mach_absolute_time();
    bounce->release();
}

static void log_thread_continue(void *arg) {
    uint64_t heartbeat, sec;
    nanoseconds_to_absolutetime((uint64_t)WAFFLE_BOOTLOG_HEARTBEAT_SECS * NSEC_PER_SEC, &heartbeat);
    nanoseconds_to_absolutetime(NSEC_PER_SEC, &sec);
    bool first = true;

    while (g_log_running) {
        // Check for SpringBoard
        if (!(g_bootlog.hdr.flags & NBL_F_SPRINGBOARD)) {
            // TODO: proc_iterate to find SpringBoard PID
        }

        // Wear budget logic
        uint64_t now = mach_absolute_time();
        uint64_t total = os_atomic_load(&g_console_total, relaxed);
        static uint64_t win_start = 0, win_bytes = 0, slow_until = 0;
        uint32_t every = 1;  // ufslogsecs default 1

        if (nbl_uptime_ms() >= (uint64_t)WAFFLE_BOOTLOG_EARLY_SECS * 1000 && every < WAFFLE_BOOTLOG_LATE_SECS) {
            every = WAFFLE_BOOTLOG_LATE_SECS;
        }
        if (now < slow_until && every < WAFFLE_BOOTLOG_SLOW_SECS) {
            every = WAFFLE_BOOTLOG_SLOW_SECS;
        }
        uint64_t since = now - g_bootlog.last_write;
        if (total == g_console_flushed ? since < heartbeat : since < (uint64_t)every * sec) {
            thread_sleep(&g_bootlog, PZERO, "wafflelog", hz * every);
            continue;
        }

        lck_mtx_lock(g_ufs.lock);
        int error = g_bootlog.panic ? EBUSY : negroni_log_write(g_console_flushed, total);
        if (!error) {
            g_console_flushed = total;
        }
        lck_mtx_unlock(g_ufs.lock);

        if (!error && !first) {
            if (now - win_start >= (uint64_t)WAFFLE_BOOTLOG_BUDGET_SECS * sec) {
                win_start = now;
                win_bytes = 0;
            }
            win_bytes += total - g_console_flushed;
            if (win_bytes > WAFFLE_BOOTLOG_BUDGET_BYTES) {
                if (now >= slow_until) {
                    IOLog("WaffleBootlog: %llu KiB in %u s: flushes every %u s for a while\n",
                          win_bytes >> 10, WAFFLE_BOOTLOG_BUDGET_SECS, WAFFLE_BOOTLOG_SLOW_SECS);
                }
                slow_until = now + 2ull * WAFFLE_BOOTLOG_BUDGET_SECS * sec;
                win_bytes = 0;
                win_start = now;
            }
        }
        first = false;

        if (error) {
            IOLog("WaffleBootlog: write failed (%d), thread stops\n", error);
            g_log_running = false;
            return;
        }
        thread_sleep(&g_bootlog, PZERO, "wafflelog", hz * every);
    }
}

// ─── Panic Handling ─────────────────────────────────────────────────────

static void nbl_first_line(char *dst, size_t size, const char *text, size_t length) {
    size_t i = 0, n = 0;
    while (i < length && (text[i] == '\n' || text[i] == '\r' || text[i] == ' ')) i++;
    while (i < length && text[i] != '\n' && text[i] != 0 && n + 1 < size) {
        dst[n++] = (text[i] >= 0x20 && text[i] < 0x7f) ? text[i] : '?';
        i++;
    }
    dst[n] = 0;
}

static bool nbl_panic_enter(void) {
    if (!g_bootlog.ok) return false;
    if (!lck_mtx_try_lock(g_ufs.lock)) {
        IOLog("WaffleBootlog: UFS busy at panic: no panic write\n");
        return false;
    }
    g_bootlog.panic = true;
    return true;
}

extern "C" void waffle_ufs_panic(const char *text, size_t length) {
    static bool done = false;
    if (done) return;
    done = true;

    waffle_ufs_write_console("\nWaffleBootlog: panic log follows\n", 33);
    for (size_t i = 0; i < length; i += 512) {
        waffle_ufs_write_console(text + i, MIN(length - i, (size_t)512));
    }
    waffle_ufs_write_console("\nWaffleBootlog: end of panic log\n", 32);

    if (!g_bootlog.ok || !nbl_panic_enter()) return;

    g_bootlog.hdr.state = NBL_PANIC;
    g_bootlog.hdr.flags |= NBL_F_PANICLOG;
    g_bootlog.hdr.end_up_ms = nbl_uptime_ms();
    nbl_first_line(g_bootlog.hdr.end, sizeof(g_bootlog.hdr.end), text, length);

    int error = negroni_log_write(g_console_flushed, os_atomic_load(&g_console_total, relaxed));
    IOLog("WaffleBootlog: panic log of boot %llu written to slot %u: %s\n",
          g_bootlog.hdr.boot, g_bootlog.slot, error ? "FAILED" : "ok");
}

// ─── Boot End (Halt/Restart) ────────────────────────────────────────────

extern "C" void waffle_ufs_end(uint32_t kind, const char *why) {
    if (!g_bootlog.ok) return;

    if ((kind & 0x10) && !g_bootlog.panic) {
        if (!nbl_panic_enter()) return;
        g_bootlog.hdr.state = NBL_PANIC;
        g_bootlog.hdr.end_up_ms = nbl_uptime_ms();
        strlcpy(g_bootlog.hdr.end, "panic (no panic log)", sizeof(g_bootlog.hdr.end));
    }
    kind &= ~0x10;

    bool locked = false;
    if (!g_bootlog.panic) {
        if (lck_mtx_try_lock(g_ufs.lock)) locked = true;
        else {
            uint64_t limit;
            nanoseconds_to_absolutetime(200 * NSEC_PER_MSEC, &limit);
            uint64_t end = mach_absolute_time() + limit;
            while (!(locked = lck_mtx_try_lock(g_ufs.lock)) && mach_absolute_time() < end) {}
            if (!locked) return;
        }
    }

    if (g_bootlog.hdr.state == NBL_PANIC) {
        strlcat(g_bootlog.hdr.end, " / then: ", sizeof(g_bootlog.hdr.end));
        strlcat(g_bootlog.hdr.end, why, sizeof(g_bootlog.hdr.end));
    } else {
        g_bootlog.hdr.state = (kind == NBL_HALT) ? NBL_HALT : NBL_RESTART;
        strlcpy(g_bootlog.hdr.end, why, sizeof(g_bootlog.hdr.end));
        g_bootlog.hdr.end_up_ms = nbl_uptime_ms();
        IOLog("WaffleBootlog: boot %llu ends: %s (%s)\n",
              g_bootlog.hdr.boot, nbl_state_name(g_bootlog.hdr.state), why);
    }

    uint64_t total = os_atomic_load(&g_console_total, relaxed);
    if (negroni_log_write(g_console_flushed, total) == 0) {
        g_console_flushed = total;
    }
    if (locked) lck_mtx_unlock(g_ufs.lock);
}

// ─── Bootlog Read /dev/wafflebootlog ────────────────────────────────────

extern "C" int waffle_ufs_bootlog_read(uint32_t blk, uint32_t count, void *dst) {
    if (!g_bootlog.ok || count == 0 || count > 4 ||
        blk >= WAFFLE_BOOTLOG_AREA_BLOCKS || count > WAFFLE_BOOTLOG_AREA_BLOCKS - blk) {
        return EINVAL;
    }
    if (g_bootlog.panic) return EBUSY;

    lck_mtx_lock(g_ufs.lock);
    int error = ufs_read_blocks_internal(g_bootlog.lo + blk, count, dst);
    lck_mtx_unlock(g_ufs.lock);
    return error;
}

extern "C" void waffle_ufs_bootlog_info(char *buf, size_t size) {
    if (!g_bootlog.ok) {
        snprintf(buf, size, "error: no boot log (see WaffleBootlog lines)");
        return;
    }
    snprintf(buf, size,
        "bootlog v%u area %llu blocks %u slots %u slotblocks %u boot %llu slot %u state %s secs %u hfsend %llu running %d",
        WAFFLE_BOOTLOG_VERSION, g_bootlog.lo, WAFFLE_BOOTLOG_AREA_BLOCKS, WAFFLE_BOOTLOG_SLOTS,
        WAFFLE_BOOTLOG_SLOT_BLOCKS, g_bootlog.hdr.boot, g_bootlog.slot,
        nbl_state_name(g_bootlog.hdr.state), 1, g_bootlog.hfs_end, g_log_running ? 1 : 0);
}

// ─── Bootlog Initialization ──────────────────────────────────────────────

extern "C" int waffle_ufs_bootlog_init(uint64_t partition_first_block, uint64_t partition_nblocks) {
    // Read partition block 0 to check HFS+ volume header
    void *bounce = IOBufferMemoryDescriptor::withCapacity(WAFFLE_UFS_BLOCK_SIZE, kIODirectionInOut);
    if (!bounce) return ENOMEM;
    uint8_t *b = static_cast<uint8_t*>(bounce->getBytesNoCopy());

    if (ufs_read_blocks_internal(partition_first_block, 1, b) != 0) {
        bounce->release();
        return EIO;
    }

    // Check HFS+ signature at byte 1024
    uint32_t sig = (uint32_t)b[1024] << 8 | b[1025];
    uint32_t bsize = (uint32_t)b[1064] << 24 | (uint32_t)b[1065] << 16 | (uint32_t)b[1066] << 8 | b[1067];
    uint32_t nblk = (uint32_t)b[1068] << 24 | (uint32_t)b[1069] << 16 | (uint32_t)b[1070] << 8 | b[1071];

    if ((sig != 0x482b && sig != 0x4858) || bsize < 512 || (bsize & (bsize - 1)) != 0 || nblk == 0) {
        IOLog("WaffleBootlog: no HFS+ volume header (sig %#x): off\n", sig);
        bounce->release();
        return ENOENT;
    }

    uint64_t hfs_end = ((uint64_t)bsize * nblk + WAFFLE_UFS_BLOCK_SIZE - 1) / WAFFLE_UFS_BLOCK_SIZE;

    // Check area fits
    if (partition_nblocks < (uint64_t)WAFFLE_BOOTLOG_FROM_END + 16) {
        IOLog("WaffleBootlog: partition too small (%llu blocks): off\n", partition_nblocks);
        bounce->release();
        return ENOSPC;
    }
    uint64_t rel = partition_nblocks - WAFFLE_BOOTLOG_FROM_END;
    if (hfs_end > rel) {
        IOLog("WaffleBootlog: HFS+ ends at %llu, past area at %llu: off\n", hfs_end, rel);
        bounce->release();
        return EEXIST;
    }

    g_bootlog.lo = partition_first_block + rel;
    g_bootlog.hfs_end = hfs_end;

    // Superblock
    nbl_super sb = {};
    memcpy(sb.magic, "WAFLBOOT", 8);
    sb.version = WAFFLE_BOOTLOG_VERSION;
    sb.slots = WAFFLE_BOOTLOG_SLOTS;
    sb.slot_blocks = WAFFLE_BOOTLOG_SLOT_BLOCKS;
    sb.area_blocks = WAFFLE_BOOTLOG_AREA_BLOCKS;
    sb.ring_size = WAFFLE_LOG_RING_SIZE;
    sb.from_end = WAFFLE_BOOTLOG_FROM_END;
    sb.crc = nbl_crc32(&sb, offsetof(nbl_super, crc));

    // Check anchor (WLAN area header or existing superblock)
    if (ufs_read_blocks_internal(g_bootlog.lo + WAFFLE_BOOTLOG_AREA_BLOCKS, 1, b) != 0) {
        bounce->release();
        return EIO;
    }
    bool wlan = memcmp(b, "WAFLWLAN", 8) == 0;
    bool fresh = memcmp(b, &sb, sizeof(sb)) != 0;

    if (fresh && !wlan) {
        IOLog("WaffleBootlog: no WLAN anchor at %llu and no superblock at %llu: layout not proven\n",
              rel + WAFFLE_BOOTLOG_AREA_BLOCKS, rel);
        bounce->release();
        return ENOENT;
    }

    // Write superblock if fresh
    if (fresh) {
        bzero(b, WAFFLE_UFS_BLOCK_SIZE);
        for (uint32_t i = 0; i < WAFFLE_BOOTLOG_SLOTS; i++) {
            if (ufs_write_blocks_internal(g_bootlog.lo + 1 + i * WAFFLE_BOOTLOG_SLOT_BLOCKS, 1, b) != 0) {
                bounce->release();
                return EIO;
            }
        }
        memcpy(b, &sb, sizeof(sb));
        if (ufs_write_blocks_internal(g_bootlog.lo, 1, b) != 0) {
            bounce->release();
            return EIO;
        }
    }

    // Read slot headers, pick next slot after highest boot counter
    nbl_slot prev[WAFFLE_BOOTLOG_SLOTS];
    bool valid[WAFFLE_BOOTLOG_SLOTS] = { false };
    uint64_t max_boot = 0;
    uint32_t max_slot = WAFFLE_BOOTLOG_SLOTS - 1;

    for (uint32_t i = 0; i < WAFFLE_BOOTLOG_SLOTS; i++) {
        if (ufs_read_blocks_internal(nbl_slot_base(i), 1, b) != 0) {
            bounce->release();
            return EIO;
        }
        memcpy(&prev[i], b, sizeof(prev[i]));
        valid[i] = nbl_slot_valid(&prev[i]);
        if (valid[i]) {
            prev[i].uuid[sizeof(prev[i].uuid)-1] = 0;
            prev[i].kversion[sizeof(prev[i].kversion)-1] = 0;
            prev[i].bootargs[sizeof(prev[i].bootargs)-1] = 0;
            prev[i].pon[sizeof(prev[i].pon)-1] = 0;
            prev[i].end[sizeof(prev[i].end)-1] = 0;
            if (prev[i].boot > max_boot) {
                max_boot = prev[i].boot;
                max_slot = i;
            }
        }
    }
    g_bootlog.slot = (max_slot + 1) % WAFFLE_BOOTLOG_SLOTS;

    // Initialize this boot's header
    bzero(&g_bootlog.hdr, sizeof(g_bootlog.hdr));
    memcpy(g_bootlog.hdr.magic, "WAFLBOOT", 8);
    g_bootlog.hdr.version = WAFFLE_BOOTLOG_VERSION;
    g_bootlog.hdr.hdr_size = sizeof(g_bootlog.hdr);
    g_bootlog.hdr.boot = max_boot + 1;
    g_bootlog.hdr.state = NBL_RUNNING;
    g_bootlog.hdr.ring_size = WAFFLE_LOG_RING_SIZE;
    g_bootlog.hdr.flush_secs = 1;
    clock_sec_t s; clock_usec_t us;
    clock_get_calendar_microtime(&s, &us);
    g_bootlog.hdr.start_cal = g_bootlog.hdr.last_cal = (uint64_t)s;
    // kernel_uuid_string and version are set by XNU at boot
    // PE_boot_args() for bootargs
    g_bootlog.ok = true;

    // Open write gate
    ufs_log_lo = g_bootlog.lo;
    ufs_log_hi = g_bootlog.lo + WAFFLE_BOOTLOG_AREA_BLOCKS;

    // Create lock and start log thread
    lck_mtx_attr_t attr;
    lck_mtx_attr_init(&attr);
    g_ufs.lock = lck_mtx_alloc_init(g_ufs.lock, &attr);
    lck_mtx_attr_free(&attr);

    g_log_running = true;
    kernel_thread_start((thread_continue_t)log_thread_continue, nullptr, &g_log_thread);

    IOLog("WaffleBootlog: area at block %llu (%u blocks, HFS+ ends at %llu, anchor %s)%s; boot %llu -> slot %u\n",
          rel, WAFFLE_BOOTLOG_AREA_BLOCKS, hfs_end, wlan ? "WAFLWLAN" : "superblock",
          fresh ? ", new superblock" : "", g_bootlog.hdr.boot, g_bootlog.slot);

    bounce->release();
    return 0;
}

// ─── UFS Initialization ─────────────────────────────────────────────────

extern "C" void waffle_ufs_init(void) {
    IOLog("WaffleUfs: Initializing SM8650 UFS 4.0 controller\n");
    
    // Map UFS registers
    g_ufs.ufs_base = (uint32_t)ml_io_map(UFS_BASE, UFS_SIZE);
    g_ufs.ufs_size = UFS_SIZE;
    
    if (!g_ufs.ufs_base) {
        IOLog("WaffleUfs: Failed to map UFS registers\n");
        return;
    }
    
    // Allocate command/response queues
    g_ufs.utrd_desc = IOBufferMemoryDescriptor::withCapacity(UTP_CMD_SIZE * 32, kIODirectionOutIn);
    g_ufs.ucd_desc = IOBufferMemoryDescriptor::withCapacity(UTP_RESP_SIZE * 32, kIODirectionOutIn);
    g_ufs.prdt_desc = IOBufferMemoryDescriptor::withCapacity(UTP_PRDT_SIZE * 32, kIODirectionOutIn);
    
    if (!g_ufs.utrd_desc || !g_ufs.ucd_desc || !g_ufs.prdt_desc) {
        IOLog("WaffleUfs: Failed to allocate UTP queues\n");
        return;
    }
    
    g_ufs.utrd = static_cast<UfsUtrd*>(g_ufs.utrd_desc->getBytesNoCopy());
    g_ufs.ucd = static_cast<UfsUcd*>(g_ufs.ucd_desc->getBytesNoCopy());
    g_ufs.prdt = static_cast<UfsPrdt*>(g_ufs.prdt_desc->getBytesNoCopy());
    
    // Configure UFS host controller
    ufs_write_reg(REG_HC_CTRL, 0x1);  // Host enable
    
    // Wait for controller ready
    for (int i = 0; i < 1000; i++) {
        if (ufs_read_reg(REG_HC_STATUS) & 0x1) break;
        IOSleep(1);
    }
    
    // Configure UTP
    ufs_write_reg(REG_UTRLBA, (uint32_t)(uint64_t)g_ufs.utrd);
    ufs_write_reg(REG_UTRLBAU, (uint32_t)((uint64_t)g_ufs.utrd >> 32));
    ufs_write_reg(REG_UCDLBA, (uint32_t)(uint64_t)g_ufs.ucd);
    ufs_write_reg(REG_UCDLBAU, (uint32_t)((uint64_t)g_ufs.ucd >> 32));
    
    // Enable interrupts
    ufs_write_reg(REG_IE, 0x1);  // UTRD complete
    
    // Get device info
    uint8_t cdb[16] = {0};
    cdb[0] = UFS_CMD_READ_CAP_16;
    cdb[1] = 0x10;  // Service action
    uint8_t resp[32];
    ufs_send_command(cdb, 16, resp, 32, false);
    
    g_ufs.block_size = (resp[8] << 24) | (resp[9] << 16) | (resp[10] << 8) | resp[11];
    g_ufs.total_blocks = ((uint64_t)resp[0] << 56) | ((uint64_t)resp[1] << 48) |
                         ((uint64_t)resp[2] << 40) | ((uint64_t)resp[3] << 32) |
                         ((uint64_t)resp[4] << 24) | ((uint64_t)resp[5] << 16) |
                         ((uint64_t)resp[6] << 8) | resp[7];
    
    // Get number of LUs
    cdb[0] = UFS_CMD_REPORT_LUNS;
    cdb[1] = 0x10;
    ufs_send_command(cdb, 16, resp, 32, false);
    g_ufs.num_lu = resp[3];
    
    // Create lock
    lck_grp_t *grp = lck_grp_alloc_init("waffle_ufs", LCK_GRP_ATTR_NULL);
    lck_mtx_attr_t attr;
    lck_mtx_attr_init(&attr);
    g_ufs.lock = lck_mtx_alloc_init(grp, &attr);
    lck_mtx_attr_free(&attr);
    lck_grp_free(grp);
    
    // Create workloop
    g_ufs.workloop = IOWorkLoop::workLoop();
    g_ufs.cmd_gate = IOCommandGate::commandGate(g_ufs.workloop);
    
    // Set up interrupt
    // TODO: Register interrupt handler
    
    g_ufs.initialized = true;
    IOLog("WaffleUfs: Initialized, block_size=%u, total_blocks=%llu, num_lu=%u\n",
          g_ufs.block_size, g_ufs.total_blocks, g_ufs.num_lu);
}

// ─── UFS Shutdown ───────────────────────────────────────────────────────

extern "C" void waffle_ufs_shutdown(void) {
    if (!g_ufs.initialized) return;
    
    g_log_running = false;
    
    if (g_log_thread) {
        thread_deallocate(g_log_thread);
        g_log_thread = nullptr;
    }
    
    if (g_ufs.utrd_desc) {
        g_ufs.utrd_desc->release();
        g_ufs.utrd_desc = nullptr;
    }
    if (g_ufs.ucd_desc) {
        g_ufs.ucd_desc->release();
        g_ufs.ucd_desc = nullptr;
    }
    if (g_ufs.prdt_desc) {
        g_ufs.prdt_desc->release();
        g_ufs.prdt_desc = nullptr;
    }
    
    if (g_ufs.lock) {
        lck_mtx_free(g_ufs.lock);
        g_ufs.lock = nullptr;
    }
    
    if (g_ufs.cmd_gate) {
        g_ufs.cmd_gate->release();
        g_ufs.cmd_gate = nullptr;
    }
    if (g_ufs.workloop) {
        g_ufs.workloop->release();
        g_ufs.workloop = nullptr;
    }
    
    if (g_ufs.ufs_base) {
        ml_io_unmap((vm_offset_t)g_ufs.ufs_base, UFS_SIZE);
    }
    
    g_ufs.initialized = false;
    IOLog("WaffleUfs: Shutdown complete\n");
}

// ─── Public API ──────────────────────────────────────────────────────────

extern "C" int waffle_ufs_read_blocks(uint64_t lba, uint32_t count, void *dst) {
    if (!g_ufs.initialized) return ENXIO;
    lck_mtx_lock(g_ufs.lock);
    int error = ufs_read_blocks_internal(lba, count, dst);
    lck_mtx_unlock(g_ufs.lock);
    return error;
}

extern "C" int waffle_ufs_write_blocks(uint64_t lba, uint32_t count, const void *src) {
    if (!g_ufs.initialized) return ENXIO;
    lck_mtx_lock(g_ufs.lock);
    int error = ufs_write_blocks_internal(lba, count, src);
    lck_mtx_unlock(g_ufs.lock);
    return error;
}

extern "C" int waffle_ufs_sync_cache(void) {
    if (!g_ufs.initialized) return ENXIO;
    lck_mtx_lock(g_ufs.lock);
    int error = ufs_sync_cache_internal();
    lck_mtx_unlock(g_ufs.lock);
    return error;
}