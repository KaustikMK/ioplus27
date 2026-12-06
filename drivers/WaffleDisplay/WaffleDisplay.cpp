/*
 * WaffleDisplay — OnePlus 12 (waffle) Display Driver
 * BOE 6.82" LTPO AMOLED, 1440×3168 (516 PPI), 1–120 Hz adaptive, 4500 nits peak HDR
 * MIPI DSI interface, panel self-refresh (PSR), DSC compression
 */

#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOFramebuffer.h>
#include <IOKit/IOKitKeys.h>
#include <IOKit/IOPlatformExpert.h>
#include <IOKit/graphics/IOGraphicsTypes.h>
#include <IOKit/graphics/IODisplay.h>
#include <IOKit/IOCommandPool.h>
#include <IOKit/IOCommandGate.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/IOInterruptEventSource.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <libkern/libkern.h>
#include <kern/locks.h>
#include <kern/thread.h>
#include <mach/mach_types.h>
#include <vm/vm_kern.h>

// ─── Panel Specifications ────────────────────────────────────────────────

#define WAFFLE_PANEL_WIDTH        1440
#define WAFFLE_PANEL_HEIGHT       3168
#define WAFFLE_PANEL_PPI          516
#define WAFFLE_PANEL_MIN_HZ       1
#define WAFFLE_PANEL_MAX_HZ       120
#define WAFFLE_PANEL_DSI_LANES    4
#define WAFFLE_PANEL_DSC_SLICES   2

// MIPI DSI registers (SM8650 DSI controller)
#define DSI_BASE                  0x0AE00000
#define DSI_SIZE                  0x00100000

#define DSI_HOST_BASE             0x0AF00000
#define DSI_HOST_SIZE             0x00100000

// Panel commands (BOE S6E3FC3)
#define CMD_SLEEP_IN              0x10
#define CMD_SLEEP_OUT             0x11
#define CMD_DISPLAY_ON            0x29
#define CMD_DISPLAY_OFF           0x28
#define CMD_COL_ADDR_SET          0x2A
#define CMD_PAGE_ADDR_SET         0x2B
#define CMD_MEM_WRITE             0x2C
#define CMD_MEM_READ              0x2E
#define CMD_TEAR_EFFECT_ON        0x35
#define CMD_TEAR_EFFECT_OFF       0x34
#define CMD_MCA                   0xE0  // Manual brightness
#define CMD_BRIGHTNESS            0x51
#define CMD_CTRL_DISPLAY          0x53
#define CMD_CABC                  0x55
#define CMD_IDLE_MODE_ON          0x39
#define CMD_IDLE_MODE_OFF         0x38

// LTPO/PSR commands
#define CMD_PSR_ON                0xE2
#define CMD_PSR_OFF               0xE3
#define CMD_FREQ_UPDATE           0xF0

// Gamma/luminance
#define CMD_GAMMA_SET             0x26

// ─── Framebuffer Configuration ────────────────────────────────────────────

#define FB_STRIDE                 (WAFFLE_PANEL_WIDTH * 4)  // BGRA8888
#define FB_SIZE                   (FB_STRIDE * WAFFLE_PANEL_HEIGHT)
#define FB_ALIGN                  0x10000  // 64 KiB alignment for SMMU

#define NUM_FB_BUFFERS            3  // Triple buffering

// ─── Structures ───────────────────────────────────────────────────────────

struct WaffleDisplayTiming {
    uint32_t hactive;
    uint32_t hfront_porch;
    uint32_t hsync_pulse;
    uint32_t hback_porch;
    uint32_t vactive;
    uint32_t vfront_porch;
    uint32_t vsync_pulse;
    uint32_t vback_porch;
    uint32_t pixel_clock_khz;
    uint32_t flags;
};

struct WaffleFramebuffer {
    IOBufferMemoryDescriptor *descriptor;
    uint64_t phys_addr;
    void *virt_addr;
    uint32_t size;
    bool in_use;
    uint64_t fence;
};

struct WaffleDisplayState {
    // Panel
    bool panel_on;
    uint8_t brightness;  // 0-255
    uint32_t refresh_rate;  // 1-120 Hz
    bool psr_enabled;
    bool idle_mode;
    
