/*
 * Adreno750 — OnePlus 12 (waffle) Adreno 750 Kernel GPU Driver
 * SM8650 Adreno 750 (Gen 7.9.1) — GMU, SMMU, Command Submission, ZAP Firmware
 * Based on OneiOS drm2kgsl + KGSL patterns, Linux msm/amdgpu, and qarzis/ios-waffle waffle_gpu_*
 */

#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOCommandPool.h>
#include <IOKit/IOCommandGate.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOInterruptEventSource.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOKitKeys.h>
#include <libkern/libkern.h>
#include <libkern/crypto/crc32.h>
#include <kern/clock.h>
#include <kern/locks.h>
#include <kern/thread.h>
#include <mach/mach_types.h>
#include <vm/vm_kern.h>

// ─── Adreno 750 Register Map (SM8650) ────────────────────────────────────

#define GPUCC_BASE                0x05000000
#define GPUCC_SIZE                0x00100000

#define GMU_BASE                  0x05100000
#define GMU_SIZE                  0x00100000

#define GPU_BASE                  0x05200000
#define GPU_SIZE                  0x01000000

#define GPU_SMMU_BASE             0x05800000
#define GPU_SMMU_SIZE             0x00100000

// GCC registers (clock/power)
#define GCC_BASE                  0x00100000
#define GCC_GPU_CFG_AHB           0x14000
#define GCC_GPU_MEMNOC            0x14004
#define GCC_GPU_DDR_AXI           0x14008
#define GCC_GPU_SMMU_CLOCK        0x1400C
#define GCC_GPU_SNOC              0x14010

// GPUCC registers
#define GPU_CX_GDSCR              0x0000
#define GPU_CX_HW_CTRL            0x0004
#define GPU_GX_GDSCR              0x0008
#define GPU_AHB_CBCR              0x000C
#define GPU_CX_GMU_CBCR           0x0010
#define GPU_HUB_RCGR              0x0014
#define GPU_GMU_RCGR              0x0018
#define GPU_CXO_AON               0x001C
#define GPU_DEMET                 0x0020
#define GPU_CXO                   0x0024
#define GPU_HUB_AON               0x0028
#define GPU_HUB_CX_INT            0x002C
#define GPU_CX_GMU                0x0030
#define GPU_GX_GDSCR              0x0034
#define GPU_GX_HW_CTRL            0x0038

// GMU registers
#define GMU_CM3_SYSRESET          0x0000
#define GMU_CM3_FW_INIT           0x0004
#define GMU_CM3_RPC               0x0008
#define GMU_CM3_RPC_RESP          0x000C
#define GMU_CM3_RPC_STATUS        0x0010
#define GMU_CM3_COUNTER           0x0014
#define GMU_CM3_FAULT             0x0018
#define GMU_CM3_FAULT_ADDR        0x001C
#define GMU_GX_PWR_CTRL           0x0020
#define GMU_CX_PWR_CTRL           0x0024
#define GMU_RPMH_CTRL             0x0028
#define GMU_AO_PWR_CTRL           0x002C
#define GMU_IFPC_STS              0x0030
#define GMU_CM3_INTERRUPT         0x0040
#define GMU_CM3_INT_MASK          0x0044
#define GMU_CM3_INT_CLEAR         0x0048
#define GMU_CM3_INT_SET           0x004C
#define GMU_HFI_BASE              0x0100
#define GMU_HFI_SIZE              0x1000

// HFI (Host Firmware Interface) registers
#define HFI_QUEUE_TABLE           0x0000
#define HFI_QUEUE_TABLE_SIZE      0x0004
#define HFI_QUEUE_STATUS          0x0008
#define HFI_QUEUE_STATUS_SIZE     0x000C
#define HFI_IRQ_STATUS            0x0010
#define HFI_IRQ_MASK              0x0014
#define HFI_IRQ_CLEAR             0x0018
#define HFI_CMD                   0x0020
#define HFI_CMD_SIZE              0x0024
#define HFI_RESP                  0x0030
#define HFI_RESP_SIZE             0x0034
#define HFI_DBG                   0x0040
#define HFI_DBG_SIZE              0x0044
#define HFI_BOOT                  0x0050
#define HFI_BOOT_SIZE             0x0054
#define HFI_BIMC                  0x0060
#define HFI_BIMC_SIZE             0x0064

