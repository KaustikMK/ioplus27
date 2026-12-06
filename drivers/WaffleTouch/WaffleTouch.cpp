/*
 * WaffleTouch — OnePlus 12 (waffle) Touch Driver
 * Synaptics S3910 in-display optical fingerprint + touch controller
 * I2C interface, HID over I2C, interrupt-driven
 */

#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOInterruptEventSource.h>
#include <IOKit/IOCommandGate.h>
#include <IOKit/IOWorkLoop.h>
#include <IOKit/hid/IOHIDDevice.h>
#include <IOKit/hid/IOHIDInterface.h>
#include <IOKit/hid/IOHIDKeys.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <libkern/libkern.h>
#include <kern/locks.h>
#include <kern/thread.h>

// ─── S3910 Register Map ─────────────────────────────────────────────────

#define S3910_I2C_ADDR            0x20  // 7-bit address

// Registers
#define REG_DEVICE_ID             0x0000
#define REG_FIRMWARE_VERSION      0x0004
#define REG_CONFIG_ID             0x0008
#define REG_STATUS                0x0010
#define REG_INT_STATUS            0x0014
#define REG_INT_MASK              0x0018
#define REG_TOUCH_COUNT           0x0020
#define REG_TOUCH_DATA            0x0024
#define REG_GESTURE_DATA          0x0100
#define REG_FINGERPRINT_STATUS    0x0200
#define REG_FINGERPRINT_DATA      0x0204

// Status bits
#define STATUS_READY              0x01
#define STATUS_BUSY               0x02
#define STATUS_ERROR              0x04

// Interrupt bits
#define INT_TOUCH                 0x01
#define INT_GESTURE               0x02
#define INT_FINGERPRINT           0x04
#define INT_ERROR                 0x08

// Touch data structure (per touch point)
struct S3910TouchPoint {
    uint16_t x;
    uint16_t y;
    uint16_t pressure;
    uint16_t major_axis;
    uint16_t minor_axis;
    uint8_t  orientation;
    uint8_t  touch_id;
    uint8_t  state;  // 0=up, 1=down, 2=move
    uint8_t  reserved;
};

// Max touch points
#define MAX_TOUCH_POINTS          10

// ─── HID Report Descriptor ──────────────────────────────────────────────

static const uint8_t hid_report_desc[] = {
    0x05, 0x0D,        // Usage Page (Digitizer)
    0x09, 0x04,        // Usage (Touch Screen)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x01,        //   Report ID (1)
    0x09, 0x22,        //   Usage (Finger)
    0xA1, 0x02,        //   Collection (Logical)
    0x09, 0x42,        //     Usage (Tip Switch)
    0x15, 0x00,        //     Logical Minimum (0)
    0x25, 0x01,        //     Logical Maximum (1)
    0x75, 0x01,        //     Report Size (1)
    0x95, 0x01,        //     Report Count (1)
    0x81, 0x02,        //     Input (Data,Var,Abs)
    0x09, 0x32,        //     Usage (In Range)
    0x81, 0x02,        //     Input (Data,Var,Abs)
    0x09, 0x47,        //     Usage (Confidence)
    0x81, 0x02,        //     Input (Data,Var,Abs)
    0x95, 0x05,        //     Report Count (5)
    0x81, 0x03,        //     Input (Const,Var,Abs) - padding
    0x75, 0x08,        //     Report Size (8)
    0x95, 0x01,        //     Report Count (1)
    0x09, 0x51,        //     Usage (Contact Identifier)
    0x25, 0x0A,        //     Logical Maximum (10)
    0x81, 0x02,        //     Input (Data,Var,Abs)
    0x75, 0x10,        //     Report Size (16)
    0x95, 0x01,        //     Report Count (1)
    0x09, 0x30,        //     Usage (Tip Pressure)
    0x25, 0xFF, 0xFF,  //     Logical Maximum (65535)
    0x81, 0x02,        //     Input (Data,Var,Abs)
    0x05, 0x01,        //     Usage Page (Generic Desktop)
    0x55, 0x0E,        //     Unit Exponent (-2)
    0x65, 0x13,        //     Unit (SI Linear: Distance)
    0x35, 0x00,        //     Physical Minimum (0)
    0x46, 0xA0, 0x0F,  //     Physical Maximum (4000) - 1440*2.77
    0x26, 0xA0, 0x0F,  //     Logical Maximum (4000)
    0x75, 0x10,        //     Report Size (16)
    0x09, 0x30,        //     Usage (X)
    0x95, 0x01,        //     Report Count (1)
    0x81, 0x02,        //     Input (Data,Var,Abs)
    0x46, 0x50, 0x22,  //     Physical Maximum (8784) - 3168*2.77
    0x26, 0x50, 0x22,  //     Logical Maximum (8784)
    0x09, 0x31,        //     Usage (Y)
    0x81, 0x02,        //     Input (Data,Var,Abs)
    0xC0,              //   End Collection
    0xC0               // End Collection
};

