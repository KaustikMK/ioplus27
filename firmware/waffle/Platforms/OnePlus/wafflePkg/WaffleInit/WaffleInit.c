/*
 * WaffleInit — OnePlus 12 (waffle) XNU boot preparation
 * Loads kernel, DTB, initrd from UFS; sets up boot args; hands off to DarwinBoot
 */

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/DevicePathLib.h>
#include <Library/HobLib.h>
#include <Library/PcdLib.h>
#include <Library/QcomUfsLib.h>
#include <Library/QcomUsbLib.h>
#include <Library/SiliciumPlatformLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/DevicePath.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>
#include <Guid/Fdt.h>
#include <Guid/FileInfo.h>

// ─── Memory Map (from qarzis/ios-waffle) ──────────────────────────────────

#define WAFFLE_RAM_START      0x80000000
#define WAFFLE_RAM_SIZE       0x80000000  // 2 GiB base

#define WAFFLE_KERNEL_BASE    0x80000000
#define WAFFLE_KERNEL_MAX     0x10000000  // 256 MiB max

#define WAFFLE_DTB_BASE       0x8F000000
#define WAFFLE_DTB_MAX        0x01000000  // 16 MiB max

#define WAFFLE_INITRD_BASE    0x90000000
#define WAFFLE_INITRD_MAX     0x20000000  // 512 MiB max

#define WAFFLE_BOOTARGS_BASE  0x8FE00000

// ─── UFS Partition Layout ─────────────────────────────────────────────────

#define WAFFLE_ESP_PARTITION  1   // EFI System Partition
#define WAFFLE_KERNEL_PARTITION  2   // Kernel partition
#define WAFFLE_DTB_PARTITION     3   // DTB partition
#define WAFFLE_INITRD_PARTITION  4   // Initrd partition

// ─── File Paths ───────────────────────────────────────────────────────────

#define KERNEL_PATH       L"\\kernel.macho"
#define DTB_PATH          L"\\waffle.dtb"
#define INITRD_PATH       L"\\initrd.img"
#define BOOTARGS_PATH     L"\\bootargs.txt"

// ─── Forward Declarations ────────────────────────────────────────────────

EFI_STATUS
EFIAPI
WaffleInitEntry (
  IN EFI_HANDLE ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable
  );

EFI_STATUS
EFIAPI
WaffleInitConstructor (
  IN EFI_HANDLE ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable
  );

STATIC
EFI_STATUS
WaffleLoadKernel (
  IN EFI_HANDLE ImageHandle,
  OUT VOID **KernelBase,
  OUT UINTN *KernelSize
  );

STATIC
EFI_STATUS
WaffleLoadDtb (
  OUT VOID **DtbBase,
  OUT UINTN *DtbSize
  );

STATIC
EFI_STATUS
WaffleLoadInitrd (
  OUT VOID **InitrdBase,
  OUT UINTN *InitrdSize
  );

STATIC
EFI_STATUS
WaffleLoadBootArgs (
  OUT CHAR8 **BootArgs,
  OUT UINTN *BootArgsSize
  );

STATIC
EFI_STATUS
WaffleSetupHandoff (
  IN VOID *KernelBase,
  IN UINTN KernelSize,
  IN VOID *DtbBase,
  IN UINTN DtbSize,
  IN VOID *InitrdBase,
  IN UINTN InitrdSize,
  IN CHAR8 *BootArgs,
  IN UINTN BootArgsSize
  );

STATIC
EFI_STATUS
WaffleStartDarwinBoot (
  VOID
  );

// ─── WaffleInitConstructor ────────────────────────────────────────────────

EFI_STATUS
EFIAPI
WaffleInitConstructor (
  IN EFI_HANDLE ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable
  )
{
  DEBUG ((DEBUG_INFO, "WaffleInit: Constructor\n"));
  return EFI_SUCCESS;
}

// ─── WaffleInitEntry ──────────────────────────────────────────────────────