// HFI Commands
#define HFI_CMD_TEST              0x0001
#define HFI_CMD_NOP               0x0002
#define HFI_CMD_POWER_CTRL        0x0003
#define HFI_CMD_PWR_LEVEL         0x0004
#define HFI_CMD_PERF_CTRL         0x0005
#define HFI_CMD_CLK_GATE          0x0006
#define HFI_CMD_REG_READ          0x0007
#define HFI_CMD_REG_WRITE         0x0008
#define HFI_CMD_MEM_READ          0x0009
#define HFI_CMD_MEM_WRITE         0x000A
#define HFI_CMD_EXEC              0x000B
#define HFI_CMD_PREEMPT           0x000C
#define HFI_CMD_BONUS             0x000D
#define HFI_CMD_DEBUG             0x000E
#define HFI_CMD_PROFILE           0x000F
#define HFI_CMD_POWER_STATS       0x0010
#define HFI_CMD_DCVS              0x0011
#define HFI_CMD_BUS               0x0012
#define HFI_CMD_CX_GMU            0x0013
#define HFI_CMD_GX_GMU            0x0014
#define HFI_CMD_RPMH              0x0015
#define HFI_CMD_IFPC              0x0016
#define HFI_CMD_DCVS_TABLE        0x0017
#define HFI_CMD_GPU_PWR           0x0018
#define HFI_CMD_GPU_PWR_STATS     0x0019
#define HFI_CMD_GPU_PERF          0x001A
#define HFI_CMD_GPU_PREEMPT       0x001B
#define HFI_CMD_GPU_DEBUG         0x001C
#define HFI_CMD_GPU_PROFILE       0x001D
#define HFI_CMD_GPU_DCVS          0x001E
#define HFI_CMD_GPU_BUS           0x001F
#define HFI_CMD_GPU_RPMH          0x0020
#define HFI_CMD_GPU_IFPC          0x0021

// HFI Queue types
#define HFI_QTYPE_CMD             0
#define HFI_QTYPE_RESP            1
#define HFI_QTYPE_DBG             2
#define HFI_QTYPE_MAX             3

// GPU registers
#define GPU_CP_RB_BASE            0x0000
#define GPU_CP_RB_BASE_HI         0x0004
#define GPU_CP_RB_CNTL            0x0008
#define GPU_CP_RB_RPTR            0x000C
#define GPU_CP_RB_WPTR            0x0010
#define GPU_CP_RB_BASE_2          0x0014
#define GPU_CP_RB_BASE_HI_2       0x0018
#define GPU_CP_RB_CNTL_2          0x001C
#define GPU_CP_RB_RPTR_2          0x0020
#define GPU_CP_RB_WPTR_2          0x0024
#define GPU_CP_IB1_BASE           0x0028
#define GPU_CP_IB1_BASE_HI        0x002C
#define GPU_CP_IB1_CNTL           0x0030
#define GPU_CP_IB2_BASE           0x0034
#define GPU_CP_IB2_BASE_HI        0x0038
#define GPU_CP_IB2_CNTL           0x003C
#define GPU_CP_ME_CNTL            0x0040
#define GPU_CP_ME_STAT_ADDR       0x0044
#define GPU_CP_ME_STAT_DATA       0x0048
#define GPU_CP_PFP_STAT_ADDR      0x004C
#define GPU_CP_PFP_STAT_DATA      0x0050
#define GPU_CP_HQD_PERSIST        0x0054
#define GPU_CP_HQD_DOORBELL       0x0058
#define GPU_CP_HQD_CLK_CNTL       0x005C
#define GPU_CP_HQD_IBQ_ADDR       0x0060
#define GPU_CP_HQD_IBQ_ADDR_HI    0x0064
#define GPU_CP_HQD_IBQ_CNTL       0x0068

// SMMU registers (ARM SMMUv3)
#define SMMU_IDR0                 0x0020
#define SMMU_IDR1                 0x0024
#define SMMU_IDR2                 0x0028
#define SMMU_IDR3                 0x002C
#define SMMU_IDR4                 0x0030
#define SMMU_IDR5                 0x0034
#define SMMU_CR0                  0x0000
#define SMMU_CR1                  0x0004
#define SMMU_CR2                  0x0008
#define SMMU_SCR0                 0x0040
#define SMMU_SCR1                 0x0044
#define SMMU_SCR2                 0x0048
#define SMMU_SGFSR                0x0048
#define SMMU_SGFSYNR0             0x004C
#define SMMU_SGFSYNR1             0x0050
#define SMMU_SGFSYNR2             0x0054
#define SMMU_SGFSYNR3             0x0058
#define SMMU_TLBCFG               0x005C
#define SMMU_TLBCTL               0x0060
#define SMMU_TLBSTATUS            0x0064
#define SMMU_SMR(n)               (0x800 + (n) * 4)
#define SMMU_S2CR(n)              (0xC00 + (n) * 4)
#define SMMU_CB_BASE(n)           (0x1000 + (n) * 0x1000)
#define SMMU_CB_SCTLR(n)          (SMMU_CB_BASE(n) + 0x00)
#define SMMU_CB_TTBR0_LO(n)       (SMMU_CB_BASE(n) + 0x20)
#define SMMU_CB_TTBR0_HI(n)       (SMMU_CB_BASE(n) + 0x24)
#define SMMU_CB_TTBR1_LO(n)       (SMMU_CB_BASE(n) + 0x28)
#define SMMU_CB_TTBR1_HI(n)       (SMMU_CB_BASE(n) + 0x2C)
#define SMMU_CB_TCR(n)            (SMMU_CB_BASE(n) + 0x30)
#define SMMU_CB_FSR(n)            (SMMU_CB_BASE(n) + 0x58)
#define SMMU_CB_FAR_LO(n)         (SMMU_CB_BASE(n) + 0x60)
#define SMMU_CB_FAR_HI(n)         (SMMU_CB_BASE(n) + 0x64)
#define SMMU_CB_RESUME(n)         (SMMU_CB_BASE(n) + 0x68)