// ─── State ────────────────────────────────────────────────────────────────

struct WaffleTouchState {
    // I2C
    uint32_t i2c_bus;
    uint32_t i2c_addr;
    
    // Interrupt
    IOInterruptEventSource *interrupt_source;
    uint32_t gpio_int;
    
    // Touch data
    S3910TouchPoint current_touches[MAX_TOUCH_POINTS];
    uint8_t touch_count;
    uint8_t max_touch_id;
    
    // Fingerprint
    bool fp_enrolled;
    bool fp_authenticating;
    
    // HID
    IOHIDDevice *hid_device;
    IOMemoryDescriptor *report_descriptor;
    
    // Workloop
    IOWorkLoop *workloop;
    IOCommandGate *cmd_gate;
    
    // Lock
    lck_mtx_t *lock;
    
    // Initialized
    bool initialized;
};

static WaffleTouchState g_state = {};

// ─── Forward Declarations ────────────────────────────────────────────────

extern "C" void waffle_touch_init(void);
extern "C" void waffle_touch_shutdown(void);
extern "C" bool waffle_touch_is_initialized(void);

// ─── I2C Helpers ──────────────────────────────────────────────────────────

static IOReturn i2c_read(uint16_t reg, uint8_t *data, uint32_t len) {
    // TODO: Use QcomI2cLib to read from I2C bus
    // For now, return mock data
    return kIOReturnSuccess;
}

static IOReturn i2c_write(uint16_t reg, const uint8_t *data, uint32_t len) {
    // TODO: Use QcomI2cLib to write to I2C bus
    return kIOReturnSuccess;
}

static IOReturn i2c_read_reg(uint16_t reg, uint32_t *val) {
    uint8_t data[4];
    IOReturn ret = i2c_read(reg, data, 4);
    if (ret == kIOReturnSuccess) {
        *val = data[0] | (data[1] << 8) | (data[2] << 16) | (data[3] << 24);
    }
    return ret;
}

static IOReturn i2c_write_reg(uint16_t reg, uint32_t val) {
    uint8_t data[4] = {
        (uint8_t)(val & 0xFF),
        (uint8_t)((val >> 8) & 0xFF),
        (uint8_t)((val >> 16) & 0xFF),
        (uint8_t)((val >> 24) & 0xFF)
    };
    return i2c_write(reg, data, 4);
}

// ─── Touch Processing ────────────────────────────────────────────────────

static void process_touch_data(void) {
    uint32_t status;
    if (i2c_read_reg(REG_INT_STATUS, &status) != kIOReturnSuccess) {
        return;
    }
    
    if (!(status & INT_TOUCH)) {
        return;
    }
    
    // Clear interrupt
    i2c_write_reg(REG_INT_STATUS, INT_TOUCH);
    
    // Read touch count
    uint32_t count_reg;
    i2c_read_reg(REG_TOUCH_COUNT, &count_reg);
    uint8_t count = count_reg & 0xF;
    
    lck_mtx_lock(g_state.lock);
    
    // Read touch points
    for (uint8_t i = 0; i < count && i < MAX_TOUCH_POINTS; i++) {
        uint8_t data[12];
        i2c_read(REG_TOUCH_DATA + i * 12, data, 12);
        
        S3910TouchPoint *tp = &g_state.current_touches[i];
        tp->x = data[0] | (data[1] << 8);
        tp->y = data[2] | (data[3] << 8);
        tp->pressure = data[4] | (data[5] << 8);
        tp->major_axis = data[6] | (data[7] << 8);
        tp->minor_axis = data[8] | (data[9] << 8);
        tp->orientation = data[10];
        tp->touch_id = data[11] & 0xF;
        tp->state = (data[11] >> 4) & 0x3;
    }
    
    g_state.touch_count = count;
    
    lck_mtx_unlock(g_state.lock);
    
    // Send HID report
    send_hid_report();
}

