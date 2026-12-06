/*
 * WaffleButtons — OnePlus 12 (waffle) Buttons Driver
 * Volume Up, Volume Down, Power, Alert Slider (3-position)
 * GPIO interrupt-driven, HID keyboard/buttons interface
 */

#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOInterruptEventSource.h>
#include <IOKit/IOCommandGate.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/hid/IOHIDDevice.h>
#include <IOKit/hid/IOHIDKeys.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <libkern/libkern.h>
#include <kern/locks.h>

// ─── GPIO Definitions ───────────────────────────────────────────────────

// GPIO pins (from qarzis/ios-waffle and OnePlus 12 schematics)
#define GPIO_VOL_UP               45
#define GPIO_VOL_DOWN             46
#define GPIO_POWER                47
#define GPIO_ALERT_SLIDER_1       48  // Position 1 (Ring)
#define GPIO_ALERT_SLIDER_2       49  // Position 2 (Vibrate)
#define GPIO_ALERT_SLIDER_3       50  // Position 3 (Silent)

// Button HID usage codes
#define HID_USAGE_VOL_UP          0xE9
#define HID_USAGE_VOL_DOWN        0xEA
#define HID_USAGE_POWER           0x81
#define HID_USAGE_MUTE            0xE2
#define HID_USAGE_SILENT          0x8B  // Custom: Silent mode
#define HID_USAGE_VIBRATE         0x8C  // Custom: Vibrate mode

// Alert slider positions
#define ALERT_SLIDER_RING         0  // Position 1: Ring (all sounds)
#define ALERT_SLIDER_VIBRATE      1  // Position 2: Vibrate
#define ALERT_SLIDER_SILENT       2  // Position 3: Silent

// ─── HID Report Descriptor ──────────────────────────────────────────────

static const uint8_t hid_report_desc[] = {
    0x05, 0x01,        // Usage Page (Generic Desktop)
    0x09, 0x80,        // Usage (System Control)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x01,        //   Report ID (1) - System Control
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x01,        //   Logical Maximum (1)
    0x75, 0x01,        //   Report Size (1)
    0x95, 0x01,        //   Report Count (1)
    0x09, 0x81,        //   Usage (Power Down)
    0x81, 0x02,        //   Input (Data,Var,Abs)
    0x09, 0x82,        //   Usage (Sleep)
    0x81, 0x02,        //   Input (Data,Var,Abs)
    0x09, 0x83,        //   Usage (Wake Up)
    0x81, 0x02,        //   Input (Data,Var,Abs)
    0x09, 0xE2,        //   Usage (Mute)
    0x81, 0x02,        //   Input (Data,Var,Abs)
    0x09, 0xE9,        //   Usage (Volume Up)
    0x81, 0x02,        //   Input (Data,Var,Abs)
    0x09, 0xEA,        //   Usage (Volume Down)
    0x81, 0x02,        //   Input (Data,Var,Abs)
    0x95, 0x02,        //   Report Count (2)
    0x81, 0x03,        //   Input (Const,Var,Abs) - padding
    
    0x05, 0x0C,        // Usage Page (Consumer)
    0x09, 0xE0,        // Usage (Volume Up)
    0x09, 0xE1,        // Usage (Volume Down)
    0x81, 0x02,        // Input (Data,Var,Abs)
    0x95, 0x06,        // Report Count (6)
    0x81, 0x03,        // Input (Const,Var,Abs) - padding
    0xC0,              // End Collection
    
    0x05, 0x01,        // Usage Page (Generic Desktop)
    0x09, 0x06,        // Usage (Keyboard)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x02,        //   Report ID (2) - Keyboard/Alert Slider
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x01,        //   Logical Maximum (1)
    0x75, 0x01,        //   Report Size (1)
    0x95, 0x01,        //   Report Count (1)
    0x09, 0xE2,        //   Usage (Mute)
    0x81, 0x02,        //   Input (Data,Var,Abs)
    0x05, 0x0C,        //   Usage Page (Consumer)
    0x09, 0x8B,        //   Usage (Silent Mode) - custom
    0x81, 0x02,        //   Input (Data,Var,Abs)
    0x09, 0x8C,        //   Usage (Vibrate Mode) - custom
    0x81, 0x02,        //   Input (Data,Var,Abs)
    0x95, 0x06,        //   Report Count (6)
    0x81, 0x03,        //   Input (Const,Var,Abs) - padding
    0xC0               // End Collection
};