// ZAP Shader / TrustZone
#define ZAP_BASE                  0x05900000
#define ZAP_SIZE                  0x00100000

// ─── Power Levels (from qarzis/ios-waffle) ────────────────────────────────

#define GMU_PWR_CTRL_GX_ON        0x01
#define GMU_PWR_CTRL_CX_ON        0x02
#define GMU_PWR_CTRL_GX_OFF       0x10
#define GMU_PWR_CTRL_CX_OFF       0x20

#define GMU_IFPC_STS_GX_ON        0x01
#define GMU_IFPC_STS_CX_ON        0x02

// GMU Clock configs
#define GMU_CLK_XO                0x001  // 19.2 MHz
#define GMU_CLK_GPLL0_200         0x505  // GPLL0 / 3 = 200 MHz
#define GMU_CLK_GPLL0_320         0x504  // GPLL0 / 2 = 300 MHz
#define GMU_CLK_GPLL0_600         0x501  // GPLL0 = 600 MHz

#define HUB_CLK_XO                0x001
#define HUB_CLK_200               0x505
#define HUB_CLK_400               0x503

// ─── State ────────────────────────────────────────────────────────────────

struct Adreno750State {
    // Register bases
    uint32_t gcc_base;
    uint32_t gpucc_base;
    uint32_t gmu_base;
    uint32_t gpu_base;
    uint32_t smmu_base;
    uint32_t zap_base;
    
    // GMU Firmware
    IOBufferMemoryDescriptor *gmu_fw_desc;
    uint8_t *gmu_fw;
    uint32_t gmu_fw_size;
    
    // HFI Queues
    IOBufferMemoryDescriptor *hfi_cmd_queue;
    IOBufferMemoryDescriptor *hfi_resp_queue;
    IOBufferMemoryDescriptor *hfi_dbg_queue;
    uint32_t *hfi_cmd;
    uint32_t *hfi_resp;
    uint32_t *hfi_dbg;
    uint32_t hfi_cmd_wptr;
    uint32_t hfi_resp_rptr;
    uint32_t hfi_dbg_rptr;
    
    // GPU Ringbuffers
    IOBufferMemoryDescriptor *rb_desc[2];
    uint32_t *rb_virt[2];
    uint64_t rb_phys[2];
    uint32_t rb_size[2];
    
    // SMMU
    uint32_t smmu_page_size;
    uint32_t smmu_num_contexts;
    uint32_t smmu_context_base;
    bool smmu_initialized;
    
    // Power state
    bool cx_on;
    bool gx_on;
    uint32_t gmu_clk_config;
    uint32_t hub_clk_config;
    
    // DCVS
    uint32_t current_freq_mhz;
    uint32_t target_freq_mhz;
    
    // Interrupts
    IOInterruptEventSource *gmu_interrupt;
    IOInterruptEventSource *gpu_interrupt;
    
    // Workloop
    IOWorkLoop *workloop;
    IOCommandGate *cmd_gate;
    
    // Lock
    lck_mtx_t *lock;
    
    // Initialized
    bool initialized;
};

static Adreno750State g_state = {};

// ─── Forward Declarations ────────────────────────────────────────────────

extern "C" void adreno750_init(void);
extern "C" void adreno750_shutdown(void);
extern "C" bool adreno750_is_initialized(void);
extern "C" IOReturn adreno750_submit_command(void *cmd_buffer, uint32_t cmd_size, uint64_t *fence);
extern "C" IOReturn adreno750_wait_fence(uint64_t fence, uint32_t timeout_ms);
extern "C" IOReturn adreno750_alloc_memory(uint64_t size, uint32_t flags, uint64_t *gpu_addr, void **cpu_addr);
extern "C" IOReturn adreno750_free_memory(uint64_t gpu_addr);
extern "C" IOReturn adreno750_map_memory(uint64_t gpu_addr, uint64_t size, uint64_t *iova);
extern "C" IOReturn adreno750_unmap_memory(uint64_t iova, uint64_t size);

// ─── Helpers ──────────────────────────────────────────────────────────────

static inline uint32_t gcc_read(uint32_t reg) {
    return *(volatile uint32_t*)(g_state.gcc_base + reg);
}

static inline void gcc_write(uint32_t reg, uint32_t val) {
    *(volatile uint32_t*)(g_state.gcc_base + reg) = val;
}

static inline uint32_t gpucc_read(uint32_t reg) {
    return *(volatile uint32_t*)(g_state.gpucc_base + reg);
}

static inline void gpucc_write(uint32_t reg, uint32_t val) {
    *(volatile uint32_t*)(g_state.gpucc_base + reg) = val;
}

static inline uint32_t gmu_read(uint32_t reg) {
    return *(volatile uint32_t*)(g_state.gmu_base + reg);
}

static inline void gmu_write(uint32_t reg, uint32_t val) {
    *(volatile uint32_t*)(g_state.gmu_base + reg) = val;
}

static inline uint32_t gpu_read(uint32_t reg) {
    return *(volatile uint32_t*)(g_state.gpu_base + reg);
}

static inline void gpu_write(uint32_t reg, uint32_t val) {
    *(volatile uint32_t*)(g_state.gpu_base + reg) = val;
}