static void send_hid_report(void) {
    if (!g_state.hid_device) return;
    
    // Build HID report
    uint8_t report[1 + MAX_TOUCH_POINTS * 8];  // Report ID + touch points
    report[0] = 1;  // Report ID
    
    lck_mtx_lock(g_state.lock);
    
    for (uint8_t i = 0; i < g_state.touch_count && i < MAX_TOUCH_POINTS; i++) {
        S3910TouchPoint *tp = &g_state.current_touches[i];
        uint8_t *r = &report[1 + i * 8];
        
        // Byte 0: Tip switch | In range | Confidence | 5 bits padding
        r[0] = (tp->state != 0) | ((tp->state != 0) << 1) | (1 << 2);
        
        // Byte 1: Contact ID
        r[1] = tp->touch_id;
        
        // Bytes 2-3: Pressure (16-bit)
        r[2] = tp->pressure & 0xFF;
        r[3] = (tp->pressure >> 8) & 0xFF;
        
        // Bytes 4-5: X (16-bit)
        r[4] = tp->x & 0xFF;
        r[5] = (tp->x >> 8) & 0xFF;
        
        // Bytes 6-7: Y (16-bit)
        r[6] = tp->y & 0xFF;
        r[7] = (tp->y >> 8) & 0xFF;
    }
    
    lck_mtx_unlock(g_state.lock);
    
    // Send to HID system
    g_state.hid_device->handleReport(kIOHIDReportTypeInput, report, sizeof(report), 0, 0, 0);
}

// ─── Fingerprint Processing ──────────────────────────────────────────────

static void process_fingerprint_data(void) {
    uint32_t status;
    if (i2c_read_reg(REG_INT_STATUS, &status) != kIOReturnSuccess) {
        return;
    }
    
    if (!(status & INT_FINGERPRINT)) {
        return;
    }
    
    // Clear interrupt
    i2c_write_reg(REG_INT_STATUS, INT_FINGERPRINT);
    
    // Read fingerprint status
    uint32_t fp_status;
    i2c_read_reg(REG_FINGERPRINT_STATUS, &fp_status);
    
    // TODO: Handle fingerprint enrollment/authentication
    IOLog("WaffleTouch: Fingerprint event: status=0x%08x\n", fp_status);
}

// ─── Interrupt Handler ───────────────────────────────────────────────────

static void interrupt_handler(OSObject *owner, IOInterruptEventSource *src, int count) {
    if (!g_state.initialized) return;
    
    uint32_t int_status;
    if (i2c_read_reg(REG_INT_STATUS, &int_status) != kIOReturnSuccess) {
        return;
    }
    
    if (int_status & INT_TOUCH) {
        process_touch_data();
    }
    
    if (int_status & INT_FINGERPRINT) {
        process_fingerprint_data();
    }
    
    if (int_status & INT_GESTURE) {
        // TODO: Process gesture
    }
    
    if (int_status & INT_ERROR) {
        IOLog("WaffleTouch: Error interrupt\n");
        i2c_write_reg(REG_INT_STATUS, INT_ERROR);
    }
}

// ─── Initialization ──────────────────────────────────────────────────────

