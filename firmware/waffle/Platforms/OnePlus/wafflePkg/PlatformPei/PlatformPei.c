/*
 * PlatformPei — OnePlus 12 (waffle) PEI phase initialization
 * Early hardware setup: clocks, PMIC, GPIO, memory, UFS
 */

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/HobLib.h>
#include <Library/PeiServicesLib.h>
#include <Library/PcdLib.h>
#include <Library/QcomGpioLib.h>
#include <Library/QcomI2cLib.h>
#include <Library/QcomSpmiLib.h>
#include <Library/QcomClockLib.h>
#include <Library/QcomPmicLib.h>
#include <Library/SiliciumPlatformLib.h>
#include <Ppi/EndOfPeiSignal.h>
#include <Ppi/MemoryDiscovered.h>

// ─── SM8650 Register Definitions ──────────────────────────────────────────

#define GCC_BASE              0x00100000
#define GCC_SIZE              0x00090000

#define GPUCC_BASE            0x05000000
#define GPUCC_SIZE            0x00100000

#define PMIC_BASE             0x00800000
#define PMIC_SIZE             0x00100000

#define UFS_BASE              0x0A000000
#define UFS_SIZE              0x00100000

#define GCC_GPU_CFG_AHB       0x00014000
#define GCC_GPU_MEMNOC        0x00014004
#define GCC_GPU_DDR_AXI       0x00014008
#define GCC_GPU_SMMU_CLOCK    0x0001400C
#define GCC_GPU_SNOC          0x00014010

#define GPU_CX_GDSCR          0x00000000
#define GPU_CX_HW_CTRL        0x00000004
#define GPU_GX_GDSCR          0x00000008
#define GPU_AHB_CBCR          0x0000000C
#define GPU_CX_GMU_CBCR       0x00000010
#define GPU_HUB_RCGR          0x00000014
#define GPU_GMU_RCGR          0x00000018
#define GPU_CXO_AON           0x0000001C
#define GPU_DEMET             0x00000020
#define GPU_CXO               0x00000024
#define GPU_HUB_AON           0x00000028
#define GPU_HUB_CX_INT        0x0000002C
#define GPU_CX_GMU            0x00000030

// ─── Memory Map (from qarzis/ios-waffle) ──────────────────────────────────

#define WAFFLE_RAM_START      0x80000000
#define WAFFLE_RAM_SIZE       0x80000000  // 2 GiB base (actual: 12-24 GiB)
#define WAFFLE_KERNEL_BASE    0x80000000
#define WAFFLE_DTB_BASE       0x8F000000
#define WAFFLE_INITRD_BASE    0x90000000

// ─── Helper Macros ────────────────────────────────────────────────────────

#define READ_REG(addr)        (*(volatile UINT32*)(addr))
#define WRITE_REG(addr, val)  do { *(volatile UINT32*)(addr) = (val); } while(0)

// ─── Forward Declarations ────────────────────────────────────────────────

EFI_STATUS
EFIAPI
PlatformPeiEntry (
  IN EFI_PEI_FILE_HANDLE  FileHandle,
  IN CONST EFI_PEI_SERVICES **PeiServices
  );

EFI_STATUS
EFIAPI
PlatformPeiConstructor (
  IN EFI_PEI_FILE_HANDLE  FileHandle,
  IN CONST EFI_PEI_SERVICES **PeiServices
  );

STATIC
VOID
WaffleInitClocks (
  VOID
  );

STATIC
VOID
WaffleInitPmic (
  VOID
  );

STATIC
VOID
WaffleInitMemory (
  VOID
  );

STATIC
VOID
WaffleInitUfs (
  VOID
  );

STATIC
VOID
WaffleCreateHobs (
  VOID
  );

// ─── PlatformPeiConstructor ───────────────────────────────────────────────

EFI_STATUS
EFIAPI
PlatformPeiConstructor (
  IN EFI_PEI_FILE_HANDLE  FileHandle,
  IN CONST EFI_PEI_SERVICES **PeiServices
  )
{
  DEBUG ((DEBUG_INFO, "Waffle PlatformPei: Constructor\n"));

  // Initialize Qualcomm libraries
  QcomGpioInit();
  QcomI2cInit();
  QcomSpmiInit();
  QcomClockInit();
  QcomPmicInit();
  SiliciumPlatformInit();

  return EFI_SUCCESS;
}