static inline uint32_t smmu_read(uint32_t reg) {
    return *(volatile uint32_t*)(g_state.smmu_base + reg);
}

static inline void smmu_write(uint32_t reg, uint32_t val) {
    *(volatile uint32_t*)(g_state.smmu_base + reg) = val;
}

static inline uint32_t hfi_read(uint32_t reg) {
    return *(volatile uint32_t*)(g_state.gmu_base + GMU_HFI_BASE + reg);
}

static inline void hfi_write(uint32_t reg, uint32_t val) {
    *(volatile uint32_t*)(g_state.gmu_base + GMU_HFI_BASE + reg) = val;
}

// ─── Clock/Power Management ──────────────────────────────────────────────

static void adreno750_enable_clocks(void) {
    // Enable GPU_CFG_AHB (branch enable, disable HW gating)
    gcc_write(GCC_GPU_CFG_AHB, (gcc_read(GCC_GPU_CFG_AHB) & ~3) | 1);
    
    // Wait for branch enable
    for (int i = 0; i < 100; i++) {
        if (!(gcc_read(GCC_GPU_CFG_AHB) & (1 << 31))) break;
        IOSleep(1);
    }
    
    // Enable MEMNOC, DDR_AXI, SMMU clocks
    gcc_write(GCC_GPU_MEMNOC, gcc_read(GCC_GPU_MEMNOC) | 1);
    gcc_write(GCC_GPU_DDR_AXI, gcc_read(GCC_GPU_DDR_AXI) | 1);
    gcc_write(GCC_GPU_SMMU_CLOCK, gcc_read(GCC_GPU_SMMU_CLOCK) | 1);
    
    // Enable SNOC
    gcc_write(GCC_GPU_SNOC, gcc_read(GCC_GPU_SNOC) | 1);
    IOSleep(1);
    
    // Configure GPUCC clocks
    // GMU at GPLL0 (600MHz) with divider for 200MHz
    gpucc_write(GPU_GMU_RCGR + 4, GMU_CLK_GPLL0_200);
    // HUB at 200MHz
    gpucc_write(GPU_HUB_RCGR + 4, HUB_CLK_200);
    
    // Enable clock branches
    uint32_t branches[] = {
        GPU_CXO, GPU_HUB_AON, GPU_HUB_CX_INT, GPU_AHB, GPU_CX_GMU,
        GPU_GMU_RCGR, GPU_HUB_RCGR, GPU_CXO_AON, GPU_DEMET
    };
    
    for (uint32_t br : branches) {
        gpucc_write(br, gpucc_read(br) | 1);
        for (int i = 0; i < 100; i++) {
            if (!(gpucc_read(br) & (1 << 31))) break;
        }
    }
    
    g_state.gmu_clk_config = GMU_CLK_GPLL0_200;
    g_state.hub_clk_config = HUB_CLK_200;
}

static void adreno750_disable_clocks(void) {
    // Disable clock branches
    uint32_t branches[] = {
        GPU_CXO, GPU_HUB_AON, GPU_HUB_CX_INT, GPU_AHB, GPU_CX_GMU,
        GPU_GMU_RCGR, GPU_HUB_RCGR
    };
    
    for (uint32_t br : branches) {
        gpucc_write(br, gpucc_read(br) & ~1);
    }
    
    // Disable GCC clocks
    gcc_write(GCC_GPU_CFG_AHB, gcc_read(GCC_GPU_CFG_AHB) & ~1);
    gcc_write(GCC_GPU_MEMNOC, gcc_read(GCC_GPU_MEMNOC) & ~1);
    gcc_write(GCC_GPU_DDR_AXI, gcc_read(GCC_GPU_DDR_AXI) & ~1);
    gcc_write(GCC_GPU_SMMU_CLOCK, gcc_read(GCC_GPU_SMMU_CLOCK) & ~1);
    gcc_write(GCC_GPU_SNOC, gcc_read(GCC_GPU_SNOC) & ~1);
}

static bool adreno750_power_on_cx(void) {
    // Check if CX already on
    if (gpucc_read(GPU_CX_GDSCR) & (1u << 31)) {
        g_state.cx_on = true;
        return true;
    }
    
    // Deassert CX collapse
    uint32_t saved = gpucc_read(GPU_CX_GDSCR);
    gpucc_write(GPU_CX_GDSCR, saved & ~1u);
    
    // Wait for power on
    for (int i = 0; i < 500; i++) {
        if (gpucc_read(GPU_CX_GDSCR) & (1u << 31)) {
            g_state.cx_on = true;
            return true;
        }
        IOSleep(1);
    }
    
    return false;
}

static bool adreno750_power_on_gx(void) {
    // Check if GX already on
    if (gpucc_read(GPU_GX_GDSCR) & (1u << 31)) {
        g_state.gx_on = true;
        return true;
    }
    
    // Power on GX via GMU
    gmu_write(GMU_GX_PWR_CTRL, GMU_PWR_CTRL_GX_ON);
    
    // Wait for GX power on
    for (int i = 0; i < 1000; i++) {
        if (gmu_read(GMU_IFPC_STS) & GMU_IFPC_STS_GX_ON) {
            g_state.gx_on = true;
            return true;
        }
        IOSleep(1);
    }
    
    return false;
}

