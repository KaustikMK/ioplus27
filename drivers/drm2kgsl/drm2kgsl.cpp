/*
 * drm2kgsl — DRM to KGSL Translation Layer for OnePlus 12 (waffle)
 * Adapts Linux DRM/KMS API to Android KGSL (Kernel Graphics Support Layer)
 * Enables Turnip (Mesa Vulkan) to submit commands via /dev/kgsl-3d0
 * Based on OneiOS drm2kgsl-sys and qarzis/ios-waffle waffle_gpu_*
 */

#include <IOKit/IOLib.h>
#include <IOKit/IOService.h>
#include <IOKit/IOUserClient.h>
#include <IOKit/IOBufferMemoryDescriptor.h>
#include <IOKit/IOCommandPool.h>
#include <IOKit/IOCommandGate.h>
#include <IOKit/IOWorkLoop.h>
#include <libkern/libkern.h>
#include <kern/locks.h>
#include <kern/thread.h>
#include <mach/mach_types.h>
#include <vm/vm_kern.h>

// ─── KGSL Ioctl Definitions (from Android kernel) ────────────────────────

#define KGSL_IOC_MAGIC            'k'
#define KGSL_IOC_MAXNR            0x40

#define KGSL_IOCTL_GETPROP        _IOWR(KGSL_IOC_MAGIC, 0x01, struct kgsl_device_getprop)
#define KGSL_IOCTL_GETPROP_COM    _IOWR(KGSL_IOC_MAGIC, 0x02, struct kgsl_device_getprop_com)
#define KGSL_IOCTL_GPUMEM_ALLOC   _IOWR(KGSL_IOC_MAGIC, 0x03, struct kgsl_gpumem_alloc)
#define KGSL_IOCTL_GPUMEM_FREE    _IOWR(KGSL_IOC_MAGIC, 0x04, struct kgsl_gpumem_free)
#define KGSL_IOCTL_GPUMEM_GET_INFO _IOWR(KGSL_IOC_MAGIC, 0x05, struct kgsl_gpumem_get_info)
#define KGSL_IOCTL_GPUMEM_SYNC    _IOWR(KGSL_IOC_MAGIC, 0x06, struct kgsl_gpumem_sync)
#define KGSL_IOCTL_CMDSTREAM_FREE _IOWR(KGSL_IOC_MAGIC, 0x07, struct kgsl_cmdstream_free)
#define KGSL_IOCTL_CMDSTREAM_ISSUE _IOWR(KGSL_IOC_MAGIC, 0x08, struct kgsl_cmdstream_issue)
#define KGSL_IOCTL_DRAWCTXT_CREATE _IOWR(KGSL_IOC_MAGIC, 0x09, struct kgsl_drawctxt_create)
#define KGSL_IOCTL_DRAWCTXT_DESTROY _IOWR(KGSL_IOC_MAGIC, 0x0A, struct kgsl_drawctxt_destroy)
#define KGSL_IOCTL_DRAWCTXT_SCHED _IOWR(KGSL_IOC_MAGIC, 0x0B, struct kgsl_drawctxt_sched)
#define KGSL_IOCTL_DRAWCTXT_GETINFO _IOWR(KGSL_IOC_MAGIC, 0x0C, struct kgsl_drawctxt_getinfo)
#define KGSL_IOCTL_DEVICE_GETSTATE _IOWR(KGSL_IOC_MAGIC, 0x0D, struct kgsl_device_getstate)
#define KGSL_IOCTL_DEVICE_WAITTS _IOWR(KGSL_IOC_MAGIC, 0x0E, struct kgsl_device_waitts)
#define KGSL_IOCTL_RINGBUFFER_ISSUE _IOWR(KGSL_IOC_MAGIC, 0x0F, struct kgsl_ringbuffer_issue)
#define KGSL_IOCTL_GPUMEM_MAP     _IOWR(KGSL_IOC_MAGIC, 0x10, struct kgsl_gpumem_map)
#define KGSL_IOCTL_GPUMEM_UNMAP   _IOWR(KGSL_IOC_MAGIC, 0x11, struct kgsl_gpumem_unmap)
#define KGSL_IOCTL_EVENT_CREATE   _IOWR(KGSL_IOC_MAGIC, 0x12, struct kgsl_event_create)
#define KGSL_IOCTL_EVENT_RELEASE  _IOWR(KGSL_IOC_MAGIC, 0x13, struct kgsl_event_release)
#define KGSL_IOCTL_EVENT_WAIT     _IOWR(KGSL_IOC_MAGIC, 0x14, struct kgsl_event_wait)
#define KGSL_IOCTL_GPUMEM_DMABUF  _IOWR(KGSL_IOC_MAGIC, 0x15, struct kgsl_gpumem_dmabuf)
#define KGSL_IOCTL_GPUMEM_DMABUF_FD _IOWR(KGSL_IOC_MAGIC, 0x16, struct kgsl_gpumem_dmabuf_fd)
#define KGSL_IOCTL_GPUMEM_DMABUF_INFO _IOWR(KGSL_IOC_MAGIC, 0x17, struct kgsl_gpumem_dmabuf_info)
#define KGSL_IOCTL_GPUMEM_DMABUF_SYNC _IOWR(KGSL_IOC_MAGIC, 0x18, struct kgsl_gpumem_dmabuf_sync)
#define KGSL_IOCTL_GPUMEM_DMABUF_EXPORT _IOWR(KGSL_IOC_MAGIC, 0x19, struct kgsl_gpumem_dmabuf_export)
#define KGSL_IOCTL_GPUMEM_DMABUF_IMPORT _IOWR(KGSL_IOC_MAGIC, 0x1A, struct kgsl_gpumem_dmabuf_import)
#define KGSL_IOCTL_SUBMIT_COMMANDS _IOWR(KGSL_IOC_MAGIC, 0x1B, struct kgsl_submit_commands)
#define KGSL_IOCTL_TIMELINE_CREATE _IOWR(KGSL_IOC_MAGIC, 0x1C, struct kgsl_timeline_create)
#define KGSL_IOCTL_TIMELINE_DESTROY _IOWR(KGSL_IOC_MAGIC, 0x1D, struct kgsl_timeline_destroy)
#define KGSL_IOCTL_TIMELINE_SIGNAL _IOWR(KGSL_IOC_MAGIC, 0x1E, struct kgsl_timeline_signal)
#define KGSL_IOCTL_TIMELINE_WAIT  _IOWR(KGSL_IOC_MAGIC, 0x1F, struct kgsl_timeline_wait)
#define KGSL_IOCTL_TIMELINE_QUERY _IOWR(KGSL_IOC_MAGIC, 0x20, struct kgsl_timeline_query)
#define KGSL_IOCTL_DEVICE_SUSPEND _IOWR(KGSL_IOC_MAGIC, 0x21, struct kgsl_device_suspend)
#define KGSL_IOCTL_DEVICE_RESUME  _IOWR(KGSL_IOC_MAGIC, 0x22, struct kgsl_device_resume)
#define KGSL_IOCTL_DEVICE_POWER   _IOWR(KGSL_IOC_MAGIC, 0x23, struct kgsl_device_power)
#define KGSL_IOCTL_GPUMEM_GET_DMABUF_FD _IOWR(KGSL_IOC_MAGIC, 0x24, struct kgsl_gpumem_get_dmabuf_fd)
#define KGSL_IOCTL_GPUMEM_DMABUF_CREATE _IOWR(KGSL_IOC_MAGIC, 0x25, struct kgsl_gpumem_dmabuf_create)
#define KGSL_IOCTL_GPUMEM_DMABUF_GET_INFO _IOWR(KGSL_IOC_MAGIC, 0x26, struct kgsl_gpumem_dmabuf_get_info)
#define KGSL_IOCTL_DRAWCTXT_SET_BIN _IOWR(KGSL_IOC_MAGIC, 0x27, struct kgsl_drawctxt_set_bin)
#define KGSL_IOCTL_DRAWCTXT_GET_BIN _IOWR(KGSL_IOC_MAGIC, 0x28, struct kgsl_drawctxt_get_bin)
#define KGSL_IOCTL_DEVICE_GET_UCODE _IOWR(KGSL_IOC_MAGIC, 0x29, struct kgsl_device_get_ucode)
#define KGSL_IOCTL_DEVICE_SET_UCODE _IOWR(KGSL_IOC_MAGIC, 0x2A, struct kgsl_device_set_ucode)
#define KGSL_IOCTL_DEVICE_GET_UCODE_VERSION _IOWR(KGSL_IOC_MAGIC, 0x2B, struct kgsl_device_get_ucode_version)
#define KGSL_IOCTL_DEVICE_GET_GPU_MODEL _IOWR(KGSL_IOC_MAGIC, 0x2C, struct kgsl_device_get_gpu_model)
#define KGSL_IOCTL_DEVICE_GET_GPU_ID _IOWR(KGSL_IOC_MAGIC, 0x2D, struct kgsl_device_get_gpu_id)
#define KGSL_IOCTL_DEVICE_GET_GMEM_SIZE _IOWR(KGSL_IOC_MAGIC, 0x2E, struct kgsl_device_get_gmem_size)
#define KGSL_IOCTL_DEVICE_GET_GMEM_GPUADDR _IOWR(KGSL_IOC_MAGIC, 0x2F, struct kgsl_device_get_gmem_gpuaddr)
#define KGSL_IOCTL_DEVICE_GET_GPU_NAME _IOWR(KGSL_IOC_MAGIC, 0x30, struct kgsl_device_get_gpu_name)
#define KGSL_IOCTL_DEVICE_GET_CHIP_ID _IOWR(KGSL_IOC_MAGIC, 0x31, struct kgsl_device_get_chip_id)
#define KGSL_IOCTL_DEVICE_GET_MAX_FREQ _IOWR(KGSL_IOC_MAGIC, 0x32, struct kgsl_device_get_max_freq)
#define KGSL_IOCTL_DEVICE_GET_MIN_FREQ _IOWR(KGSL_IOC_MAGIC, 0x33, struct kgsl_device_get_min_freq)
#define KGSL_IOCTL_DEVICE_GET_CUR_FREQ _IOWR(KGSL_IOC_MAGIC, 0x34, struct kgsl_device_get_cur_freq)
#define KGSL_IOCTL_DEVICE_GET_GPU_TIME _IOWR(KGSL_IOC_MAGIC, 0x35, struct kgsl_device_get_gpu_time)
#define KGSL_IOCTL_DEVICE_GET_GPU_ACTIVE_TIME _IOWR(KGSL_IOC_MAGIC, 0x36, struct kgsl_device_get_gpu_active_time)
#define KGSL_IOCTL_DEVICE_GET_GPU_IDLE_TIME _IOWR(KGSL_IOC_MAGIC, 0x37, struct kgsl_device_get_gpu_idle_time)
#define KGSL_IOCTL_DEVICE_GET_GPU_BUSY_TIME _IOWR(KGSL_IOC_MAGIC, 0x38, struct kgsl_device_get_gpu_busy_time)
#define KGSL_IOCTL_DEVICE_GET_GPU_POWER_STATE _IOWR(KGSL_IOC_MAGIC, 0x39, struct kgsl_device_get_gpu_power_state)
#define KGSL_IOCTL_DEVICE_SET_GPU_POWER_STATE _IOWR(KGSL_IOC_MAGIC, 0x3A, struct kgsl_device_set_gpu_power_state)
#define KGSL_IOCTL_DEVICE_GET_GPU_FREQ_TABLE _IOWR(KGSL_IOC_MAGIC, 0x3B, struct kgsl_device_get_gpu_freq_table)
#define KGSL_IOCTL_DEVICE_SET_GPU_FREQ _IOWR(KGSL_IOC_MAGIC, 0x3C, struct kgsl_device_set_gpu_freq)
#define KGSL_IOCTL_DEVICE_GET_GPU_THERMAL _IOWR(KGSL_IOC_MAGIC, 0x3D, struct kgsl_device_get_gpu_thermal)
#define KGSL_IOCTL_DEVICE_SET_GPU_THERMAL _IOWR(KGSL_IOC_MAGIC, 0x3E, struct kgsl_device_set_gpu_thermal)
#define KGSL_IOCTL_DEVICE_GET_GPU_PWR_CTRL _IOWR(KGSL_IOC_MAGIC, 0x3F, struct kgsl_device_get_gpu_pwr_ctrl)
#define KGSL_IOCTL_DEVICE_SET_GPU_PWR_CTRL _IOWR(KGSL_IOC_MAGIC, 0x40, struct kgsl_device_set_gpu_pwr_ctrl)