    // Framebuffers
    WaffleFramebuffer buffers[NUM_FB_BUFFERS];
    uint32_t front_buffer;
    uint32_t back_buffer;
    lck_mtx_t *fb_lock;
    
    // DSI
    uint32_t dsi_host_base;
    uint32_t dsi_base;
    
    // TE (Tearing Effect)
    IOInterruptEventSource *te_interrupt;
    bool te_received;
    
    // Workloop
    IOWorkLoop *workloop;
    IOCommandGate *cmd_gate;
    
    // IOMobileFramebuffer compatibility
    IOMemoryDescriptor *framebuffer_memory;
    IOFramebuffer *framebuffer;
};

// ─── Global State ─────────────────────────────────────────────────────────

static WaffleDisplayState g_state = {};

// ─── Forward Declarations ────────────────────────────────────────────────

extern "C" void waffle_display_init(void);
extern "C" void waffle_display_set_brightness(uint8_t level);
extern "C" uint8_t waffle_display_get_brightness(void);
extern "C" void waffle_display_set_refresh_rate(uint32_t hz);
extern "C" uint32_t waffle_display_get_refresh_rate(void);
extern "C" IOReturn waffle_display_flush(void *surface, uint32_t x, uint32_t y, uint32_t w, uint32_t h);
extern "C" void waffle_display_te_handler(void);

// ─── Panel Initialization Sequence ────────────────────────────────────────

static const uint8_t panel_init_seq[] = {
    // CMD, len, data...
    CMD_SLEEP_OUT, 0,
    // Wait 120ms
    0xFF, 0, 120,  // Special: delay
    
    // Display settings
    0xB0, 1, 0x00,  // Command page 0
    0xC0, 1, 0x10,  // Power control
    0xC1, 1, 0x41,  // VCOM control
    0xC2, 1, 0x33,  // Power control 2
    0xC5, 2, 0x00, 0x28,  // VCOM offset
    
    // Gamma
    CMD_GAMMA_SET, 1, 0x01,
    0xE0, 15, 0x00,0x09,0x0F,0x0E,0x07,0x10,0x0B,0x0A,0x04,0x07,0x0B,0x08,0x0F,0x10,0x0F,
    0xE1, 15, 0x00,0x09,0x0F,0x0E,0x07,0x10,0x0B,0x0A,0x04,0x07,0x0B,0x08,0x0F,0x10,0x0F,
    
    // LTPO/PSR
    0xF0, 5, 0x00, 0x00, 0x00, 0x00, 0x00,  // Frequency update
    0xF2, 1, 0x01,  // Enable 1-120 Hz
    
    // DSC
    0xBE, 1, 0x01,  // DSC enable
    0xBF, 4, 0x00, 0x00, 0x00, 0x00,  // DSC config
    
    // Brightness
    CMD_BRIGHTNESS, 1, 0xCC,  // Default ~80%
    
    // Tearing effect
    CMD_TEAR_EFFECT_ON, 1, 0x00,  // V-blank only
    
    CMD_DISPLAY_ON, 0,
    0xFF, 0, 20,  // Wait 20ms
};

// ─── Helpers ──────────────────────────────────────────────────────────────

static inline uint32_t dsi_read(uint32_t reg) {
    return *(volatile uint32_t*)(g_state.dsi_base + reg);
}

static inline void dsi_write(uint32_t reg, uint32_t val) {
    *(volatile uint32_t*)(g_state.dsi_base + reg) = val;
}

static inline uint32_t dsi_host_read(uint32_t reg) {
    return *(volatile uint32_t*)(g_state.dsi_host_base + reg);
}

static inline void dsi_host_write(uint32_t reg, uint32_t val) {
    *(volatile uint32_t*)(g_state.dsi_host_base + reg) = val;
}

static void dsi_send_cmd(uint8_t cmd, const uint8_t *data, uint32_t len) {
    // Write command to DSI host
    dsi_host_write(0x00, cmd);
    for (uint32_t i = 0; i < len; i += 4) {
        uint32_t val = 0;
        for (uint32_t j = 0; j < 4 && (i + j) < len; j++) {
            val |= (uint32_t)data[i + j] << (j * 8);
        }
        dsi_host_write(0x04 + i, val);
    }
    dsi_host_write(0x08, len | (1 << 31));  // Start transfer
    
    // Wait for completion
    for (int i = 0; i < 10000; i++) {
        if (!(dsi_host_read(0x08) & (1 << 31))) break;
    }
}