static void adreno750_power_off_gx(void) {
    if (!g_state.gx_on) return;
    
    gmu_write(GMU_GX_PWR_CTRL, GMU_PWR_CTRL_GX_OFF);
    
    for (int i = 0; i < 1000; i++) {
        if (!(gmu_read(GMU_IFPC_STS) & GMU_IFPC_STS_GX_ON)) {
            g_state.gx_on = false;
            return;
        }
        IOSleep(1);
    }
}

static void adreno750_power_off_cx(void) {
    if (!g_state.cx_on) return;
    
    // Reassert CX collapse
    uint32_t current = gpucc_read(GPU_CX_GDSCR);
    gpucc_write(GPU_CX_GDSCR, current | 1);
    
    IOSleep(1);
    g_state.cx_on = false;
}

// ─── GMU Firmware Loading ────────────────────────────────────────────────

static bool adreno750_load_gmu_firmware(void) {
    // TODO: Load GMU firmware from /vendor/firmware/a750_gmu.bin
    // For now, create placeholder
    
    g_state.gmu_fw_size = 0x20000;  // 128 KiB placeholder
    g_state.gmu_fw_desc = IOBufferMemoryDescriptor::withCapacity(g_state.gmu_fw_size, kIODirectionOutIn);
    if (!g_state.gmu_fw_desc) return false;
    
    g_state.gmu_fw = static_cast<uint8_t*>(g_state.gmu_fw_desc->getBytesNoCopy());
    
    // Placeholder: firmware would be loaded here
    // memcpy(g_state.gmu_fw, firmware_data, g_state.gmu_fw_size);
    
    return true;
}

static bool adreno750_start_gmu(void) {
    // Hold CM3 in reset
    gmu_write(GMU_CM3_SYSRESET, 1);
    
    // Load firmware to GMU memory
    // TODO: Copy firmware to GMU TCM
    
    // Release CM3 reset
    gmu_write(GMU_CM3_SYSRESET, 0);
    
    // Wait for firmware init
    for (int i = 0; i < 1000; i++) {
        if (gmu_read(GMU_CM3_FW_INIT) & 1) break;
        IOSleep(1);
    }
    
    if (!(gmu_read(GMU_CM3_FW_INIT) & 1)) {
        IOLog("Adreno750: GMU firmware init timeout\n");
        return false;
    }
    
    // Wait for GMU ready
    for (int i = 0; i < 1000; i++) {
        if (gmu_read(GMU_CM3_COUNTER) != 0) break;
        IOSleep(1);
    }
    
    return true;
}

// ─── HFI Initialization ──────────────────────────────────────────────────

static bool adreno750_init_hfi(void) {
    // Allocate HFI queues
    uint32_t queue_size = 0x1000;  // 4 KiB each
    
    g_state.hfi_cmd_queue = IOBufferMemoryDescriptor::withCapacity(queue_size, kIODirectionOutIn);
    g_state.hfi_resp_queue = IOBufferMemoryDescriptor::withCapacity(queue_size, kIODirectionOutIn);
    g_state.hfi_dbg_queue = IOBufferMemoryDescriptor::withCapacity(queue_size, kIODirectionOutIn);
    
    if (!g_state.hfi_cmd_queue || !g_state.hfi_resp_queue || !g_state.hfi_dbg_queue) {
        return false;
    }
    
    g_state.hfi_cmd = static_cast<uint32_t*>(g_state.hfi_cmd_queue->getBytesNoCopy());
    g_state.hfi_resp = static_cast<uint32_t*>(g_state.hfi_resp_queue->getBytesNoCopy());
    g_state.hfi_dbg = static_cast<uint32_t*>(g_state.hfi_dbg_queue->getBytesNoCopy());
    
    // Configure queue table
    uint64_t cmd_phys = g_state.hfi_cmd_queue->getPhysicalAddress();
    uint64_t resp_phys = g_state.hfi_resp_queue->getPhysicalAddress();
    uint64_t dbg_phys = g_state.hfi_dbg_queue->getPhysicalAddress();
    
    hfi_write(HFI_QUEUE_TABLE, (uint32_t)cmd_phys);
    hfi_write(HFI_QUEUE_TABLE + 4, (uint32_t)(cmd_phys >> 32));
    hfi_write(HFI_QUEUE_TABLE_SIZE, queue_size);
    
    hfi_write(HFI_QUEUE_STATUS, (uint32_t)resp_phys);
    hfi_write(HFI_QUEUE_STATUS + 4, (uint32_t)(resp_phys >> 32));
    hfi_write(HFI_QUEUE_STATUS_SIZE, queue_size);
    
    // Enable HFI
    hfi_write(HFI_IRQ_MASK, 0xFFFFFFFF);
    hfi_write(HFI_BOOT, 1);
    
    // Wait for HFI ready
    for (int i = 0; i < 1000; i++) {
        if (hfi_read(HFI_BOOT) & 0x80000000) break;
        IOSleep(1);
    }
    
    g_state.hfi_cmd_wptr = 0;
    g_state.hfi_resp_rptr = 0;
    g_state.hfi_dbg_rptr = 0;
    
    return true;
}

// ─── HFI Command Submission ──────────────────────────────────────────────