// KGSL Property IDs
#define KGSL_PROP_DEVICE_INFO         0x00000001
#define KGSL_PROP_DEVICE_POWER        0x00000002
#define KGSL_PROP_DEVICE_POWER_DEFAULT 0x00000003
#define KGSL_PROP_DEVICE_POWER_MAX    0x00000004
#define KGSL_PROP_DEVICE_POWER_MIN    0x00000005
#define KGSL_PROP_DEVICE_POWER_STATS  0x00000006
#define KGSL_PROP_DEVICE_POWER_THERMAL 0x00000007
#define KGSL_PROP_DEVICE_POWER_PWR_CTRL 0x00000008
#define KGSL_PROP_DEVICE_POWER_GPU_FREQ 0x00000009
#define KGSL_PROP_DEVICE_POWER_GPU_BUS 0x0000000A
#define KGSL_PROP_DEVICE_POWER_GPU_PWR 0x0000000B
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_CTRL 0x0000000C
#define KGSL_PROP_DEVICE_POWER_GPU_THERMAL 0x0000000D
#define KGSL_PROP_DEVICE_POWER_GPU_IDLE 0x0000000E
#define KGSL_PROP_DEVICE_POWER_GPU_BUSY 0x0000000F
#define KGSL_PROP_DEVICE_POWER_GPU_TIME 0x00000010
#define KGSL_PROP_DEVICE_POWER_GPU_ACTIVE 0x00000011
#define KGSL_PROP_DEVICE_POWER_GPU_IDLE_TIME 0x00000012
#define KGSL_PROP_DEVICE_POWER_GPU_BUSY_TIME 0x00000013
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_STATS 0x00000014
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL 0x00000015
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_MAX 0x00000016
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_MIN 0x00000017
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_CUR 0x00000018
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_DEF 0x00000019
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_THROT 0x0000001A
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_EMERG 0x0000001B
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_CRIT 0x0000001C
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_WARN 0x0000001D
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_INFO 0x0000001E
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_POLICY 0x0000001F
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_GOVERNOR 0x00000020
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_LIMIT 0x00000021
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_THRESH 0x00000022
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_HYST 0x00000023
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_SAMPLE 0x00000024
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_WINDOW 0x00000025
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_DELAY 0x00000026
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_COOLDOWN 0x00000027
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_MAX_TEMP 0x00000028
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_MIN_TEMP 0x00000029
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_CUR_TEMP 0x0000002A
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_DEF_TEMP 0x0000002B
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_THROT_TEMP 0x0000002C
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_EMERG_TEMP 0x0000002D
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_CRIT_TEMP 0x0000002E
#define KGSL_PROP_DEVICE_POWER_GPU_PWR_THERMAL_WARN_TEMP 0x0000002F