// ─── PlatformPeiEntry ─────────────────────────────────────────────────────

EFI_STATUS
EFIAPI
PlatformPeiEntry (
  IN EFI_PEI_FILE_HANDLE  FileHandle,
  IN CONST EFI_PEI_SERVICES **PeiServices
  )
{
  DEBUG ((DEBUG_INFO, "Waffle PlatformPei: Entry\n"));

  // Initialize clocks
  WaffleInitClocks();

  // Initialize PMIC
  WaffleInitPmic();

  // Initialize memory
  WaffleInitMemory();

  // Initialize UFS
  WaffleInitUfs();

  // Create HOBs for DXE
  WaffleCreateHobs();

  DEBUG ((DEBUG_INFO, "Waffle PlatformPei: Done\n"));
  return EFI_SUCCESS;
}

// ─── Clock Initialization ─────────────────────────────────────────────────

STATIC
VOID
WaffleInitClocks (
  VOID
  )
{
  DEBUG ((DEBUG_INFO, "Waffle: Initializing clocks\n"));

  // Enable GPU clocks
  UINT32_t gcc_base = GCC_BASE;
  UINT32_t gpucc_base = GPUCC_BASE;

  // Enable GPU_CFG_AHB (bit 0 = branch enable, bit 1 = hardware gating)
  WRITE_REG(gcc_base + GCC_GPU_CFG_AHB, (READ_REG(gcc_base + GCC_GPU_CFG_AHB) & ~3) | 1);

  // Wait for branch to enable
  for (UINTN i = 0; i < 100; i++) {
    if (!(READ_REG(gcc_base + GCC_GPU_CFG_AHB) & (1 << 31))) break;
    MicroSecondDelay(100);
  }

  // Enable MEMNOC, DDR_AXI, SMMU clocks
  WRITE_REG(gcc_base + GCC_GPU_MEMNOC, READ_REG(gcc_base + GCC_GPU_MEMNOC) | 1);
  WRITE_REG(gcc_base + GCC_GPU_DDR_AXI, READ_REG(gcc_base + GCC_GPU_DDR_AXI) | 1);
  WRITE_REG(gcc_base + GCC_GPU_SMMU_CLOCK, READ_REG(gcc_base + GCC_GPU_SMMU_CLOCK) | 1);

  // Enable SNOC
  WRITE_REG(gcc_base + GCC_GPU_SNOC, READ_REG(gcc_base + GCC_GPU_SNOC) | 1);
  MicroSecondDelay(10);

  // Configure GPUCC clocks
  // GMU at GPLL0 (600MHz) with divider for 200MHz
  WRITE_REG(gpucc_base + 0x18 + 4, 0x505);  // GMU_RCGR + 4
  // HUB at 200MHz
  WRITE_REG(gpucc_base + 0x14 + 4, 0x505);  // HUB_RCGR + 4

  // Enable clock branches
  UINT32_t branches[] = {
    0x00,  // CXO
    0x08,  // HUB_AON
    0x0C,  // HUB_CX_INT
    0x10,  // AHB
    0x14,  // CX_GMU
  };

  for (UINTN i = 0; i < sizeof(branches)/sizeof(branches[0]); i++) {
    WRITE_REG(gpucc_base + branches[i], READ_REG(gpucc_base + branches[i]) | 1);
    for (UINTN j = 0; j < 100; j++) {
      if (!(READ_REG(gpucc_base + branches[i]) & (1 << 31))) break;
      MicroSecondDelay(100);
    }
  }

  DEBUG ((DEBUG_INFO, "Waffle: Clocks initialized\n"));
}

// ─── PMIC Initialization ──────────────────────────────────────────────────

STATIC
VOID
WaffleInitPmic (
  VOID
  )
{
  DEBUG ((DEBUG_INFO, "Waffle: Initializing PMIC\n"));

  // Initialize SPMI
  QcomSpmiInit();

  // Configure PMIC rails for boot
  // TODO: Add actual PMIC register writes for PM8550B

  DEBUG ((DEBUG_INFO, "Waffle: PMIC initialized\n"));
}