EFI_STATUS
EFIAPI
WaffleInitEntry (
  IN EFI_HANDLE ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable
  )
{
  EFI_STATUS Status;
  VOID *KernelBase = NULL;
  UINTN KernelSize = 0;
  VOID *DtbBase = NULL;
  UINTN DtbSize = 0;
  VOID *InitrdBase = NULL;
  UINTN InitrdSize = 0;
  CHAR8 *BootArgs = NULL;
  UINTN BootArgsSize = 0;

  DEBUG ((DEBUG_INFO, "WaffleInit: Starting XNU boot preparation\n"));

  // Load kernel
  Status = WaffleLoadKernel(ImageHandle, &KernelBase, &KernelSize);
  if (EFI_ERROR(Status)) {
    DEBUG ((DEBUG_ERROR, "WaffleInit: Failed to load kernel: %r\n", Status));
    return Status;
  }
  DEBUG ((DEBUG_INFO, "WaffleInit: Kernel loaded at 0x%p, size 0x%x\n", KernelBase, KernelSize));

  // Load DTB
  Status = WaffleLoadDtb(&DtbBase, &DtbSize);
  if (EFI_ERROR(Status)) {
    DEBUG ((DEBUG_ERROR, "WaffleInit: Failed to load DTB: %r\n", Status));
    return Status;
  }
  DEBUG ((DEBUG_INFO, "WaffleInit: DTB loaded at 0x%p, size 0x%x\n", DtbBase, DtbSize));

  // Load initrd
  Status = WaffleLoadInitrd(&InitrdBase, &InitrdSize);
  if (EFI_ERROR(Status)) {
    DEBUG ((DEBUG_ERROR, "WaffleInit: Failed to load initrd: %r\n", Status));
    return Status;
  }
  DEBUG ((DEBUG_INFO, "WaffleInit: Initrd loaded at 0x%p, size 0x%x\n", InitrdBase, InitrdSize));

  // Load boot args
  Status = WaffleLoadBootArgs(&BootArgs, &BootArgsSize);
  if (EFI_ERROR(Status)) {
    DEBUG ((DEBUG_WARN, "WaffleInit: Using default boot args\n"));
    // Use default boot args
    STATIC CHAR8 DefaultBootArgs[] = "-v serial=3 debug=0x14e kt_fixed_zones=120 -no_slto_panic "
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
    BootArgs = DefaultBootArgs;
    BootArgsSize = sizeof(DefaultBootArgs);
  }
  DEBUG ((DEBUG_INFO, "WaffleInit: Boot args loaded (%d bytes)\n", BootArgsSize));

  // Set up handoff
  Status = WaffleSetupHandoff(KernelBase, KernelSize, DtbBase, DtbSize,
                              InitrdBase, InitrdSize, BootArgs, BootArgsSize);
  if (EFI_ERROR(Status)) {
    DEBUG ((DEBUG_ERROR, "WaffleInit: Handoff setup failed: %r\n", Status));
    return Status;
  }

  // Start DarwinBoot
  Status = WaffleStartDarwinBoot();
  if (EFI_ERROR(Status)) {
    DEBUG ((DEBUG_ERROR, "WaffleInit: DarwinBoot failed: %r\n", Status));
    return Status;
  }

  // Should not reach here
  return EFI_SUCCESS;
}

// ─── Load Kernel ──────────────────────────────────────────────────────────