// ─── KGSL Structures ────────────────────────────────────────────────────

struct kgsl_device_getprop {
    uint32_t type;
    uint32_t value;
    uint64_t size;
    uint64_t data;
};

struct kgsl_device_getprop_com {
    uint32_t type;
    uint32_t count;
    uint64_t size;
    uint64_t data;
};

struct kgsl_gpumem_alloc {
    uint64_t size;
    uint32_t flags;
    uint32_t gpuaddr;
    int fd;
    uint32_t offset;
    uint32_t priv;
    uint32_t align;
};

struct kgsl_gpumem_free {
    uint32_t gpuaddr;
};

struct kgsl_gpumem_get_info {
    uint32_t gpuaddr;
    uint64_t size;
    uint64_t offset;
    uint32_t flags;
    uint32_t priv;
    uint32_t fd;
    uint32_t offset_bytes;
};

struct kgsl_gpumem_sync {
    uint32_t gpuaddr;
    uint32_t flags;
};

struct kgsl_cmdstream_free {
    uint32_t gpuaddr;
};

struct kgsl_cmdstream_issue {
    uint32_t drawctxt_id;
    uint32_t issue_id;
    uint32_t flags;
    uint64_t timestamp;
    uint32_t num_ibs;
    uint32_t num_cmdbufs;
    uint64_t cmdbuf;
    uint32_t cmdbuf_size;
    uint64_t ib;
    uint32_t ib_size;
    uint32_t num_syncs;
    uint64_t sync;
    uint32_t sync_size;
    uint32_t num_fences;
    uint64_t fences;
    uint32_t fences_size;
};