static void panel_send_init_seq(void) {
    const uint8_t *p = panel_init_seq;
    while (p < panel_init_seq + sizeof(panel_init_seq)) {
        uint8_t cmd = *p++;
        uint8_t len = *p++;
        
        if (cmd == 0xFF) {  // Delay
            uint16_t ms = *p++ | (*p++ << 8);
            IOSleep(ms);
        } else {
            dsi_send_cmd(cmd, p, len);
            p += len;
        }
    }
}

// ─── Framebuffer Management ──────────────────────────────────────────────

static IOReturn allocate_framebuffers(void) {
    for (int i = 0; i < NUM_FB_BUFFERS; i++) {
        g_state.buffers[i].descriptor = IOBufferMemoryDescriptor::withCapacity(FB_SIZE, kIODirectionOutIn);
        if (!g_state.buffers[i].descriptor) {
            IOLog("WaffleDisplay: Failed to allocate framebuffer %d\n", i);
            return kIOReturnNoMemory;
        }
        
        g_state.buffers[i].virt_addr = g_state.buffers[i].descriptor->getBytesNoCopy();
        g_state.buffers[i].phys_addr = 0;  // Will be mapped via SMMU
        g_state.buffers[i].size = FB_SIZE;
        g_state.buffers[i].in_use = false;
        g_state.buffers[i].fence = 0;
    }
    
    // Create contiguous memory descriptor for IOMobileFramebuffer
    g_state.framebuffer_memory = IOBufferMemoryDescriptor::withCapacity(FB_SIZE * NUM_FB_BUFFERS, kIODirectionOutIn);
    if (!g_state.framebuffer_memory) {
        return kIOReturnNoMemory;
    }
    
    return kIOReturnSuccess;
}

static void free_framebuffers(void) {
    for (int i = 0; i < NUM_FB_BUFFERS; i++) {
        if (g_state.buffers[i].descriptor) {
            g_state.buffers[i].descriptor->release();
            g_state.buffers[i].descriptor = nullptr;
        }
    }
    if (g_state.framebuffer_memory) {
        g_state.framebuffer_memory->release();
        g_state.framebuffer_memory = nullptr;
    }
}

static uint32_t acquire_back_buffer(void) {
    lck_mtx_lock(g_state.fb_lock);
    
    // Find free buffer
    for (int i = 0; i < NUM_FB_BUFFERS; i++) {
        uint32_t idx = (g_state.front_buffer + 1 + i) % NUM_FB_BUFFERS;
        if (!g_state.buffers[idx].in_use) {
            g_state.buffers[idx].in_use = true;
            g_state.back_buffer = idx;
            lck_mtx_unlock(g_state.fb_lock);
            return idx;
        }
    }
    
    lck_mtx_unlock(g_state.fb_lock);
    return UINT32_MAX;
}

static void release_front_buffer(void) {
    lck_mtx_lock(g_state.fb_lock);
    g_state.buffers[g_state.front_buffer].in_use = false;
    g_state.front_buffer = g_state.back_buffer;
    lck_mtx_unlock(g_state.fb_lock);
}

// ─── TE Interrupt Handler ────────────────────────────────────────────────

static void te_interrupt_handler(OSObject *owner, IOInterruptEventSource *src, int count) {
    g_state.te_received = true;
    
    // Signal frame swap
    if (g_state.cmd_gate) {
        g_state.cmd_gate->commandWakeup((IOCommand *)WaffleDisplay::teSignal, nullptr);
    }
}

// ─── Display Initialization ──────────────────────────────────────────────