STATIC
EFI_STATUS
WaffleLoadKernel (
  IN EFI_HANDLE ImageHandle,
  OUT VOID **KernelBase,
  OUT UINTN *KernelSize
  )
{
  EFI_STATUS Status;
  EFI_LOADED_IMAGE_PROTOCOL *LoadedImage;
  EFI_DEVICE_PATH_PROTOCOL *DevicePath;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *FileSystem;
  EFI_FILE_PROTOCOL *Root, *File;
  EFI_FILE_INFO *FileInfo;
  UINTN FileInfoSize;
  VOID *Buffer;

  // Get loaded image protocol to find device path
  Status = gBS->HandleProtocol(ImageHandle, &gEfiLoadedImageProtocolGuid, (VOID**)&LoadedImage);
  if (EFI_ERROR(Status)) {
    return Status;
  }

  DevicePath = LoadedImage->FilePath;

  // Open file system
  Status = gBS->HandleProtocol(LoadedImage->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID**)&FileSystem);
  if (EFI_ERROR(Status)) {
    return Status;
  }

  Status = FileSystem->OpenVolume(FileSystem, &Root);
  if (EFI_ERROR(Status)) {
    return Status;
  }

  // Open kernel file
  Status = Root->Open(Root, &File, KERNEL_PATH, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR(Status)) {
    Root->Close(Root);
    return Status;
  }

  // Get file size
  FileInfoSize = sizeof(EFI_FILE_INFO) + 256;
  FileInfo = AllocatePool(FileInfoSize);
  if (FileInfo == NULL) {
    File->Close(File);
    Root->Close(Root);
    return EFI_OUT_OF_RESOURCES;
  }

  Status = File->GetInfo(File, &gEfiFileInfoGuid, &FileInfoSize, FileInfo);
  if (EFI_ERROR(Status)) {
    FreePool(FileInfo);
    File->Close(File);
    Root->Close(Root);
    return Status;
  }

  *KernelSize = (UINTN)FileInfo->FileSize;
  FreePool(FileInfo);

  // Allocate buffer at fixed address
  EFI_PHYSICAL_ADDRESS KernelAddr = WAFFLE_KERNEL_BASE;
  Status = gBS->AllocatePages(AllocateAddress, EfiLoaderData, EFI_SIZE_TO_PAGES(*KernelSize), &KernelAddr);
  if (EFI_ERROR(Status)) {
    File->Close(File);
    Root->Close(Root);
    return Status;
  }

  Buffer = (VOID*)(UINTN)KernelAddr;

  // Read kernel
  Status = File->Read(File, KernelSize, Buffer);
  File->Close(File);
  Root->Close(Root);

  if (EFI_ERROR(Status)) {
    gBS->FreePages(KernelAddr, EFI_SIZE_TO_PAGES(*KernelSize));
    return Status;
  }

  *KernelBase = Buffer;
  return EFI_SUCCESS;
}

// ─── Load DTB ─────────────────────────────────────────────────────────────