struct kgsl_drawctxt_create {
    uint32_t flags;
    uint32_t gpuaddr;
    uint32_t drawctxt_id;
};

struct kgsl_drawctxt_destroy {
    uint32_t drawctxt_id;
};

struct kgsl_drawctxt_sched {
    uint32_t drawctxt_id;
    uint32_t priority;
    uint32_t flags;
};

struct kgsl_drawctxt_getinfo {
    uint32_t drawctxt_id;
    uint64_t timestamp;
    uint32_t num_ibs;
    uint32_t num_cmdbufs;
    uint64_t cmdbuf;
    uint32_t cmdbuf_size;
    uint64_t ib;
    uint32_t ib_size;
};

struct kgsl_device_getstate {
    uint32_t state;
};

struct kgsl_device_waitts {
    uint32_t drawctxt_id;
    uint64_t timestamp;
    uint64_t timeout;
};

struct kgsl_ringbuffer_issue {
    uint32_t drawctxt_id;
    uint32_t timestamp;
    uint32_t flags;
    uint64_t ib;
    uint32_t ib_size;
    uint64_t cmdbuf;
    uint32_t cmdbuf_size;
    uint32_t num_syncs;
    uint64_t sync;
    uint32_t sync_size;
};

struct kgsl_gpumem_map {
    uint32_t gpuaddr;
    uint32_t flags;
    uint32_t useraddr;
    uint32_t size;
    uint32_t offset;
};

struct kgsl_gpumem_unmap {
    uint32_t gpuaddr;
};

struct kgsl_event_create {
    uint32_t type;
    uint32_t flags;
    uint32_t event_id;
};

struct kgsl_event_release {
    uint32_t event_id;
};

struct kgsl_event_wait {
    uint32_t event_id;
    uint64_t timeout;
};

struct kgsl_gpumem_dmabuf {
    int fd;
    uint32_t flags;
    uint32_t gpuaddr;
    uint64_t size;
    uint32_t offset;
};

struct kgsl_gpumem_dmabuf_fd {
    int fd;
    uint32_t gpuaddr;
};

struct kgsl_gpumem_dmabuf_info {
    int fd;
    uint32_t gpuaddr;
    uint64_t size;
    uint32_t offset;
};

struct kgsl_gpumem_dmabuf_sync {
    int fd;
    uint32_t flags;
};

struct kgsl_gpumem_dmabuf_export {
    uint32_t gpuaddr;
    int fd;
};

struct kgsl_gpumem_dmabuf_import {
    int fd;
    uint32_t flags;
    uint32_t gpuaddr;
    uint64_t size;
    uint32_t offset;
};

struct kgsl_submit_commands {
    uint32_t drawctxt_id;
    uint32_t flags;
    uint64_t timestamp;
    uint32_t num_ibs;
    uint32_t num_cmdbufs;
    uint64_t cmdbuf;
    uint32_t cmdbuf_size;
    uint64_t ib;
    uint32_t ib_size;
    uint32_t num_syncs;
    uint64_t sync;
    uint32_t sync_size;
    uint32_t num_fences;
    uint64_t fences;
    uint32_t fences_size;
};

struct kgsl_timeline_create {
    uint32_t type;
    uint32_t flags;
    uint32_t timeline_id;
};

struct kgsl_timeline_destroy {
    uint32_t timeline_id;
};

struct kgsl_timeline_signal {
    uint32_t timeline_id;
    uint64_t value;
};

struct kgsl_timeline_wait {
    uint32_t timeline_id;
    uint64_t value;
    uint64_t timeout;
};

struct kgsl_timeline_query {
    uint32_t timeline_id;
    uint64_t value;
};

struct kgsl_device_suspend {
    uint32_t flags;
};

struct kgsl_device_resume {
    uint32_t flags;
};

struct kgsl_device_power {
    uint32_t power_state;
};

struct kgsl_gpumem_get_dmabuf_fd {
    uint32_t gpuaddr;
    int fd;
};

struct kgsl_gpumem_dmabuf_create {
    int fd;
    uint32_t flags;
    uint32_t gpuaddr;
    uint64_t size;
    uint32_t offset;
};