extern "C" void waffle_display_init(void) {
    IOLog("WaffleDisplay: Initializing BOE 6.82\" LTPO AMOLED\n");
    
    // Map DSI registers
    g_state.dsi_base = (uint32_t)ml_io_map(DSI_BASE, DSI_SIZE);
    g_state.dsi_host_base = (uint32_t)ml_io_map(DSI_HOST_BASE, DSI_HOST_SIZE);
    
    if (!g_state.dsi_base || !g_state.dsi_host_base) {
        IOLog("WaffleDisplay: Failed to map DSI registers\n");
        return;
    }
    
    // Allocate framebuffers
    IOReturn ret = allocate_framebuffers();
    if (ret != kIOReturnSuccess) {
        IOLog("WaffleDisplay: Framebuffer allocation failed: %x\n", ret);
        return;
    }
    
    // Create lock
    lck_grp_t *grp = lck_grp_alloc_init("waffle_display", LCK_GRP_ATTR_NULL);
    lck_mtx_attr_t attr;
    lck_mtx_attr_init(&attr);
    g_state.fb_lock = lck_mtx_alloc_init(grp, &attr);
    lck_mtx_attr_free(&attr);
    lck_grp_free(grp);
    
    // Create workloop and command gate
    g_state.workloop = IOWorkLoop::workLoop();
    g_state.cmd_gate = IOCommandGate::commandGate(g_state.workloop);
    
    // Configure DSI host
    dsi_host_write(0x10, WAFFLE_PANEL_DSI_LANES | (1 << 8));  // 4 lanes, enable
    dsi_host_write(0x14, 0x00000000);  // Reset
    dsi_host_write(0x14, 0x00000001);  // Release reset
    
    // Configure DSI PHY
    dsi_write(0x20, 0x00000001);  // PHY enable
    dsi_write(0x24, 0x00000000);  // PHY config
    
    // Send panel init sequence
    panel_send_init_seq();
    
    // Set up TE interrupt
    // TODO: Register GPIO interrupt for TE signal
    
    // Initialize state
    g_state.panel_on = true;
    g_state.brightness = 0xCC;  // ~80%
    g_state.refresh_rate = 120;
    g_state.psr_enabled = true;
    g_state.idle_mode = false;
    g_state.front_buffer = 0;
    g_state.back_buffer = 1;
    g_state.buffers[0].in_use = true;
    g_state.buffers[1].in_use = true;
    g_state.te_received = false;
    
    IOLog("WaffleDisplay: Initialized %dx%d@%dHz, triple-buffered\n",
          WAFFLE_PANEL_WIDTH, WAFFLE_PANEL_HEIGHT, g_state.refresh_rate);
}

// ─── Brightness Control ──────────────────────────────────────────────────

extern "C" void waffle_display_set_brightness(uint8_t level) {
    if (!g_state.panel_on) return;
    
    // Send brightness command
    dsi_send_cmd(CMD_BRIGHTNESS, &level, 1);
    g_state.brightness = level;
    
    IOLog("WaffleDisplay: Brightness set to %d\n", level);
}

extern "C" uint8_t waffle_display_get_brightness(void) {
    return g_state.brightness;
}

// ─── Refresh Rate Control ────────────────────────────────────────────────

extern "C" void waffle_display_set_refresh_rate(uint32_t hz) {
    if (hz < WAFFLE_PANEL_MIN_HZ) hz = WAFFLE_PANEL_MIN_HZ;
    if (hz > WAFFLE_PANEL_MAX_HZ) hz = WAFFLE_PANEL_MAX_HZ;
    
    // Send frequency update command
    uint8_t data[5] = {
        (uint8_t)(hz & 0xFF),
        (uint8_t)((hz >> 8) & 0xFF),
        0x00, 0x00, 0x00
    };
    dsi_send_cmd(CMD_FREQ_UPDATE, data, 5);
    
    g_state.refresh_rate = hz;
    IOLog("WaffleDisplay: Refresh rate set to %d Hz\n", hz);
}

extern "C" uint32_t waffle_display_get_refresh_rate(void) {
    return g_state.refresh_rate;
}

// ─── Framebuffer Flush ───────────────────────────────────────────────────