// ─── Memory Initialization ────────────────────────────────────────────────

STATIC
VOID
WaffleInitMemory (
  VOID
  )
{
  DEBUG ((DEBUG_INFO, "Waffle: Initializing memory\n"));

  // Memory is already configured by bootloader
  // Just verify and create HOBs

  // Create memory resource HOB
  BuildResourceDescriptorHob (
    EFI_RESOURCE_SYSTEM_MEMORY,
    EFI_RESOURCE_ATTRIBUTE_PRESENT |
    EFI_RESOURCE_ATTRIBUTE_INITIALIZED |
    EFI_RESOURCE_ATTRIBUTE_TESTED,
    WAFFLE_RAM_START,
    WAFFLE_RAM_SIZE
  );

  DEBUG ((DEBUG_INFO, "Waffle: Memory HOBs created (base=0x%llx, size=0x%llx)\n",
          WAFFLE_RAM_START, WAFFLE_RAM_SIZE));
}

// ─── UFS Initialization ───────────────────────────────────────────────────

STATIC
VOID
WaffleInitUfs (
  VOID
  )
{
  DEBUG ((DEBUG_INFO, "Waffle: Initializing UFS\n"));

  // Initialize UFS controller
  QcomUfsInit();

  // Configure UFS PHY
  // TODO: Add actual UFS PHY initialization

  DEBUG ((DEBUG_INFO, "Waffle: UFS initialized\n"));
}

// ─── HOB Creation ──────────────────────────────────────────────────────────

STATIC
VOID
WaffleCreateHobs (
  VOID
  )
{
  DEBUG ((DEBUG_INFO, "Waffle: Creating HOBs\n"));

  // CPU HOB
  BuildCpuHob (48, 48);  // 48-bit physical, 48-bit virtual

  // Memory HOB already created in WaffleInitMemory

  // FDT HOB (device tree)
  VOID *FdtBase = (VOID*)(UINTN)WAFFLE_DTB_BASE;
  if (FdtBase != NULL) {
    BuildGuidDataHob (&gFdtBlobGuid, FdtBase, 0x100000);  // 1 MiB max
  }

  // Kernel load address HOB
  BuildGuidDataHob (&gEfiLoadFile2ProtocolGuid, (VOID*)(UINTN)WAFFLE_KERNEL_BASE, sizeof(UINT64));

  // Initrd load address HOB
  BuildGuidDataHob (&gEfiLoadFile2ProtocolGuid, (VOID*)(UINTN)WAFFLE_INITRD_BASE, sizeof(UINT64));

  // Boot arguments HOB
  CHAR8 BootArgs[] = "-v serial=3 debug=0x14e kt_fixed_zones=120 -no_slto_panic "
                     "use_contiguous_hint=0 native-source-storage=1 native-ufs-root=1 "
                     "offline-mobile-graphics-load=1 offline-mobile-graphics-client=1 "
                     "offline-legacy-register=1 offline-legacy-gop=1 offline-legacy-unit-scale=2 "
                     "offline-legacy-pm=1 offline-legacy-validate=1 offline-legacy-transfer=1 "
                     "offline-legacy-cpu-present=1 offline-legacy-phase=4 offline-key-events=1 "
                     "aks=1 aks-sls=3 offline-hid-input=1 offline-hid-home=1 "
                     "touch=4 touch-hid=1 buttons=1 keyboard=1 log=1 smp=1 "
                     "armcpu-spi-ipi=1 armcpu-self-ipi=1 data-persist=2 adsp=2 "
                     "audio=12 wifi=5 bluetooth=1 backlight=1 cpufreq=4 "
                     "gpu-power=9 gpu-metal=1 fb-gpu=1 fb-bgra=1 dpu-scanout=2 "
                     "no-lc=1 vsync=120 vsync-fixed=1 gpu-dcvs=1 disable-watchdogd=1 "
                     "lite=1 gpu-addon=1 usb=1 appsync=1";
  BuildGuidDataHob (&gEfiLoadFile2ProtocolGuid, BootArgs, sizeof(BootArgs));

  DEBUG ((DEBUG_INFO, "Waffle: HOBs created\n"));
}