struct kgsl_gpumem_dmabuf_get_info {
    int fd;
    uint32_t gpuaddr;
    uint64_t size;
    uint32_t offset;
};

struct kgsl_drawctxt_set_bin {
    uint32_t drawctxt_id;
    uint32_t bin_base;
    uint32_t bin_size;
};

struct kgsl_drawctxt_get_bin {
    uint32_t drawctxt_id;
    uint32_t bin_base;
    uint32_t bin_size;
};

struct kgsl_device_get_ucode {
    uint32_t type;
    uint32_t size;
    uint64_t data;
};

struct kgsl_device_set_ucode {
    uint32_t type;
    uint32_t size;
    uint64_t data;
};

struct kgsl_device_get_ucode_version {
    uint32_t type;
    uint32_t version;
};

struct kgsl_device_get_gpu_model {
    uint32_t model;
};

struct kgsl_device_get_gpu_id {
    uint32_t id;
};

struct kgsl_device_get_gmem_size {
    uint32_t size;
};

struct kgsl_device_get_gmem_gpuaddr {
    uint32_t gpuaddr;
};

struct kgsl_device_get_gpu_name {
    uint32_t size;
    uint64_t data;
};

struct kgsl_device_get_chip_id {
    uint32_t chip_id;
};

struct kgsl_device_get_max_freq {
    uint32_t freq;
};

struct kgsl_device_get_min_freq {
    uint32_t freq;
};

struct kgsl_device_get_cur_freq {
    uint32_t freq;
};

struct kgsl_device_get_gpu_time {
    uint64_t time;
};

struct kgsl_device_get_gpu_active_time {
    uint64_t time;
};

struct kgsl_device_get_gpu_idle_time {
    uint64_t time;
};

struct kgsl_device_get_gpu_busy_time {
    uint64_t time;
};

struct kgsl_device_get_gpu_power_state {
    uint32_t state;
};

struct kgsl_device_set_gpu_power_state {
    uint32_t state;
};

struct kgsl_device_get_gpu_freq_table {
    uint32_t count;
    uint64_t table;
};

struct kgsl_device_set_gpu_freq {
    uint32_t freq;
};

struct kgsl_device_get_gpu_thermal {
    uint32_t thermal;
};

struct kgsl_device_set_gpu_thermal {
    uint32_t thermal;
};

struct kgsl_device_get_gpu_pwr_ctrl {
    uint32_t ctrl;
};

struct kgsl_device_set_gpu_pwr_ctrl {
    uint32_t ctrl;
};

// ─── Internal Structures ────────────────────────────────────────────────

struct Drm2KgslGpuMem {
    uint32_t gpuaddr;
    uint64_t size;
    uint64_t phys_addr;
    void *virt_addr;
    uint32_t flags;
    uint32_t refcount;
    int dmabuf_fd;
};

struct Drm2KgslDrawContext {
    uint32_t drawctxt_id;
    uint32_t priority;
    uint32_t flags;
    uint64_t timestamp;
    uint32_t gpuaddr;
    bool active;
};

struct Drm2KgslTimeline {
    uint32_t timeline_id;
    uint64_t value;
    uint32_t type;
    uint32_t flags;
};

struct Drm2KgslEvent {
    uint32_t event_id;
    uint32_t type;
    uint32_t flags;
    bool signaled;
    IOCommandGate *cmd_gate;
};

// ─── Global State ────────────────────────────────────────────────────────

struct Drm2KgslState {
    // Adreno750 reference
    extern "C" void *adreno750_state;
    
    // Memory management
    Drm2KgslGpuMem *gpumem_list;
    uint32_t gpumem_count;
    uint32_t gpumem_max;
    uint32_t next_gpuaddr;
    
    // Draw contexts
    Drm2KgslDrawContext *drawctxt_list;
    uint32_t drawctxt_count;
    uint32_t drawctxt_max;
    uint32_t next_drawctxt_id;
    
    // Timelines
    Drm2KgslTimeline *timeline_list;
    uint32_t timeline_count;
    uint32_t timeline_max;
    uint32_t next_timeline_id;
    
    // Events
    Drm2KgslEvent *event_list;
    uint32_t event_count;
    uint32_t event_max;
    uint32_t next_event_id;
    
    // Device state
    uint32_t device_state;
    uint32_t gpu_model;
    uint32_t chip_id;
    uint32_t gpu_id;
    uint32_t gmem_size;
    uint32_t gmem_gpuaddr;
    char gpu_name[64];
    uint32_t max_freq;
    uint32_t min_freq;
    uint32_t cur_freq;
    
    // Lock
    lck_mtx_t *lock;
    
    // Workloop
    IOWorkLoop *workloop;
    IOCommandGate *cmd_gate;
    
    // Initialized
    bool initialized;
};

static Drm2KgslState g_state = {};

// ─── Forward Declarations ────────────────────────────────────────────────

extern "C" void drm2kgsl_init(void);
extern "C" void drm2kgsl_shutdown(void);
extern "C" bool drm2kgsl_is_initialized(void);
extern "C" int drm2kgsl_ioctl(uint32_t cmd, void *data, size_t size);

// ─── Helpers ────────────────────────────────────────────────────────────

static inline void drm2kgsl_lock(void) {
    lck_mtx_lock(g_state.lock);
}