// ─── State ────────────────────────────────────────────────────────────────

struct WaffleButtonState {
    // GPIO interrupt sources
    IOInterruptEventSource *vol_up_int;
    IOInterruptEventSource *vol_down_int;
    IOInterruptEventSource *power_int;
    IOInterruptEventSource *alert_slider_int[3];
    
    // Current states
    bool vol_up_pressed;
    bool vol_down_pressed;
    bool power_pressed;
    uint8_t alert_slider_pos;  // 0=Ring, 1=Vibrate, 2=Silent
    
    // HID
    IOHIDDevice *hid_device;
    IOMemoryDescriptor *report_descriptor;
    
    // Workloop
    IOWorkLoop *workloop;
    IOCommandGate *cmd_gate;
    
    // Lock
    lck_mtx_t *lock;
    
    // Debounce timers
    uint64_t last_vol_up_time;
    uint64_t last_vol_down_time;
    uint64_t last_power_time;
    uint64_t last_alert_slider_time;
    
    // Initialized
    bool initialized;
};

static WaffleButtonState g_state = {};

// ─── Debounce Configuration ──────────────────────────────────────────────

#define DEBOUNCE_MS             20  // 20ms debounce

// ─── Forward Declarations ────────────────────────────────────────────────

extern "C" void waffle_buttons_init(void);
extern "C" void waffle_buttons_shutdown(void);
extern "C" bool waffle_buttons_is_initialized(void);
extern "C" uint8_t waffle_buttons_get_alert_slider(void);

// ─── GPIO Helpers ─────────────────────────────────────────────────────────

static inline bool gpio_read(uint32_t pin) {
    // TODO: Use QcomGpioLib to read GPIO
    // For now, return false
    return false;
}

static inline void gpio_configure_interrupt(uint32_t pin, uint32_t trigger, void (*handler)(void)) {
    // TODO: Use QcomGpioLib to configure interrupt
}

static inline uint64_t get_time_ms(void) {
    uint64_t ns;
    absolutetime_to_nanoseconds(mach_absolute_time(), &ns);
    return ns / NSEC_PER_MSEC;
}

// ─── Interrupt Handlers ──────────────────────────────────────────────────

static void vol_up_handler(void *ref) {
    uint64_t now = get_time_ms();
    if (now - g_state.last_vol_up_time < DEBOUNCE_MS) return;
    g_state.last_vol_up_time = now;
    
    bool pressed = gpio_read(GPIO_VOL_UP);
    if (pressed != g_state.vol_up_pressed) {
        g_state.vol_up_pressed = pressed;
        send_hid_report(1, HID_USAGE_VOL_UP, pressed);
    }
}

static void vol_down_handler(void *ref) {
    uint64_t now = get_time_ms();
    if (now - g_state.last_vol_down_time < DEBOUNCE_MS) return;
    g_state.last_vol_down_time = now;
    
    bool pressed = gpio_read(GPIO_VOL_DOWN);
    if (pressed != g_state.vol_down_pressed) {
        g_state.vol_down_pressed = pressed;
        send_hid_report(1, HID_USAGE_VOL_DOWN, pressed);
    }
}

static void power_handler(void *ref) {
    uint64_t now = get_time_ms();
    if (now - g_state.last_power_time < DEBOUNCE_MS) return;
    g_state.last_power_time = now;
    
    bool pressed = gpio_read(GPIO_POWER);
    if (pressed != g_state.power_pressed) {
        g_state.power_pressed = pressed;
        send_hid_report(1, HID_USAGE_POWER, pressed);
    }
}