STATIC
EFI_STATUS
WaffleLoadDtb (
  OUT VOID **DtbBase,
  OUT UINTN *DtbSize
  )
{
  EFI_STATUS Status;
  EFI_LOADED_IMAGE_PROTOCOL *LoadedImage;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *FileSystem;
  EFI_FILE_PROTOCOL *Root, *File;
  EFI_FILE_INFO *FileInfo;
  UINTN FileInfoSize;
  VOID *Buffer;

  // Get loaded image protocol
  Status = gBS->HandleProtocol(gImageHandle, &gEfiLoadedImageProtocolGuid, (VOID**)&LoadedImage);
  if (EFI_ERROR(Status)) {
    return Status;
  }

  // Open file system
  Status = gBS->HandleProtocol(LoadedImage->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID**)&FileSystem);
  if (EFI_ERROR(Status)) {
    return Status;
  }

  Status = FileSystem->OpenVolume(FileSystem, &Root);
  if (EFI_ERROR(Status)) {
    return Status;
  }

  // Open DTB file
  Status = Root->Open(Root, &File, DTB_PATH, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR(Status)) {
    Root->Close(Root);
    return Status;
  }

  // Get file size
  FileInfoSize = sizeof(EFI_FILE_INFO) + 256;
  FileInfo = AllocatePool(FileInfoSize);
  if (FileInfo == NULL) {
    File->Close(File);
    Root->Close(Root);
    return EFI_OUT_OF_RESOURCES;
  }

  Status = File->GetInfo(File, &gEfiFileInfoGuid, &FileInfoSize, FileInfo);
  if (EFI_ERROR(Status)) {
    FreePool(FileInfo);
    File->Close(File);
    Root->Close(Root);
    return Status;
  }

  *DtbSize = (UINTN)FileInfo->FileSize;
  FreePool(FileInfo);

  // Allocate buffer at fixed address
  EFI_PHYSICAL_ADDRESS DtbAddr = WAFFLE_DTB_BASE;
  Status = gBS->AllocatePages(AllocateAddress, EfiLoaderData, EFI_SIZE_TO_PAGES(*DtbSize), &DtbAddr);
  if (EFI_ERROR(Status)) {
    File->Close(File);
    Root->Close(Root);
    return Status;
  }

  Buffer = (VOID*)(UINTN)DtbAddr;

  // Read DTB
  Status = File->Read(File, DtbSize, Buffer);
  File->Close(File);
  Root->Close(Root);

  if (EFI_ERROR(Status)) {
    gBS->FreePages(DtbAddr, EFI_SIZE_TO_PAGES(*DtbSize));
    return Status;
  }

  // Validate DTB
  if (*(UINT32*)Buffer != 0xD00DFEED) {  // FDT magic
    DEBUG ((DEBUG_ERROR, "WaffleInit: Invalid DTB magic\n"));
    gBS->FreePages(DtbAddr, EFI_SIZE_TO_PAGES(*DtbSize));
    return EFI_INVALID_PARAMETER;
  }

  *DtbBase = Buffer;
  return EFI_SUCCESS;
}

// ─── Load Initrd ──────────────────────────────────────────────────────────

STATIC
EFI_STATUS
WaffleLoadInitrd (
  OUT VOID **InitrdBase,
  OUT UINTN *InitrdSize
  )
{
  EFI_STATUS Status;
  EFI_LOADED_IMAGE_PROTOCOL *LoadedImage;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *FileSystem;
  EFI_FILE_PROTOCOL *Root, *File;
  EFI_FILE_INFO *FileInfo;
  UINTN FileInfoSize;
  VOID *Buffer;

  // Get loaded image protocol
  Status = gBS->HandleProtocol(gImageHandle, &gEfiLoadedImageProtocolGuid, (VOID**)&LoadedImage);
  if (EFI_ERROR(Status)) {
    return Status;
  }

  // Open file system
  Status = gBS->HandleProtocol(LoadedImage->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID**)&FileSystem);
  if (EFI_ERROR(Status)) {
    return Status;
  }

  Status = FileSystem->OpenVolume(FileSystem, &Root);
  if (EFI_ERROR(Status)) {
    return Status;
  }

  // Open initrd file
  Status = Root->Open(Root, &File, INITRD_PATH, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR(Status)) {
    Root->Close(Root);
    return Status;
  }

  // Get file size
  FileInfoSize = sizeof(EFI_FILE_INFO) + 256;
  FileInfo = AllocatePool(FileInfoSize);
  if (FileInfo == NULL) {
    File->Close(File);
    Root->Close(Root);
    return EFI_OUT_OF_RESOURCES;
  }

  Status = File->GetInfo(File, &gEfiFileInfoGuid, &FileInfoSize, FileInfo);
  if (EFI_ERROR(Status)) {
    FreePool(FileInfo);
    File->Close(File);
    Root->Close(Root);
    return Status;
  }

  *InitrdSize = (UINTN)FileInfo->FileSize;
  FreePool(FileInfo);

  // Allocate buffer at fixed address
  EFI_PHYSICAL_ADDRESS InitrdAddr = WAFFLE_INITRD_BASE;
  Status = gBS->AllocatePages(AllocateAddress, EfiLoaderData, EFI_SIZE_TO_PAGES(*InitrdSize), &InitrdAddr);
  if (EFI_ERROR(Status)) {
    File->Close(File);
    Root->Close(Root);
    return Status;
  }

  Buffer = (VOID*)(UINTN)InitrdAddr;

  // Read initrd
  Status = File->Read(File, InitrdSize, Buffer);
  File->Close(File);
  Root->Close(Root);

  if (EFI_ERROR(Status)) {
    gBS->FreePages(InitrdAddr, EFI_SIZE_TO_PAGES(*InitrdSize));
    return Status;
  }

  *InitrdBase = Buffer;
  return EFI_SUCCESS;
}