static bool adreno750_hfi_send_cmd(uint32_t cmd_id, uint32_t *data, uint32_t data_dwords) {
    if (g_state.hfi_cmd_wptr >= 1024) return false;  // Queue full
    
    uint32_t *cmd = &g_state.hfi_cmd[g_state.hfi_cmd_wptr * 8];
    cmd[0] = cmd_id;
    cmd[1] = data_dwords;
    for (uint32_t i = 0; i < data_dwords && i < 6; i++) {
        cmd[2 + i] = data[i];
    }
    
    g_state.hfi_cmd_wptr++;
    
    // Ring doorbell
    gmu_write(GMU_CM3_INT_SET, 1 << 0);  // HFI command interrupt
    
    return true;
}

static bool adreno750_hfi_wait_resp(uint32_t cmd_id, uint32_t *resp, uint32_t max_resp_dwords, uint32_t timeout_ms) {
    uint64_t deadline;
    nanoseconds_to_absolutetime((uint64_t)timeout_ms * NSEC_PER_MSEC, &deadline);
    deadline += mach_absolute_time();
    
    while (mach_absolute_time() < deadline) {
        if (g_state.hfi_resp_rptr < 1024) {
            uint32_t *r = &g_state.hfi_resp[g_state.hfi_resp_rptr * 8];
            if (r[0] == cmd_id) {
                uint32_t resp_dwords = r[1];
                if (resp_dwords <= max_resp_dwords) {
                    for (uint32_t i = 0; i < resp_dwords; i++) {
                        resp[i] = r[2 + i];
                    }
                }
                g_state.hfi_resp_rptr++;
                return true;
            }
            g_state.hfi_resp_rptr++;
        }
    }
    
    return false;
}

// ─── GPU Ringbuffer Setup ────────────────────────────────────────────────

static bool adreno750_init_ringbuffers(void) {
    for (int i = 0; i < 2; i++) {
        g_state.rb_size[i] = 0x10000;  // 64 KiB
        
        g_state.rb_desc[i] = IOBufferMemoryDescriptor::withCapacity(g_state.rb_size[i], kIODirectionOutIn);
        if (!g_state.rb_desc[i]) return false;
        
        g_state.rb_virt[i] = static_cast<uint32_t*>(g_state.rb_desc[i]->getBytesNoCopy());
        g_state.rb_phys[i] = g_state.rb_desc[i]->getPhysicalAddress();
        
        // Configure ringbuffer
        gpu_write(GPU_CP_RB_BASE + i * 0x14, (uint32_t)g_state.rb_phys[i]);
        gpu_write(GPU_CP_RB_BASE_HI + i * 0x14, (uint32_t)(g_state.rb_phys[i] >> 32));
        gpu_write(GPU_CP_RB_CNTL + i * 0x14, (g_state.rb_size[i] / 4) | (1 << 31));  // Enable
        gpu_write(GPU_CP_RB_RPTR + i * 0x14, 0);
        gpu_write(GPU_CP_RB_WPTR + i * 0x14, 0);
    }
    
    return true;
}

// ─── SMMU Initialization ────────────────────────────────────────────────

static bool adreno750_init_smmu(void) {
    // Read SMMU capabilities
    uint32_t idr0 = smmu_read(SMMU_IDR0);
    uint32_t idr1 = smmu_read(SMMU_IDR1);
    
    g_state.smmu_page_size = (idr1 >> 31) ? 0x10000 : 0x1000;
    uint32_t pages = 2u << ((idr1 >> 28) & 7);
    g_state.smmu_num_contexts = idr1 & 255;
    g_state.smmu_context_base = pages * g_state.smmu_page_size;
    
    IOLog("Adreno750: SMMU page_size=0x%x, pages=%u, contexts=%u, ctx_base=0x%x\n",
          g_state.smmu_page_size, pages, g_state.smmu_num_contexts, g_state.smmu_context_base);
    
    // Enable SMMU
    smmu_write(SMMU_CR0, 1);  // SMMU enable
    
    // Configure context bank 0 for GPU
    smmu_write(SMMU_CB_SCTLR(0), 0x5);  // Enable, 4KB granules, stage 2
    smmu_write(SMMU_CB_TTBR0_LO(0), 0);
    smmu_write(SMMU_CB_TTBR0_HI(0), 0);
    smmu_write(SMMU_CB_TCR(0), 0x80000000 | (39 << 0) | (1 << 31));  // 48-bit VA, 4KB
    
    // Configure stream mapping
    for (int i = 0; i < 6; i++) {
        smmu_write(SMMU_SMR(i), i + 1);  // Stream i -> context 1
        smmu_write(SMMU_S2CR(i), 1);     // Stage 2 translation
    }
    
    g_state.smmu_initialized = true;
    return true;
}

// ─── DCVS (Dynamic Clock/Voltage Scaling) ──────────────────────────────

static void adreno750_set_freq(uint32_t freq_mhz) {
    if (freq_mhz == g_state.current_freq_mhz) return;
    
    // Send HFI DCVS command
    uint32_t data[2] = { freq_mhz, 0 };
    adreno750_hfi_send_cmd(HFI_CMD_DCVS, data, 2);
    
    uint32_t resp[4];
    adreno750_hfi_wait_resp(HFI_CMD_DCVS, resp, 4, 100);
    
    g_state.current_freq_mhz = freq_mhz;
    IOLog("Adreno750: DCVS -> %u MHz\n", freq_mhz);
}