static void alert_slider_handler(void *ref) {
    uint64_t now = get_time_ms();
    if (now - g_state.last_alert_slider_time < DEBOUNCE_MS) return;
    g_state.last_alert_slider_time = now;
    
    // Read all three positions
    bool pos1 = gpio_read(GPIO_ALERT_SLIDER_1);
    bool pos2 = gpio_read(GPIO_ALERT_SLIDER_2);
    bool pos3 = gpio_read(GPIO_ALERT_SLIDER_3);
    
    uint8_t new_pos = g_state.alert_slider_pos;
    if (pos1) new_pos = ALERT_SLIDER_RING;
    else if (pos2) new_pos = ALERT_SLIDER_VIBRATE;
    else if (pos3) new_pos = ALERT_SLIDER_SILENT;
    
    if (new_pos != g_state.alert_slider_pos) {
        g_state.alert_slider_pos = new_pos;
        
        // Send HID report for alert slider change
        switch (new_pos) {
            case ALERT_SLIDER_RING:
                send_hid_report(2, HID_USAGE_MUTE, 0);  // Unmute
                break;
            case ALERT_SLIDER_VIBRATE:
                send_hid_report(2, HID_USAGE_VIBRATE, 1);
                break;
            case ALERT_SLIDER_SILENT:
                send_hid_report(2, HID_USAGE_SILENT, 1);
                break;
        }
    }
}

// ─── HID Report Sending ──────────────────────────────────────────────────

static void send_hid_report(uint8_t report_id, uint16_t usage, bool pressed) {
    if (!g_state.hid_device) return;
    
    uint8_t report[2] = { report_id, pressed ? 1 : 0 };
    g_state.hid_device->handleReport(kIOHIDReportTypeInput, report, sizeof(report), 0, 0, 0);
    
    // Also send key up after short delay for momentary buttons
    if (report_id == 1 && usage != HID_USAGE_POWER) {
        // Schedule key release
        // TODO: Use timer
    }
}

// ─── Initialization ──────────────────────────────────────────────────────

extern "C" void waffle_buttons_init(void) {
    IOLog("WaffleButtons: Initializing volume, power, alert slider\n");
    
    // Configure GPIOs
    // TODO: Use QcomGpioLib
    
    // Set up interrupts
    gpio_configure_interrupt(GPIO_VOL_UP, 3, vol_up_handler);  // Both edges
    gpio_configure_interrupt(GPIO_VOL_DOWN, 3, vol_down_handler);
    gpio_configure_interrupt(GPIO_POWER, 3, power_handler);
    gpio_configure_interrupt(GPIO_ALERT_SLIDER_1, 3, alert_slider_handler);
    gpio_configure_interrupt(GPIO_ALERT_SLIDER_2, 3, alert_slider_handler);
    gpio_configure_interrupt(GPIO_ALERT_SLIDER_3, 3, alert_slider_handler);
    
    // Read initial alert slider position
    bool pos1 = gpio_read(GPIO_ALERT_SLIDER_1);
    bool pos2 = gpio_read(GPIO_ALERT_SLIDER_2);
    bool pos3 = gpio_read(GPIO_ALERT_SLIDER_3);
    
    if (pos1) g_state.alert_slider_pos = ALERT_SLIDER_RING;
    else if (pos2) g_state.alert_slider_pos = ALERT_SLIDER_VIBRATE;
    else if (pos3) g_state.alert_slider_pos = ALERT_SLIDER_SILENT;
    
    IOLog("WaffleButtons: Alert slider initial position: %d\n", g_state.alert_slider_pos);
    
    // Create lock
    lck_grp_t *grp = lck_grp_alloc_init("waffle_buttons", LCK_GRP_ATTR_NULL);
    lck_mtx_attr_t attr;
    lck_mtx_attr_init(&attr);
    g_state.lock = lck_mtx_alloc_init(grp, &attr);
    lck_mtx_attr_free(&attr);
    lck_grp_free(grp);
    
    // Create workloop and command gate
    g_state.workloop = IOWorkLoop::workLoop();
    g_state.cmd_gate = IOCommandGate::commandGate(g_state.workloop);
    
    // Create HID device
    g_state.report_descriptor = IOBufferMemoryDescriptor::withCapacity(sizeof(hid_report_desc), kIODirectionOut);
    if (g_state.report_descriptor) {
        memcpy(g_state.report_descriptor->getBytesNoCopy(), hid_report_desc, sizeof(hid_report_desc));
    }
    
    // TODO: Create IOHIDDevice
    
    g_state.initialized = true;
    IOLog("WaffleButtons: Initialized (alert slider: %d)\n", g_state.alert_slider_pos);
}