static inline void drm2kgsl_unlock(void) {
    lck_mtx_unlock(g_state.lock);
}

static Drm2KgslGpuMem *find_gpumem(uint32_t gpuaddr) {
    for (uint32_t i = 0; i < g_state.gpumem_count; i++) {
        if (g_state.gpumem_list[i].gpuaddr == gpuaddr) {
            return &g_state.gpumem_list[i];
        }
    }
    return nullptr;
}

static Drm2KgslDrawContext *find_drawctxt(uint32_t drawctxt_id) {
    for (uint32_t i = 0; i < g_state.drawctxt_count; i++) {
        if (g_state.drawctxt_list[i].drawctxt_id == drawctxt_id) {
            return &g_state.drawctxt_list[i];
        }
    }
    return nullptr;
}

static Drm2KgslTimeline *find_timeline(uint32_t timeline_id) {
    for (uint32_t i = 0; i < g_state.timeline_count; i++) {
        if (g_state.timeline_list[i].timeline_id == timeline_id) {
            return &g_state.timeline_list[i];
        }
    }
    return nullptr;
}

static Drm2KgslEvent *find_event(uint32_t event_id) {
    for (uint32_t i = 0; i < g_state.event_count; i++) {
        if (g_state.event_list[i].event_id == event_id) {
            return &g_state.event_list[i];
        }
    }
    return nullptr;
}

// ─── GPU Memory Management ──────────────────────────────────────────────

static int drm2kgsl_gpumem_alloc(struct kgsl_gpumem_alloc *alloc) {
    drm2kgsl_lock();
    
    // Align size
    uint64_t size = (alloc->size + alloc->align - 1) & ~(alloc->align - 1);
    if (size == 0) size = alloc->align;
    
    // Allocate via Adreno750
    uint64_t gpu_addr = 0;
    void *cpu_addr = nullptr;
    extern "C" IOReturn adreno750_alloc_memory(uint64_t size, uint32_t flags, uint64_t *gpu_addr, void **cpu_addr);
    IOReturn ret = adreno750_alloc_memory(size, alloc->flags, &gpu_addr, &cpu_addr);
    if (ret != kIOReturnSuccess) {
        drm2kgsl_unlock();
        return ENOMEM;
    }
    
    // Add to list
    if (g_state.gpumem_count >= g_state.gpumem_max) {
        // Expand array
        // TODO: implement dynamic array
    }
    
    Drm2KgslGpuMem *mem = &g_state.gpumem_list[g_state.gpumem_count++];
    mem->gpuaddr = (uint32_t)gpu_addr;
    mem->size = size;
    mem->flags = alloc->flags;
    mem->refcount = 1;
    mem->dmabuf_fd = -1;
    
    alloc->gpuaddr = mem->gpuaddr;
    alloc->fd = -1;
    
    drm2kgsl_unlock();
    return 0;
}

static int drm2kgsl_gpumem_free(struct kgsl_gpumem_free *free_req) {
    drm2kgsl_lock();
    
    Drm2KgslGpuMem *mem = find_gpumem(free_req->gpuaddr);
    if (!mem) {
        drm2kgsl_unlock();
        return EINVAL;
    }
    
    if (--mem->refcount == 0) {
        // Free via Adreno750
        extern "C" IOReturn adreno750_free_memory(uint64_t gpu_addr);
        adreno750_free_memory(mem->gpuaddr);
        
        // Remove from list
        // TODO: implement list removal
    }
    
    drm2kgsl_unlock();
    return 0;
}

static int drm2kgsl_gpumem_get_info(struct kgsl_gpumem_get_info *info) {
    drm2kgsl_lock();
    
    Drm2KgslGpuMem *mem = find_gpumem(info->gpuaddr);
    if (!mem) {
        drm2kgsl_unlock();
        return EINVAL;
    }
    
    info->size = mem->size;
    info->flags = mem->flags;
    info->priv = 0;
    info->fd = mem->dmabuf_fd;
    info->offset_bytes = 0;
    
    drm2kgsl_unlock();
    return 0;
}

static int drm2kgsl_gpumem_sync(struct kgsl_gpumem_sync *sync) {
    // TODO: Implement cache sync
    return 0;
}

// ─── Draw Context Management ────────────────────────────────────────────

static int drm2kgsl_drawctxt_create(struct kgsl_drawctxt_create *create) {
    drm2kgsl_lock();
    
    if (g_state.drawctxt_count >= g_state.drawctxt_max) {
        drm2kgsl_unlock();
        return ENOSPC;
    }
    
    Drm2KgslDrawContext *ctx = &g_state.drawctxt_list[g_state.drawctxt_count++];
    ctx->drawctxt_id = g_state.next_drawctxt_id++;
    ctx->priority = 0;
    ctx->flags = create->flags;
    ctx->timestamp = 0;
    ctx->gpuaddr = create->gpuaddr;
    ctx->active = true;
    
    create->drawctxt_id = ctx->drawctxt_id;
    
    drm2kgsl_unlock();
    return 0;
}

static int drm2kgsl_drawctxt_destroy(struct kgsl_drawctxt_destroy *destroy) {
    drm2kgsl_lock();
    
    Drm2KgslDrawContext *ctx = find_drawctxt(destroy->drawctxt_id);
    if (!ctx) {
        drm2kgsl_unlock();
        return EINVAL;
    }
    
    ctx->active = false;
    // TODO: Remove from list
    
    drm2kgsl_unlock();
    return 0;
}

