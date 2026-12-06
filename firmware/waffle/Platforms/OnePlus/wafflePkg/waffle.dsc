[Defines]
  PLATFORM_NAME = wafflePkg
  PLATFORM_GUID = 8c8f8f8c-8f8c-8f8c-8f8c-8f8c8f8c8f8c
  PLATFORM_VERSION = 1.0
  DSC_SPECIFICATION = 0x00010005
  OUTPUT_DIRECTORY = Build/wafflePkg
  SUPPORTED_ARCHITECTURES = AARCH64
  BUILD_TARGETS = DEBUG|RELEASE
  SKUID_IDENTIFIER = DEFAULT
  PACKAGE_DECLARATION = Platforms/OnePlus/wafflePkg/wafflePkg.pkg

[BuildOptions]
  AARCH64:CC_FLAGS = -O2 -g -fshort-wchar -fno-strict-aliasing -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers
  AARCH64:CLANG38_CC_FLAGS = -O2 -g -fshort-wchar -fno-strict-aliasing -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers
  AARCH64:GCC5_CC_FLAGS = -O2 -g -fshort-wchar -fno-strict-aliasing -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers
  AARCH64:CLANGPDB_CC_FLAGS = -O2 -g -fshort-wchar -fno-strict-aliasing -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers

  TARGET_ARCH = AARCH64
  TARGET = DEBUG
  TOOL_CHAIN_TAG = CLANGPDB

[PcdsFixedAtBuild]
  gEfiMdePkgTokenSpaceGuid.PcdDebugPropertyMask|0x00000000
  gEfiMdePkgTokenSpaceGuid.PcdDebugPrintErrorLevel|0x80000000
  gEfiMdePkgTokenSpaceGuid.PcdMaximumUnicodeStringLength|1000000
  gEfiMdePkgTokenSpaceGuid.PcdMaximumAsciiStringLength|1000000
  gEfiMdePkgTokenSpaceGuid.PcdMaximumLinkedListLength|1000000

[PcdsFeatureFlag]
  gEfiMdePkgTokenSpaceGuid.PcdStatusCodeUseSerial|TRUE
  gEfiMdePkgTokenSpaceGuid.PcdStatusCodeUseDebugLib|TRUE

[PcdsPatchableInModule]
  gEfiMdePkgTokenSpaceGuid.PcdDebugPrintErrorLevel|0x80000000

[LibraryClasses]
  BaseMemoryLib|MdePkg/Library/BaseMemoryLib/BaseMemoryLib.inf
  BasePrintLib|MdePkg/Library/BasePrintLib/BasePrintLib.inf
  BaseLib|MdePkg/Library/BaseLib/BaseLib.inf
  DebugLib|MdePkg/Library/DebugLib/DebugLib.inf
  PrintLib|MdePkg/Library/PrintLib/PrintLib.inf
  PcdLib|MdePkg/Library/PcdLib/PcdLib.inf
  ReportStatusCodeLib|MdePkg/Library/ReportStatusCodeLib/ReportStatusCodeLib.inf
  SerialPortLib|MdePkg/Library/SerialPortLib/Uart16550SerialPortLib.inf
  HobLib|MdePkg/Library/HobLib/HobLib.inf
  DevicePathLib|MdePkg/Library/DevicePathLib/DevicePathLib.inf
  UefiBootServicesTableLib|MdePkg/Library/UefiBootServicesTableLib/UefiBootServicesTableLib.inf
  UefiRuntimeServicesTableLib|MdePkg/Library/UefiRuntimeServicesTableLib/UefiRuntimeServicesTableLib.inf
  UefiLib|MdePkg/Library/UefiLib/UefiLib.inf
  MemoryAllocationLib|MdePkg/Library/MemoryAllocationLib/MemoryAllocationLib.inf
  BaseCryptLib|MdePkg/Library/BaseCryptLib/BaseCryptLib.inf
  Crc32Lib|MdePkg/Library/Crc32Lib/Crc32Lib.inf
  FdtLib|MdePkg/Library/BaseFdtLib/libfdt/libfdt.inf

  # Qualcomm libraries
  QcomGpioLib|Silicon/Qualcomm/Lib/QcomGpioLib/QcomGpioLib.inf
  QcomI2cLib|Silicon/Qualcomm/Lib/QcomI2cLib/QcomI2cLib.inf
  QcomSpmiLib|Silicon/Qualcomm/Lib/QcomSpmiLib/QcomSpmiLib.inf
  QcomClockLib|Silicon/Qualcomm/Lib/QcomClockLib/QcomClockLib.inf
  QcomPmicLib|Silicon/Qualcomm/Lib/QcomPmicLib/QcomPmicLib.inf
  QcomUsbLib|Silicon/Qualcomm/Lib/QcomUsbLib/QcomUsbLib.inf
  QcomMhiLib|Silicon/Qualcomm/Lib/QcomMhiLib/QcomMhiLib.inf
  QcomUfsLib|Silicon/Qualcomm/Lib/QcomUfsLib/QcomUfsLib.inf

  # Silicium libraries
  SiliciumPlatformLib|Silicium-ACPI/Silicon/Qualcomm/Lib/SiliciumPlatformLib/SiliciumPlatformLib.inf
  SiliciumAcpiLib|Silicium-ACPI/Silicon/Qualcomm/Lib/SiliciumAcpiLib/SiliciumAcpiLib.inf
  SiliciumSmcLib|Silicium-ACPI/Silicon/Qualcomm/Lib/SiliciumSmcLib/SiliciumSmcLib.inf
  SiliciumDisplayLib|Silicium-ACPI/Silicon/Qualcomm/Lib/SiliciumDisplayLib/SiliciumDisplayLib.inf