extern "C" IOReturn waffle_display_flush(void *surface, uint32_t x, uint32_t y, uint32_t w, uint32_t h) {
    // Acquire back buffer
    uint32_t idx = acquire_back_buffer();
    if (idx == UINT32_MAX) {
        return kIOReturnBusy;
    }
    
    // Copy dirty region from surface to back buffer
    // surface is the IOSurface backing the layer
    // For now, full buffer copy (TODO: dirty rect)
    uint8_t *src = (uint8_t*)surface;
    uint8_t *dst = (uint8_t*)g_state.buffers[idx].virt_addr;
    
    // Copy with stride
    for (uint32_t row = y; row < y + h; row++) {
        memcpy(dst + row * FB_STRIDE + x * 4,
               src + row * FB_STRIDE + x * 4,
               w * 4);
    }
    
    // Wait for TE if needed
    if (g_state.te_received) {
        // Submit to DSI for scanout
        dsi_host_write(0x18, g_state.buffers[idx].phys_addr);
        dsi_host_write(0x1C, FB_SIZE);
        dsi_host_write(0x08, 1 | (1 << 31));  // Start transfer
        
        // Wait for transfer
        for (int i = 0; i < 10000; i++) {
            if (!(dsi_host_read(0x08) & (1 << 31))) break;
        }
        
        g_state.te_received = false;
        release_front_buffer();
    }
    
    return kIOReturnSuccess;
}

// ─── IOMobileFramebuffer Compatibility ───────────────────────────────────

// These functions provide the IOMobileFramebuffer interface
// that iOS expects for display composition

extern "C" IOReturn waffle_display_get_modes(IOItemCount *count, IODisplayModeID **modes) {
    static IODisplayModeID mode = 1;
    *count = 1;
    *modes = &mode;
    return kIOReturnSuccess;
}

extern "C" IOReturn waffle_display_get_mode_info(IODisplayModeID mode, IODisplayModeInfo *info) {
    if (mode != 1) return kIOReturnBadArgument;
    
    info->width = WAFFLE_PANEL_WIDTH;
    info->height = WAFFLE_PANEL_HEIGHT;
    info->depth = 32;
    info->refreshRate = 120.0;
    info->flags = kIOScaleRotateNone | kIOScaleStretchToFit;
    return kIOReturnSuccess;
}

extern "C" IOReturn waffle_display_set_mode(IODisplayModeID mode, IOOptionBits options) {
    if (mode != 1) return kIOReturnBadArgument;
    return kIOReturnSuccess;
}

extern "C" IOReturn waffle_display_get_gamma_table(IOGammaTable *table) {
    // Return linear gamma
    for (int i = 0; i < 256; i++) {
        table->red[i] = table->green[i] = table->blue[i] = i << 8;
    }
    return kIOReturnSuccess;
}

extern "C" IOReturn waffle_display_set_gamma_table(const IOGammaTable *table) {
    // TODO: Apply gamma
    return kIOReturnSuccess;
}

// ─── Power Management ────────────────────────────────────────────────────

extern "C" IOReturn waffle_display_set_power_state(IOPowerStateFlags flags, IOPowerStateFlags *newFlags) {
    if (flags & kIOPowerStateOn) {
        if (!g_state.panel_on) {
            dsi_send_cmd(CMD_SLEEP_OUT, nullptr, 0);
            IOSleep(120);
            dsi_send_cmd(CMD_DISPLAY_ON, nullptr, 0);
            g_state.panel_on = true;
        }
    } else {
        if (g_state.panel_on) {
            dsi_send_cmd(CMD_DISPLAY_OFF, nullptr, 0);
            dsi_send_cmd(CMD_SLEEP_IN, nullptr, 0);
            g_state.panel_on = false;
        }
    }
    return kIOReturnSuccess;
}

// ─── Cleanup ──────────────────────────────────────────────────────────────

extern "C" void waffle_display_shutdown(void) {
    waffle_display_set_power_state(0, nullptr);
    free_framebuffers();
    
    if (g_state.fb_lock) {
        lck_mtx_free(g_state.fb_lock);
        g_state.fb_lock = nullptr;
    }
    
    if (g_state.cmd_gate) {
        g_state.cmd_gate->release();
        g_state.cmd_gate = nullptr;
    }
    
    if (g_state.workloop) {
        g_state.workloop->release();
        g_state.workloop = nullptr;
    }
    
    if (g_state.dsi_base) {
        ml_io_unmap((vm_offset_t)g_state.dsi_base, DSI_SIZE);
    }
    if (g_state.dsi_host_base) {
        ml_io_unmap((vm_offset_t)g_state.dsi_host_base, DSI_HOST_SIZE);
    }
    
    IOLog("WaffleDisplay: Shutdown complete\n");
}