extern "C" void waffle_touch_init(void) {
    IOLog("WaffleTouch: Initializing Synaptics S3910\n");
    
    // Initialize I2C
    // TODO: Use QcomI2cLib to get I2C bus handle
    g_state.i2c_bus = 0;  // I2C bus number
    g_state.i2c_addr = S3910_I2C_ADDR;
    
    // Read device ID
    uint32_t device_id;
    if (i2c_read_reg(REG_DEVICE_ID, &device_id) == kIOReturnSuccess) {
        IOLog("WaffleTouch: Device ID: 0x%08x\n", device_id);
    }
    
    // Read firmware version
    uint32_t fw_version;
    if (i2c_read_reg(REG_FIRMWARE_VERSION, &fw_version) == kIOReturnSuccess) {
        IOLog("WaffleTouch: Firmware version: 0x%08x\n", fw_version);
    }
    
    // Configure touch controller
    // Enable touch reporting
    i2c_write_reg(REG_INT_MASK, INT_TOUCH | INT_FINGERPRINT | INT_GESTURE);
    
    // Set touch resolution (1440x3168)
    // TODO: Write resolution registers
    
    // Create lock
    lck_grp_t *grp = lck_grp_alloc_init("waffle_touch", LCK_GRP_ATTR_NULL);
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
    
    // TODO: Create IOHIDDevice with report descriptor
    // g_state.hid_device = IOHIDDevice::withReportDescriptor(...);
    
    // Set up interrupt
    // TODO: Get GPIO interrupt number and register handler
    // g_state.interrupt_source = IOInterruptEventSource::interruptEventSource(
    //     g_state.workloop, OSMemberFunctionCast(IOInterruptEventAction, this, &WaffleTouch::interrupt_handler),
    //     gpio_int);
    // g_state.workloop->addEventSource(g_state.interrupt_source);
    // g_state.interrupt_source->enable();
    
    g_state.initialized = true;
    IOLog("WaffleTouch: Initialized\n");
}

// ─── Shutdown ────────────────────────────────────────────────────────────

extern "C" void waffle_touch_shutdown(void) {
    if (!g_state.initialized) return;
    
    // Disable interrupts
    i2c_write_reg(REG_INT_MASK, 0);
    
    // Clean up
    if (g_state.interrupt_source) {
        g_state.workloop->removeEventSource(g_state.interrupt_source);
        g_state.interrupt_source->release();
        g_state.interrupt_source = nullptr;
    }
    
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
    IOLog("WaffleTouch: Shutdown complete\n");
}

extern "C" bool waffle_touch_is_initialized(void) {
    return g_state.initialized;
}

// ─── IOHIDDevice Interface ───────────────────────────────────────────────

// These functions implement the IOHIDDevice interface for iOS

extern "C" IOReturn waffle_touch_get_report(IOMemoryDescriptor *report, IOHIDReportType type, uint32_t report_id) {
    if (type != kIOHIDReportTypeInput) return kIOReturnUnsupported;
    
    // Build current touch report
    uint8_t report_data[1 + MAX_TOUCH_POINTS * 8];
    report_data[0] = 1;  // Report ID
    
    lck_mtx_lock(g_state.lock);
    
    for (uint8_t i = 0; i < g_state.touch_count && i < MAX_TOUCH_POINTS; i++) {
        S3910TouchPoint *tp = &g_state.current_touches[i];
        uint8_t *r = &report_data[1 + i * 8];
        
        r[0] = (tp->state != 0) | ((tp->state != 0) << 1) | (1 << 2);
        r[1] = tp->touch_id;
        r[2] = tp->pressure & 0xFF;
        r[3] = (tp->pressure >> 8) & 0xFF;
        r[4] = tp->x & 0xFF;
        r[5] = (tp->x >> 8) & 0xFF;
        r[6] = tp->y & 0xFF;
        r[7] = (tp->y >> 8) & 0xFF;
    }
    
    lck_mtx_unlock(g_state.lock);
    
    report->writeBytes(0, report_data, sizeof(report_data));
    return kIOReturnSuccess;
}

extern "C" IOReturn waffle_touch_set_report(IOMemoryDescriptor *report, IOHIDReportType type, uint32_t report_id) {
    return kIOReturnUnsupported;
}

extern "C" IOReturn waffle_touch_get_report_descriptor(IOMemoryDescriptor *descriptor) {
    if (g_state.report_descriptor) {
        descriptor->writeBytes(0, g_state.report_descriptor->getBytesNoCopy(), sizeof(hid_report_desc));
        return kIOReturnSuccess;
    }
    return kIOReturnError;
}