// ─── Load Boot Args ───────────────────────────────────────────────────────

STATIC
EFI_STATUS
WaffleLoadBootArgs (
  OUT CHAR8 **BootArgs,
  OUT UINTN *BootArgsSize
  )
{
  EFI_STATUS Status;
  EFI_LOADED_IMAGE_PROTOCOL *LoadedImage;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *FileSystem;
  EFI_FILE_PROTOCOL *Root, *File;
  EFI_FILE_INFO *FileInfo;
  UINTN FileInfoSize;
  CHAR8 *Buffer;

  // Get loaded image protocol
  Status = gBS->HandleProtocol(gImageHandle, &gEfiLoadedImageProtocolGuid, (VOID**)&LoadedImage);
  if (EFI_ERROR(Status)) {
    return Status;
  }

  // Open file system
  Status = gBS->HandleProtocol(LoadedImage->DeviceHandle, &gEfiSimpleFileSystemProtocolGuid, (VOID**)&FileSystem);
  if (EFI_ERROR(Status)) {
    return Status;
  }

  Status = FileSystem->OpenVolume(FileSystem, &Root);
  if (EFI_ERROR(Status)) {
    return Status;
  }

  // Open boot args file
  Status = Root->Open(Root, &File, BOOTARGS_PATH, EFI_FILE_MODE_READ, 0);
  if (EFI_ERROR(Status)) {
    Root->Close(Root);
    return Status;  // Not found, use defaults
  }

  // Get file size
  FileInfoSize = sizeof(EFI_FILE_INFO) + 256;
  FileInfo = AllocatePool(FileInfoSize);
  if (FileInfo == NULL) {
    File->Close(File);
    Root->Close(Root);
    return EFI_OUT_OF_RESOURCES;
  }

  Status = File->GetInfo(File, &gEfiFileInfoGuid, &FileInfoSize, FileInfo);
  if (EFI_ERROR(Status)) {
    FreePool(FileInfo);
    File->Close(File);
    Root->Close(Root);
    return Status;
  }

  *BootArgsSize = (UINTN)FileInfo->FileSize;
  FreePool(FileInfo);

  // Allocate buffer
  Buffer = AllocatePool(*BootArgsSize + 1);
  if (Buffer == NULL) {
    File->Close(File);
    Root->Close(Root);
    return EFI_OUT_OF_RESOURCES;
  }

  // Read boot args
  Status = File->Read(File, BootArgsSize, Buffer);
  File->Close(File);
  Root->Close(Root);

  if (EFI_ERROR(Status)) {
    FreePool(Buffer);
    return Status;
  }

  // Null-terminate
  Buffer[*BootArgsSize] = '\0';
  *BootArgs = Buffer;

  return EFI_SUCCESS;
}

// ─── Setup Handoff ────────────────────────────────────────────────────────

