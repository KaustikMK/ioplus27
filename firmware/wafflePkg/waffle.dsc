##
# Copyright (c) 2011 - 2022, ARM Limited. All rights reserved.
# Copyright (c) 2014, Linaro Limited. All rights reserved.
# Copyright (c) 2015 - 2020, Intel Corporation. All rights reserved.
# Copyright (c) 2018, Bingxing Wang. All rights reserved.
# Copyright (c) Microsoft Corporation.
#
# SPDX-License-Identifier: BSD-2-Clause-Patent
##

################################################################################
#
# Defines Section - statements that will be processed to create a Makefile.
#
################################################################################

[Defines]
  PLATFORM_NAME                  = waffle
  PLATFORM_GUID                  = EA17CDFB-30F1-4CC0-8BB8-7BF51482F747
  PLATFORM_VERSION               = 0.1
  DSC_SPECIFICATION              = 0x00010005
  OUTPUT_DIRECTORY               = Build/wafflePkg
  SUPPORTED_ARCHITECTURES        = AARCH64
  BUILD_TARGETS                  = RELEASE|DEBUG
  SKUID_IDENTIFIER               = DEFAULT
  FLASH_DEFINITION               = wafflePkg/waffle.fdf
  USE_CUSTOM_DISPLAY_DRIVER      = 0

  #
  # 0 = SM8650-AA
  # 1 = SM8650-Q-AA
  # 2 = SM8650-AB
  # 3 = SM8650-Q-AB
  # 4 = SM8650-AC
  #
  SOC_TYPE                       = 2

!include LanaiPkg/LanaiPkg.dsc.inc

[PcdsFixedAtBuild]
  #
  # DDR Memory
  #
  gArmTokenSpaceGuid.PcdSystemMemoryBase|0x80000000

  #
  # UEFI Stack
  #
  gArmPlatformTokenSpaceGuid.PcdCPUCoresStackBase|0xA760D000
  gArmPlatformTokenSpaceGuid.PcdCPUCorePrimaryStackSize|0x40000

  #
  # SMBIOS
  #
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemManufacturer|"OnePlus"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailModel|"waffle"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemModel|"OnePlus 12"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemRetailSku|"CPH2581"
  gSiliciumPkgTokenSpaceGuid.PcdSmbiosSystemBoardModel|"24825"

  #
  # Simple Frame Buffer
  #
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferWidth|1440
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferHeight|3168
  gSiliciumPkgTokenSpaceGuid.PcdFrameBufferColorDepth|32

  #
  # Platform PEI
  #
  gQcomPkgTokenSpaceGuid.PcdPlatformType|"LA"

[LibraryClasses]
  #
  # Memory Libraries
  #
  MemoryMapLib|wafflePkg/Library/MemoryMapLib/MemoryMapLib.inf

  #
  # QCOM Libraries
  #
  ConfigurationMapLib|wafflePkg/Library/ConfigurationMapLib/ConfigurationMapLib.inf

[Components]
  #
  # ACPI Tables
  #
  waffle/AcpiTables.inf

[Components.AARCH64]
  #
  # SEC
  #
  SiliciumPkg/Sec/Sec.inf

  #
  # CPU
  #
  ArmPkg/Drivers/CpuDxe/CpuDxe.inf

  #
  # PCI
  #
  MdeModulePkg/Universal/PciHostBridgeDxe/PciHostBridgeDxe.inf

  #
  # RAM Manager
  #
  SiliciumPkg/Drivers/RamManagerDxe/RamManagerDxe.inf

  #
  # SmBios
  #
  MdeModulePkg/Universal/SmbiosDxe/SmbiosDxe.inf
  SiliciumPkg/Drivers/SmBiosTableDxe/SmBiosTableDxe.inf

  #
  # ACPI
  #
  INF MdeModulePkg/Universal/Acpi/AcpiTableDxe/AcpiTableDxe.inf
  INF MdeModulePkg/Universal/Acpi/AcpiPlatformDxe/AcpiPlatformDxe.inf
  INF waffle/AcpiTables.inf

  #
  # IORT DT
  #
  INF QcomPkg/Drivers/IortDtDxe/IortDtDxe.inf

  #
  # Device Tree
  #
  INF EmbeddedPkg/Drivers/DtPlatformDxe/DtPlatformDxe.inf
  FILE FREEFORM = 25462CDA-221F-47DF-AC1D-259CFAA4E326 {
    SECTION RAW = wafflePkg/FdtBlob/lanai-oneplus-waffle.dtb
    SECTION UI = "DeviceTreeBlob"
  }

  !include QcomPkg/Extra.fdf.inc

  #
  # Display - use SimpleFbDxe from SiliciumPkg (available)
  #
  INF SiliciumPkg/Drivers/SimpleFbDxe/SimpleFbDxe.inf

  #
  # Storage - UFS
  #
  INF MdeModulePkg/Universal/UfsDxe/UfsDxe.inf

  #
  # USB
  #
  INF MdeModulePkg/Universal/UsbDxe/UsbDxe.inf

  #
  # Serial
  #
  INF MdeModulePkg/Universal/SerialDxe/SerialDxe.inf

  #
  # GPIO - platform specific, use QcomPkg if available
  #
  # INF QcomPkg/Drivers/GpioDxe/GpioDxe.inf

  #
  # RNG
  #
  INF MdeModulePkg/Universal/RngDxe/RngDxe.inf

  #
  # TPM
  #
  INF MdeModulePkg/Universal/Tpm2Dxe/Tpm2Dxe.inf

  #
  # Watchdog
  #
  INF MdeModulePkg/Universal/WatchdogDxe/WatchdogDxe.inf

  #
  # Boot Manager
  #
  INF MdeModulePkg/Universal/BdsDxe/BdsDxe.inf

  #
  # Shell
  #
  ShellPkg/Application/Shell/Shell.inf