// ─── Shutdown ────────────────────────────────────────────────────────────

extern "C" void waffle_buttons_shutdown(void) {
    if (!g_state.initialized) return;
    
    // Disable interrupts
    // TODO: Use QcomGpioLib
    
    if (g_state.hid_device) {
        g_state.hid_device->release();
        g_state.hid_device = nullptr;
    }
    
    if (g_state.report_descriptor) {
        g_state.report_descriptor->release();
        g_state.report_descriptor = nullptr;
    }
    
    if (g_state.cmd_gate) {
        g_state.cmd_gate->release();
        g_state.cmd_gate = nullptr;
    }
    
    if (g_state.workloop) {
        g_state.workloop->release();
        g_state.workloop = nullptr;
    }
    
    if (g_state.lock) {
        lck_mtx_free(g_state.lock);
        g_state.lock = nullptr;
    }
    
    g_state.initialized = false;
    IOLog("WaffleButtons: Shutdown complete\n");
}

extern "C" bool waffle_buttons_is_initialized(void) {
    return g_state.initialized;
}

extern "C" uint8_t waffle_buttons_get_alert_slider(void) {
    return g_state.alert_slider_pos;
}

// ─── IOHIDDevice Interface ───────────────────────────────────────────────

extern "C" IOReturn waffle_buttons_get_report(IOMemoryDescriptor *report, IOHIDReportType type, uint32_t report_id) {
    if (type != kIOHIDReportTypeInput) return kIOReturnUnsupported;
    
    uint8_t report_data[2] = { report_id, 0 };
    
    lck_mtx_lock(g_state.lock);
    
    if (report_id == 1) {  // System Control
        report_data[1] = (g_state.power_pressed ? 1 : 0) |
                         (g_state.vol_up_pressed ? 2 : 0) |
                         (g_state.vol_down_pressed ? 4 : 0);
    } else if (report_id == 2) {  // Alert Slider
        switch (g_state.alert_slider_pos) {
            case ALERT_SLIDER_RING:    report_data[1] = 1; break;
            case ALERT_SLIDER_VIBRATE: report_data[1] = 2; break;
            case ALERT_SLIDER_SILENT:  report_data[1] = 4; break;
        }
    }
    
    lck_mtx_unlock(g_state.lock);
    
    report->writeBytes(0, report_data, sizeof(report_data));
    return kIOReturnSuccess;
}

extern "C" IOReturn waffle_buttons_set_report(IOMemoryDescriptor *report, IOHIDReportType type, uint32_t report_id) {
    return kIOReturnUnsupported;
}

extern "C" IOReturn waffle_buttons_get_report_descriptor(IOMemoryDescriptor *descriptor) {
    if (g_state.report_descriptor) {
        descriptor->writeBytes(0, g_state.report_descriptor->getBytesNoCopy(), sizeof(hid_report_desc));
        return kIOReturnSuccess;
    }
    return kIOReturnError;
}