STATIC
EFI_STATUS
WaffleSetupHandoff (
  IN VOID *KernelBase,
  IN UINTN KernelSize,
  IN VOID *DtbBase,
  IN UINTN DtbSize,
  IN VOID *InitrdBase,
  IN UINTN InitrdSize,
  IN CHAR8 *BootArgs,
  IN UINTN BootArgsSize
  )
{
  DEBUG ((DEBUG_INFO, "WaffleInit: Setting up handoff to DarwinBoot\n"));

  // Create configuration table entries for DarwinBoot
  // These will be read by DarwinBoot to locate kernel, DTB, initrd, boot args

  // Kernel info
  EFI_GUID KernelGuid = {0x8c8f8f8c, 0x8f8c, 0x8f8c, {0x8f, 0x8c, 0x8f, 0x8c, 0x8f, 0x8c, 0x8f, 0x01}};
  UINT64 KernelInfo[3] = {(UINT64)(UINTN)KernelBase, KernelSize, 0};
  gBS->InstallConfigurationTable(&KernelGuid, KernelInfo);

  // DTB info
  EFI_GUID DtbGuid = {0x8c8f8f8c, 0x8f8c, 0x8f8c, {0x8f, 0x8c, 0x8f, 0x8c, 0x8f, 0x8c, 0x8f, 0x02}};
  UINT64 DtbInfo[3] = {(UINT64)(UINTN)DtbBase, DtbSize, 0};
  gBS->InstallConfigurationTable(&DtbGuid, DtbInfo);

  // Initrd info
  EFI_GUID InitrdGuid = {0x8c8f8f8c, 0x8f8c, 0x8f8c, {0x8f, 0x8c, 0x8f, 0x8c, 0x8f, 0x8c, 0x8f, 0x03}};
  UINT64 InitrdInfo[3] = {(UINT64)(UINTN)InitrdBase, InitrdSize, 0};
  gBS->InstallConfigurationTable(&InitrdGuid, InitrdInfo);

  // Boot args
  EFI_GUID BootArgsGuid = {0x8c8f8f8c, 0x8f8c, 0x8f8c, {0x8f, 0x8c, 0x8f, 0x8c, 0x8f, 0x8c, 0x8f, 0x04}};
  gBS->InstallConfigurationTable(&BootArgsGuid, BootArgs);

  // Memory map for XNU
  EFI_GUID MemMapGuid = {0x8c8f8f8c, 0x8f8c, 0x8f8c, {0x8f, 0x8c, 0x8f, 0x8c, 0x8f, 0x8c, 0x8f, 0x05}};
  UINT64 MemMapInfo[4] = {WAFFLE_RAM_START, WAFFLE_RAM_SIZE, WAFFLE_KERNEL_BASE, WAFFLE_KERNEL_MAX};
  gBS->InstallConfigurationTable(&MemMapGuid, MemMapInfo);

  DEBUG ((DEBUG_INFO, "WaffleInit: Handoff configured\n"));
  return EFI_SUCCESS;
}

// ─── Start DarwinBoot ─────────────────────────────────────────────────────

STATIC
EFI_STATUS
WaffleStartDarwinBoot (
  VOID
  )
{
  DEBUG ((DEBUG_INFO, "WaffleInit: Starting DarwinBoot\n"));

  // Locate DarwinBoot protocol
  EFI_GUID DarwinBootGuid = {0x8c8f8f8c, 0x8f8c, 0x8f8c, {0x8f, 0x8c, 0x8f, 0x8c, 0x8f, 0x8c, 0x8f, 0x10}};
  VOID *DarwinBootInterface;
  EFI_STATUS Status = gBS->LocateProtocol(&DarwinBootGuid, NULL, &DarwinBootInterface);
  if (EFI_ERROR(Status)) {
    DEBUG ((DEBUG_ERROR, "WaffleInit: DarwinBoot protocol not found: %r\n", Status));
    return Status;
  }

  // Call DarwinBoot entry point
  typedef EFI_STATUS (*DARWIN_BOOT_ENTRY)(VOID);
  DARWIN_BOOT_ENTRY DarwinBootEntry = (DARWIN_BOOT_ENTRY)DarwinBootInterface;

  Status = DarwinBootEntry();
  if (EFI_ERROR(Status)) {
    DEBUG ((DEBUG_ERROR, "WaffleInit: DarwinBoot returned error: %r\n", Status));
  }

  return Status;
}