[Components]
  # Platform initialization
  Platforms/OnePlus/wafflePkg/PlatformPei/PlatformPei.inf
  Platforms/OnePlus/wafflePkg/PlatformDxe/PlatformDxe.inf
  Platforms/OnePlus/wafflePkg/WaffleInit/WaffleInit.inf

  # Qualcomm drivers
  Silicon/Qualcomm/Drivers/QcomGpio/QcomGpio.inf
  Silicon/Qualcomm/Drivers/QcomI2c/QcomI2c.inf
  Silicon/Qualcomm/Drivers/QcomSpmi/QcomSpmi.inf
  Silicon/Qualcomm/Drivers/QcomClock/QcomClock.inf
  Silicon/Qualcomm/Drivers/QcomPmic/QcomPmic.inf
  Silicon/Qualcomm/Drivers/QcomUsb/QcomUsb.inf
  Silicon/Qualcomm/Drivers/QcomMhi/QcomMhi.inf
  Silicon/Qualcomm/Drivers/QcomUfs/QcomUfs.inf
  Silicon/Qualcomm/Drivers/QcomDisplay/QcomDisplay.inf
  Silicon/Qualcomm/Drivers/QcomGpu/QcomGpu.inf
  Silicon/Qualcomm/Drivers/QcomAudio/QcomAudio.inf
  Silicon/Qualcomm/Drivers/QcomWifi/QcomWifi.inf
  Silicon/Qualcomm/Drivers/QcomBluetooth/QcomBluetooth.inf
  Silicon/Qualcomm/Drivers/QcomModem/QcomModem.inf

  # Silicium ACPI
  Silicium-ACPI/Silicon/Qualcomm/Drivers/AcpiPlatform/AcpiPlatform.inf
  Silicium-ACPI/Silicon/Qualcomm/Drivers/AcpiTables/AcpiTables.inf

  # DarwinBoot (XNU loader)
  Drivers/DarwinBoot/DarwinBoot.inf

  # Shell for debugging
  ShellPkg/Application/Shell/Shell.inf

[Components.AARCH64]
  # ARM64 specific
  MdePkg/Library/ArmLib/ArmLib.inf
  MdePkg/Library/ArmMmuLib/ArmMmuLib.inf
  MdePkg/Library/ArmSmcLib/ArmSmcLib.inf

[Patches]
  # GIC spurious interrupt fix
  Resources/MuPatches/Gic-Spurious.patch

[FV]
  FV_MAIN = FV/MAIN.fv
  FV_MAIN_FILES = FV/MAIN.fdf

[Depex]
  # Platform PEI runs first
  PlatformPei.Depex = BEFORE PlatformDxe
  # WaffleInit runs after platform init
  WaffleInit.Depex = AFTER PlatformDxe
  # DarwinBoot runs last
  DarwinBoot.Depex = AFTER WaffleInit