static void adreno750_set_bus_bw(uint32_t ddr_bw, uint32_t noc_bw) {
    uint32_t data[3] = { ddr_bw, noc_bw, 0 };
    adreno750_hfi_send_cmd(HFI_CMD_BUS, data, 3);
    
    uint32_t resp[4];
    adreno750_hfi_wait_resp(HFI_CMD_BUS, resp, 4, 100);
}

// ─── Initialization ────────────────────────────────────────────────────

extern "C" void adreno750_init(void) {
    IOLog("Adreno750: Initializing SM8650 Adreno 750 (Gen 7.9.1)\n");
    
    // Map registers
    g_state.gcc_base = (uint32_t)ml_io_map(GCC_BASE, 0x100000);
    g_state.gpucc_base = (uint32_t)ml_io_map(GPUCC_BASE, GPUCC_SIZE);
    g_state.gmu_base = (uint32_t)ml_io_map(GMU_BASE, GMU_SIZE);
    g_state.gpu_base = (uint32_t)ml_io_map(GPU_BASE, GPU_SIZE);
    g_state.smmu_base = (uint32_t)ml_io_map(GPU_SMMU_BASE, GPU_SMMU_SIZE);
    g_state.zap_base = (uint32_t)ml_io_map(ZAP_BASE, ZAP_SIZE);
    
    if (!g_state.gcc_base || !g_state.gpucc_base || !g_state.gmu_base ||
        !g_state.gpu_base || !g_state.smmu_base) {
        IOLog("Adreno750: Failed to map registers\n");
        return;
    }
    
    // Create lock
    lck_grp_t *grp = lck_grp_alloc_init("adreno750", LCK_GRP_ATTR_NULL);
    lck_mtx_attr_t attr;
    lck_mtx_attr_init(&attr);
    g_state.lock = lck_mtx_alloc_init(grp, &attr);
    lck_mtx_attr_free(&attr);
    lck_grp_free(grp);
    
    // Create workloop
    g_state.workloop = IOWorkLoop::workLoop();
    g_state.cmd_gate = IOCommandGate::commandGate(g_state.workloop);
    
    // Enable clocks
    adreno750_enable_clocks();
    
    // Power on CX
    if (!adreno750_power_on_cx()) {
        IOLog("Adreno750: CX power on failed\n");
        return;
    }
    
    // Load GMU firmware
    if (!adreno750_load_gmu_firmware()) {
        IOLog("Adreno750: GMU firmware load failed\n");
        return;
    }
    
    // Start GMU
    if (!adreno750_start_gmu()) {
        IOLog("Adreno750: GMU start failed\n");
        return;
    }
    
    // Initialize HFI
    if (!adreno750_init_hfi()) {
        IOLog("Adreno750: HFI init failed\n");
        return;
    }
    
    // Power on GX
    if (!adreno750_power_on_gx()) {
        IOLog("Adreno750: GX power on failed\n");
        return;
    }
    
    // Initialize ringbuffers
    if (!adreno750_init_ringbuffers()) {
        IOLog("Adreno750: Ringbuffer init failed\n");
        return;
    }
    
    // Initialize SMMU
    if (!adreno750_init_smmu()) {
        IOLog("Adreno750: SMMU init failed\n");
        return;
    }
    
    // Set initial frequency
    adreno750_set_freq(680);  // 680 MHz default
    
    // Set up interrupts
    // TODO: Register GMU and GPU interrupt handlers
    
    g_state.initialized = true;
    IOLog("Adreno750: Initialized successfully\n");
}

// ─── Shutdown ────────────────────────────────────────────────────────────

extern "C" void adreno750_shutdown(void) {
    if (!g_state.initialized) return;
    
    // Disable interrupts
    // TODO: Remove interrupt handlers
    
    // Power off GX
    adreno750_power_off_gx();
    
    // Power off CX
    adreno750_power_off_cx();
    
    // Disable clocks
    adreno750_disable_clocks()
    
    // Clean up
    if (g_state.hfi_cmd_queue) {
        g_state.hfi_cmd_queue->release();
        g_state.hfi_cmd_queue = nullptr;
    }
    if (g_state.hfi_resp_queue) {
        g_state.hfi_resp_queue->release();
        g_state.hfi_resp_queue = nullptr;
    }
    if (g_state.hfi_dbg_queue) {
        g_state.hfi_dbg_queue->release();
        g_state.hfi_dbg_queue = nullptr;
    }
    
    for (int i = 0; i < 2; i++) {
        if (g_state.rb_desc[i]) {
            g_state.rb_desc[i]->release();
            g_state.rb_desc[i] = nullptr;
        }
    }
    
    if (g_state.gmu_fw_desc) {
        g_state.gmu_fw_desc->release();
        g_state.gmu_fw_desc = nullptr;
    }
    
    if (g_state.lock) {
        lck_mtx_free(g_state.lock);
        g_state.lock = nullptr;
    }
    
    if (g_state.cmd_gate) {
        g_state.cmd_gate->release();
        g_state.cmd_gate = nullptr;
    }
    if (g_state.workloop) {
        g_state.workloop->release();
        g_state.workloop = nullptr;
    }
    
    // Unmap registers
    if (g_state.gcc_base) ml_io_unmap((vm_offset_t)g_state.gcc_base, 0x100000);
    if (g_state.gpucc_base) ml_io_unmap((vm_offset_t)g_state.gpucc_base, GPUCC_SIZE);
    if (g_state.gmu_base) ml_io_unmap((vm_offset_t)g_state.gmu_base, GMU_SIZE);
    if (g_state.gpu_base) ml_io_unmap((vm_offset_t)g_state.gpu_base, GPU_SIZE);
    if (g_state.smmu_base) ml_io_unmap((vm_offset_t)g_state.smmu_base, GPU_SMMU_SIZE);
    if (g_state.zap_base) ml_io_unmap((vm_offset_t)g_state.zap_base, ZAP_SIZE);
    
    g_state.initialized = false;
    IOLog("Adreno750: Shutdown complete\n");
}