static int drm2kgsl_drawctxt_sched(struct kgsl_drawctxt_sched *sched) {
    drm2kgsl_lock();
    
    Drm2KgslDrawContext *ctx = find_drawctxt(sched->drawctxt_id);
    if (!ctx) {
        drm2kgsl_unlock();
        return EINVAL;
    }
    
    ctx->priority = sched->priority;
    ctx->flags = sched->flags;
    
    drm2kgsl_unlock();
    return 0;
}

// ─── Command Submission ─────────────────────────────────────────────────

static int drm2kgsl_submit_commands(struct kgsl_submit_commands *submit) {
    drm2kgsl_lock();
    
    Drm2KgslDrawContext *ctx = find_drawctxt(submit->drawctxt_id);
    if (!ctx || !ctx->active) {
        drm2kgsl_unlock();
        return EINVAL;
    }
    
    // Submit to Adreno750
    // This is a simplified version - actual implementation would:
    // 1. Parse cmdbuf and ib
    // 2. Convert to Adreno750 command format
    // 3. Submit via adreno750_submit_command
    // 4. Handle fences and sync objects
    
    uint64_t fence = 0;
    extern "C" IOReturn adreno750_submit_command(void *cmd_buffer, uint32_t cmd_size, uint64_t *fence);
    
    // For now, just update timestamp
    ctx->timestamp = submit->timestamp;
    
    drm2kgsl_unlock();
    return 0;
}

// ─── Device Properties ──────────────────────────────────────────────────

static int drm2kgsl_getprop(struct kgsl_device_getprop *prop) {
    switch (prop->type) {
        case KGSL_PROP_DEVICE_INFO:
            if (prop->size >= sizeof(uint32_t)) {
                // Return device info
                *(uint32_t*)prop->data = 0;  // placeholder
            }
            break;
        case KGSL_PROP_DEVICE_POWER:
            if (prop->size >= sizeof(uint32_t)) {
                *(uint32_t*)prop->data = g_state.device_state;
            }
            break;
        case KGSL_PROP_DEVICE_POWER_MAX:
            if (prop->size >= sizeof(uint32_t)) {
                *(uint32_t*)prop->data = g_state.max_freq;
            }
            break;
        case KGSL_PROP_DEVICE_POWER_MIN:
            if (prop->size >= sizeof(uint32_t)) {
                *(uint32_t*)prop->data = g_state.min_freq;
            }
            break;
        case KGSL_PROP_DEVICE_POWER_CUR:
            if (prop->size >= sizeof(uint32_t)) {
                *(uint32_t*)prop->data = g_state.cur_freq;
            }
            break;
        case KGSL_PROP_DEVICE_POWER_GPU_MODEL:
            if (prop->size >= sizeof(uint32_t)) {
                *(uint32_t*)prop->data = g_state.gpu_model;
            }
            break;
        case KGSL_PROP_DEVICE_POWER_GPU_ID:
            if (prop->size >= sizeof(uint32_t)) {
                *(uint32_t*)prop->data = g_state.gpu_id;
            }
            break;
        case KGSL_PROP_DEVICE_POWER_GMEM_SIZE:
            if (prop->size >= sizeof(uint32_t)) {
                *(uint32_t*)prop->data = g_state.gmem_size;
            }
            break;
        case KGSL_PROP_DEVICE_POWER_GMEM_GPUADDR:
            if (prop->size >= sizeof(uint32_t)) {
                *(uint32_t*)prop->data = g_state.gmem_gpuaddr;
            }
            break;
        case KGSL_PROP_DEVICE_POWER_GPU_NAME:
            if (prop->size >= strlen(g_state.gpu_name) + 1) {
                strncpy((char*)prop->data, g_state.gpu_name, prop->size);
            }
            break;
        case KGSL_PROP_DEVICE_POWER_CHIP_ID:
            if (prop->size >= sizeof(uint32_t)) {
                *(uint32_t*)prop->data = g_state.chip_id;
            }
            break;
        case KGSL_PROP_DEVICE_POWER_MAX_FREQ:
            if (prop->size >= sizeof(uint32_t)) {
                *(uint32_t*)prop->data = g_state.max_freq;
            }
            break;
        case KGSL_PROP_DEVICE_POWER_MIN_FREQ:
            if (prop->size >= sizeof(uint32_t)) {
                *(uint32_t*)prop->data = g_state.min_freq;
            }
            break;
        case KGSL_PROP_DEVICE_POWER_CUR_FREQ:
            if (prop->size >= sizeof(uint32_t)) {
                *(uint32_t*)prop->data = g_state.cur_freq;
            }
            break;
        default:
            return EINVAL;
    }
    return 0;
}

// ─── Ioctl Dispatch ──────────────────────────────────────────────────────