extern "C" bool adreno750_is_initialized(void) {
    return g_state.initialized;
}

// ─── Command Submission ─────────────────────────────────────────────────

extern "C" IOReturn adreno750_submit_command(void *cmd_buffer, uint32_t cmd_size, uint64_t *fence) {
    if (!g_state.initialized) return kIOReturnNotReady;
    if (cmd_size > g_state.rb_size[0]) return kIOReturnBadArgument;
    
    lck_mtx_lock(g_state.lock);
    
    // Copy command to ringbuffer 0
    uint32_t wptr = gpu_read(GPU_CP_RB_WPTR);
    uint32_t rptr = gpu_read(GPU_CP_RB_RPTR);
    uint32_t free_space = (rptr > wptr) ? (rptr - wptr - 1) : (g_state.rb_size[0] - wptr + rptr - 1);
    
    if (cmd_size > free_space) {
        lck_mtx_unlock(g_state.lock);
        return kIOReturnNoSpace;
    }
    
    // Copy command
    uint8_t *rb = (uint8_t*)g_state.rb_virt[0];
    if (wptr + cmd_size <= g_state.rb_size[0]) {
        memcpy(rb + wptr, cmd_buffer, cmd_size);
    } else {
        uint32_t first = g_state.rb_size[0] - wptr;
        memcpy(rb + wptr, cmd_buffer, first);
        memcpy(rb, (uint8_t*)cmd_buffer + first, cmd_size - first);
    }
    
    // Update WPTR
    wptr = (wptr + cmd_size) % g_state.rb_size[0];
    gpu_write(GPU_CP_RB_WPTR, wptr);
    
    // Generate fence
    static uint64_t fence_counter = 1;
    *fence = fence_counter++;
    
    // Ring doorbell
    gpu_write(GPU_CP_HQD_DOORBELL, 1);
    
    lck_mtx_unlock(g_state.lock);
    return kIOReturnSuccess;
}

extern "C" IOReturn adreno750_wait_fence(uint64_t fence, uint32_t timeout_ms) {
    // TODO: Implement fence waiting via GPU interrupts
    // For now, busy wait
    uint64_t deadline;
    nanoseconds_to_absolutetime((uint64_t)timeout_ms * NSEC_PER_MSEC, &deadline);
    deadline += mach_absolute_time();
    
    while (mach_absolute_time() < deadline) {
        // Check if fence completed
        // TODO: Check GPU completion status
    }
    
    return kIOReturnSuccess;
}

// ─── Memory Management ──────────────────────────────────────────────────

extern "C" IOReturn adreno750_alloc_memory(uint64_t size, uint32_t flags, uint64_t *gpu_addr, void **cpu_addr) {
    if (!g_state.initialized) return kIOReturnNotReady;
    
    // Allocate physically contiguous memory
    IOBufferMemoryDescriptor *desc = IOBufferMemoryDescriptor::withCapacity(size, kIODirectionOutIn);
    if (!desc) return kIOReturnNoMemory;
    
    // Map to GPU via SMMU
    uint64_t phys = desc->getPhysicalAddress();
    uint64_t iova = phys;  // 1:1 mapping for now (TODO: proper SMMU mapping)
    
    *gpu_addr = iova;
    *cpu_addr = desc->getBytesNoCopy();
    
    // TODO: Store descriptor for later free
    
    return kIOReturnSuccess;
}

extern "C" IOReturn adreno750_free_memory(uint64_t gpu_addr) {
    // TODO: Free memory and unmap from SMMU
    return kIOReturnSuccess;
}

extern "C" IOReturn adreno750_map_memory(uint64_t gpu_addr, uint64_t size, uint64_t *iova) {
    if (!g_state.smmu_initialized) return kIOReturnNotReady;
    
    // Configure SMMU context bank for this mapping
    // TODO: Implement proper SMMU page table management
    
    *iova = gpu_addr;  // 1:1 for now
    return kIOReturnSuccess;
}

extern "C" IOReturn adreno750_unmap_memory(uint64_t iova, uint64_t size) {
    // TODO: Remove SMMU mapping
    return kIOReturnSuccess;
}