extern "C" int drm2kgsl_ioctl(uint32_t cmd, void *data, size_t size) {
    if (!g_state.initialized) return ENXIO;
    
    switch (cmd) {
        case KGSL_IOCTL_GETPROP:
            return drm2kgsl_getprop((struct kgsl_device_getprop*)data);
        
        case KGSL_IOCTL_GPUMEM_ALLOC:
            return drm2kgsl_gpumem_alloc((struct kgsl_gpumem_alloc*)data);
        
        case KGSL_IOCTL_GPUMEM_FREE:
            return drm2kgsl_gpumem_free((struct kgsl_gpumem_free*)data);
        
        case KGSL_IOCTL_GPUMEM_GET_INFO:
            return drm2kgsl_gpumem_get_info((struct kgsl_gpumem_get_info*)data);
        
        case KGSL_IOCTL_GPUMEM_SYNC:
            return drm2kgsl_gpumem_sync((struct kgsl_gpumem_sync*)data);
        
        case KGSL_IOCTL_DRAWCTXT_CREATE:
            return drm2kgsl_drawctxt_create((struct kgsl_drawctxt_create*)data);
        
        case KGSL_IOCTL_DRAWCTXT_DESTROY:
            return drm2kgsl_drawctxt_destroy((struct kgsl_drawctxt_destroy*)data);
        
        case KGSL_IOCTL_DRAWCTXT_SCHED:
            return drm2kgsl_drawctxt_sched((struct kgsl_drawctxt_sched*)data);
        
        case KGSL_IOCTL_SUBMIT_COMMANDS:
            return drm2kgsl_submit_commands((struct kgsl_submit_commands*)data);
        
        case KGSL_IOCTL_DEVICE_GETSTATE: {
            struct kgsl_device_getstate *gs = (struct kgsl_device_getstate*)data;
            gs->state = g_state.device_state;
            return 0;
        }
        
        default:
            return ENOTTY;
    }
}

// ─── Initialization ──────────────────────────────────────────────────────

extern "C" void drm2kgsl_init(void) {
    IOLog("drm2kgsl: Initializing DRM to KGSL translation layer\n");
    
    // Create lock
    lck_grp_t *grp = lck_grp_alloc_init("drm2kgsl", LCK_GRP_ATTR_NULL);
    lck_mtx_attr_t attr;
    lck_mtx_attr_init(&attr);
    g_state.lock = lck_mtx_alloc_init(grp, &attr);
    lck_mtx_attr_free(&attr);
    lck_grp_free(grp);
    
    // Create workloop
    g_state.workloop = IOWorkLoop::workLoop();
    g_state.cmd_gate = IOCommandGate::commandGate(g_state.workloop);
    
    // Initialize device properties
    g_state.device_state = 1;  // ON
    g_state.gpu_model = 0x750;  // Adreno 750
    g_state.chip_id = 0x8650;   // SM8650
    g_state.gpu_id = 0x750;
    g_state.gmem_size = 0x10000000;  // 256 MiB GMEM
    g_state.gmem_gpuaddr = 0x80000000;
    strncpy(g_state.gpu_name, "Adreno 750", sizeof(g_state.gpu_name));
    g_state.max_freq = 680;  // MHz
    g_state.min_freq = 100;
    g_state.cur_freq = 680;
    
    // Allocate arrays (fixed size for now)
    g_state.gpumem_max = 1024;
    g_state.gpumem_list = (Drm2KgslGpuMem*)IOMalloc(g_state.gpumem_max * sizeof(Drm2KgslGpuMem));
    g_state.gpumem_count = 0;
    g_state.next_gpuaddr = 0x80000000;
    
    g_state.drawctxt_max = 256;
    g_state.drawctxt_list = (Drm2KgslDrawContext*)IOMalloc(g_state.drawctxt_max * sizeof(Drm2KgslDrawContext));
    g_state.drawctxt_count = 0;
    g_state.next_drawctxt_id = 1;
    
    g_state.timeline_max = 256;
    g_state.timeline_list = (Drm2KgslTimeline*)IOMalloc(g_state.timeline_max * sizeof(Drm2KgslTimeline));
    g_state.timeline_count = 0;
    g_state.next_timeline_id = 1;
    
    g_state.event_max = 256;
    g_state.event_list = (Drm2KgslEvent*)IOMalloc(g_state.event_max * sizeof(Drm2KgslEvent));
    g_state.event_count = 0;
    g_state.next_event_id = 1;
    
    // Initialize Adreno750
    extern "C" void adreno750_init(void);
    adreno750_init();
    
    g_state.initialized = true;
    IOLog("drm2kgsl: Initialized for Adreno 750 (SM8650)\n");
}

// ─── Shutdown ────────────────────────────────────────────────────────────

extern "C" void drm2kgsl_shutdown(void) {
    if (!g_state.initialized) return;
    
    // Shutdown Adreno750
    extern "C" void adreno750_shutdown(void);
    adreno750_shutdown();
    
    // Free arrays
    if (g_state.gpumem_list) IOFree(g_state.gpumem_list, g_state.gpumem_max * sizeof(Drm2KgslGpuMem));
    if (g_state.drawctxt_list) IOFree(g_state.drawctxt_list, g_state.drawctxt_max * sizeof(Drm2KgslDrawContext));
    if (g_state.timeline_list) IOFree(g_state.timeline_list, g_state.timeline_max * sizeof(Drm2KgslTimeline));
    if (g_state.event_list) IOFree(g_state.event_list, g_state.event_max * sizeof(Drm2KgslEvent));
    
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
    
    g_state.initialized = false;
    IOLog("drm2kgsl: Shutdown complete\n");
}

extern "C" bool drm2kgsl_is_initialized(void) {
    return g_state.initialized;
}