/*
 * ACPI Tables for OnePlus 12 (waffle)
 * SM8650 / Snapdragon 8 Gen 3
 */

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/DevicePathLib.h>
#include <Library/HobLib.h>
#include <Library/PcdLib.h>
#include <Library/SiliciumAcpiLib.h>
#include <Library/SiliciumPlatformLib.h>
#include <Library/SiliciumSmcLib.h>
#include <Protocol/AcpiTable.h>
#include <Protocol/Smbios.h>
#include <IndustryStandard/Acpi.h>

// ─── ACPI Table Signatures ──────────────────────────────────────────────

#define EFI_ACPI_6_3_SYSTEM_DESCRIPTION_TABLE_SIGNATURE  SIGNATURE_32('A', 'P', 'I', 'C')
#define EFI_ACPI_6_3_DIFFERENTIATED_SYSTEM_DESCRIPTION_TABLE_SIGNATURE  SIGNATURE_32('D', 'S', 'D', 'T')
#define EFI_ACPI_6_3_FIXED_ACPI_DESCRIPTION_TABLE_SIGNATURE  SIGNATURE_32('F', 'A', 'C', 'T')
#define EFI_ACPI_6_3_MULTIPLE_APIC_DESCRIPTION_TABLE_SIGNATURE  SIGNATURE_32('A', 'P', 'I', 'C')
#define EFI_ACPI_6_3_SERIAL_PORT_CONSOLE_REDIRECTION_TABLE_SIGNATURE  SIGNATURE_32('S', 'P', 'C', 'R')
#define EFI_ACPI_6_3_HARDWARE_REDUCED_ACPI_PLATFORM_TABLE_SIGNATURE  SIGNATURE_32('H', 'R', 'A', 'P')

// ─── Table Revision ────────────────────────────────────────────────────

#define EFI_ACPI_TABLE_REVISION  1

// ─── Forward Declarations ──────────────────────────────────────────────

EFI_STATUS
EFIAPI
AcpiTablesEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  );

STATIC
EFI_STATUS
InstallAcpiTables (
  IN EFI_ACPI_TABLE_PROTOCOL  *AcpiTable
  );

STATIC
EFI_STATUS
InstallSmbiosTables (
  IN EFI_SMBIOS_PROTOCOL  *Smbios
  );

// ─── RSDP ──────────────────────────────────────────────────────────────

STATIC EFI_ACPI_6_3_ROOT_SYSTEM_DESCRIPTION_POINTER mRsdp = {
  .Signature = "RSD PTR ",
  .Checksum = 0,
  .OemId = "ONEPLS",
  .Revision = 2,
  .RsdtAddress = 0,  // Filled at runtime
  .Length = sizeof(EFI_ACPI_6_3_ROOT_SYSTEM_DESCRIPTION_POINTER),
  .XsdtAddress = 0,  // Filled at runtime
  .ExtendedChecksum = 0,
  .Reserved = {0}
};

// ─── XSDT ──────────────────────────────────────────────────────────────

STATIC EFI_ACPI_6_3_EXTENDED_SYSTEM_DESCRIPTION_TABLE mXsdt = {
  .Header = {
    .Signature = EFI_ACPI_6_3_EXTENDED_SYSTEM_DESCRIPTION_TABLE_SIGNATURE,
    .Length = sizeof(EFI_ACPI_6_3_EXTENDED_SYSTEM_DESCRIPTION_TABLE),
    .Revision = 1,
    .Checksum = 0,
    .OemId = "ONEPLS",
    .OemTableId = "WAFFLE  ",
    .OemRevision = 0x00000001,
    .CreatorId = "ONEP",
    .CreatorRevision = 0x00000001
  },
  .TableOffsetEntry = {
    // Filled at runtime
  }
};

// ─── FADT ──────────────────────────────────────────────────────────────

STATIC EFI_ACPI_6_3_FIXED_ACPI_DESCRIPTION_TABLE mFadt = {
  .Header = {
    .Signature = EFI_ACPI_6_3_FIXED_ACPI_DESCRIPTION_TABLE_SIGNATURE,
    .Length = sizeof(EFI_ACPI_6_3_FIXED_ACPI_DESCRIPTION_TABLE),
    .Revision = 6,
    .Checksum = 0,
    .OemId = "ONEPLS",
    .OemTableId = "WAFFLE  ",
    .OemRevision = 0x00000001,
    .CreatorId = "ONEP",
    .CreatorRevision = 0x00000001
  },
  .FirmwareCtrl = 0,
  .Dsdt = 0,  // Filled at runtime
  .Reserved = 0,
  .PreferredPmProfile = 1,  // Mobile
  .SciInt = 9,
  .SmiCmd = 0,
  .AcpiEnable = 0,
  .AcpiDisable = 0,
  .S4BiosReq = 0,
  .PstateCnt = 0,
  .Pm1aEvtBlk = 0,
  .Pm1bEvtBlk = 0,
  .Pm1aCntBlk = 0,
  .Pm1bCntBlk = 0,
  .Pm2CntBlk = 0,
  .PmTmrBlk = 0,
  .Gpe0Blk = 0,
  .Gpe1Blk = 0,
  .Pm1EvtLen = 4,
  .Pm1CntLen = 2,
  .Pm2CntLen = 0,
  .PmTmrLen = 4,
  .Gpe0BlkLen = 0,
  .Gpe1BlkLen = 0,
  .Gpe1Base = 0,
  .CstCnt = 0,
  .PLvl2Lat = 0,
  .PLvl3Lat = 0,
  .FlushSize = 0,
  .FlushStride = 0,
  .DutyOffset = 0,
  .DutyWidth = 0,
  .DayAlrm = 0,
  .MonAlrm = 0,
  .Century = 0,
  .IaPcBootArch = EFI_ACPI_6_3_IA_PC_BOOT_ARCH_LEGACY_DEVICES,
  .Reserved = 0,
  .Flags = EFI_ACPI_6_3_HW_REDUCED_ACPI |
           EFI_ACPI_6_3_SLEEP_BUTTON |
           EFI_ACPI_6_3_RTC_S4 |
           EFI_ACPI_6_3_TMR_VAL_EXT |
           EFI_ACPI_6_3_DCK_CAP |
           EFI_ACPI_6_3_RESET_REG_SUP |
           EFI_ACPI_6_3_SEALED_CASE,
  .ResetReg = {
    .AddressSpaceId = EFI_ACPI_6_3_SYSTEM_MEMORY,
    .RegisterBitWidth = 8,
    .RegisterBitOffset = 0,
    .AccessSize = EFI_ACPI_6_3_ACCESS_SIZE_BYTE,
    .Address = 0x0000000000000CF9  // Standard reset register
  },
  .ResetValue = 0x06,
  .ArmBootArch = EFI_ACPI_6_3_ARM_BOOT_ARCH_PSCI_COMPLIANT |
                 EFI_ACPI_6_3_ARM_BOOT_ARCH_PSCI_USE_HVC,
  .MinorVersion = 0,
  .XFirmwareCtrl = 0,
  .XDsdt = 0,
  .XPm1aEvtBlk = { EFI_ACPI_6_3_SYSTEM_MEMORY, 0, 0, 4, 0 },
  .XPm1bEvtBlk = { EFI_ACPI_6_3_SYSTEM_MEMORY, 0, 0, 4, 0 },
  .XPm1aCntBlk = { EFI_ACPI_6_3_SYSTEM_MEMORY, 0, 0, 2, 0 },
  .XPm1bCntBlk = { EFI_ACPI_6_3_SYSTEM_MEMORY, 0, 0, 2, 0 },
  .XPm2CntBlk = { EFI_ACPI_6_3_SYSTEM_MEMORY, 0, 0, 0, 0 },
  .XPmTmrBlk = { EFI_ACPI_6_3_SYSTEM_MEMORY, 0, 0, 4, 0 },
  .XGpe0Blk = { EFI_ACPI_6_3_SYSTEM_MEMORY, 0, 0, 0, 0 },
  .XGpe1Blk = { EFI_ACPI_6_3_SYSTEM_MEMORY, 0, 0, 0, 0 },
  .SleepControlReg = { EFI_ACPI_6_3_SYSTEM_IO, 8, 0, 1, 0 },
  .SleepStatusReg = { EFI_ACPI_6_3_SYSTEM_IO, 8, 0, 1, 0 },
  .HypervisorVendorId = 0
};

// ─── MADT ──────────────────────────────────────────────────────────────

STATIC EFI_ACPI_6_3_MULTIPLE_APIC_DESCRIPTION_TABLE mMadt = {
  .Header = {
    .Signature = EFI_ACPI_6_3_MULTIPLE_APIC_DESCRIPTION_TABLE_SIGNATURE,
    .Length = sizeof(EFI_ACPI_6_3_MULTIPLE_APIC_DESCRIPTION_TABLE) +
              8 * sizeof(EFI_ACPI_6_3_GIC_STRUCTURE) +
              sizeof(EFI_ACPI_6_3_GIC_DISTRIBUTOR_STRUCTURE) +
              sizeof(EFI_ACPI_6_3_GIC_ITS_STRUCTURE),
    .Revision = 5,
    .Checksum = 0,
    .OemId = "ONEPLS",
    .OemTableId = "WAFFLE  ",
    .OemRevision = 0x00000001,
    .CreatorId = "ONEP",
    .CreatorRevision = 0x00000001
  },
  .LocalApicAddress = 0,
  .Flags = 0
};

// ─── GIC Structures (8 CPUs) ───────────────────────────────────────────

STATIC EFI_ACPI_6_3_GIC_STRUCTURE mGicCpuIf[8] = {
  { .Type = EFI_ACPI_6_3_GIC, .Length = sizeof(EFI_ACPI_6_3_GIC_STRUCTURE),
    .GicVersion = 3, .PerformanceInterruptGsiv = 25, .ParkingProtocolVersion = 1,
    .MaintenanceInterruptGsiv = 26, .ProcessorId = 0, .AcpiProcessorUid = 0,
    .Flags = EFI_ACPI_6_3_GIC_ENABLED },
  { .Type = EFI_ACPI_6_3_GIC, .Length = sizeof(EFI_ACPI_6_3_GIC_STRUCTURE),
    .GicVersion = 3, .PerformanceInterruptGsiv = 25, .ParkingProtocolVersion = 1,
    .MaintenanceInterruptGsiv = 26, .ProcessorId = 1, .AcpiProcessorUid = 1,
    .Flags = EFI_ACPI_6_3_GIC_ENABLED },
  { .Type = EFI_ACPI_6_3_GIC, .Length = sizeof(EFI_ACPI_6_3_GIC_STRUCTURE),
    .GicVersion = 3, .PerformanceInterruptGsiv = 25, .ParkingProtocolVersion = 1,
    .MaintenanceInterruptGsiv = 26, .ProcessorId = 2, .AcpiProcessorUid = 2,
    .Flags = EFI_ACPI_6_3_GIC_ENABLED },
  { .Type = EFI_ACPI_6_3_GIC, .Length = sizeof(EFI_ACPI_6_3_GIC_STRUCTURE),
    .GicVersion = 3, .PerformanceInterruptGsiv = 25, .ParkingProtocolVersion = 1,
    .MaintenanceInterruptGsiv = 26, .ProcessorId = 3, .AcpiProcessorUid = 3,
    .Flags = EFI_ACPI_6_3_GIC_ENABLED },
  { .Type = EFI_ACPI_6_3_GIC, .Length = sizeof(EFI_ACPI_6_3_GIC_STRUCTURE),
    .GicVersion = 3, .PerformanceInterruptGsiv = 25, .ParkingProtocolVersion = 1,
    .MaintenanceInterruptGsiv = 26, .ProcessorId = 4, .AcpiProcessorUid = 4,
    .Flags = EFI_ACPI_6_3_GIC_ENABLED },
  { .Type = EFI_ACPI_6_3_GIC, .Length = sizeof(EFI_ACPI_6_3_GIC_STRUCTURE),
    .GicVersion = 3, .PerformanceInterruptGsiv = 25, .ParkingProtocolVersion = 1,
    .MaintenanceInterruptGsiv = 26, .ProcessorId = 5, .AcpiProcessorUid = 5,
    .Flags = EFI_ACPI_6_3_GIC_ENABLED },
  { .Type = EFI_ACPI_6_3_GIC, .Length = sizeof(EFI_ACPI_6_3_GIC_STRUCTURE),
    .GicVersion = 3, .PerformanceInterruptGsiv = 25, .ParkingProtocolVersion = 1,
    .MaintenanceInterruptGsiv = 26, .ProcessorId = 6, .AcpiProcessorUid = 6,
    .Flags = EFI_ACPI_6_3_GIC_ENABLED },
  { .Type = EFI_ACPI_6_3_GIC, .Length = sizeof(EFI_ACPI_6_3_GIC_STRUCTURE),
    .GicVersion = 3, .PerformanceInterruptGsiv = 25, .ParkingProtocolVersion = 1,
    .MaintenanceInterruptGsiv = 26, .ProcessorId = 7, .AcpiProcessorUid = 7,
    .Flags = EFI_ACPI_6_3_GIC_ENABLED }
};

STATIC EFI_ACPI_6_3_GIC_DISTRIBUTOR_STRUCTURE mGicDist = {
  .Type = EFI_ACPI_6_3_GIC_DISTRIBUTOR,
  .Length = sizeof(EFI_ACPI_6_3_GIC_DISTRIBUTOR_STRUCTURE),
  .GicVersion = 3,
  .GicDistributorBaseAddress = 0x17100000,
  .SystemVectorBase = 0,
  .GicVersionMajor = 3,
  .GicVersionMinor = 0
};

STATIC EFI_ACPI_6_3_GIC_ITS_STRUCTURE mGicIts = {
  .Type = EFI_ACPI_6_3_GIC_ITS,
  .Length = sizeof(EFI_ACPI_6_3_GIC_ITS_STRUCTURE),
  .GicItsBaseAddress = 0x17200000,
  .Reserved = 0
};

// ─── SPCR ──────────────────────────────────────────────────────────────

STATIC EFI_ACPI_6_3_SERIAL_PORT_CONSOLE_REDIRECTION_TABLE mSpcr = {
  .Header = {
    .Signature = EFI_ACPI_6_3_SERIAL_PORT_CONSOLE_REDIRECTION_TABLE_SIGNATURE,
    .Length = sizeof(EFI_ACPI_6_3_SERIAL_PORT_CONSOLE_REDIRECTION_TABLE),
    .Revision = 2,
    .Checksum = 0,
    .OemId = "ONEPLS",
    .OemTableId = "WAFFLE  ",
    .OemRevision = 0x00000001,
    .CreatorId = "ONEP",
    .CreatorRevision = 0x00000001
  },
  .InterfaceType = EFI_ACPI_6_3_SPCR_INTERFACE_ARM_PL011,
  .Reserved = {0, 0, 0},
  .BaseAddress = { EFI_ACPI_6_3_SYSTEM_MEMORY, 0, 0, 0x0, 0x0A000000 },
  .InterruptType = EFI_ACPI_6_3_SPCR_INT_GIC,
  .Irq = 0x100,
  .GlobalSystemInterrupt = 0x110,
  .BaudRate = 3,  // 115200
  .Parity = 0,
  .StopBits = 1,
  .FlowControl = 0,
  .TerminalType = 0,
  .Language = 0,
  .PciDeviceId = 0,
  .PciVendorId = 0,
  .PciBusNumber = 0,
  .PciDeviceNumber = 0,
  .PciFunctionNumber = 0,
  .PciFlags = 0,
  .PciSegment = 0,
  .Reserved2 = 0
};

// ─── DSDT ──────────────────────────────────────────────────────────────

// Forward declaration - actual DSDT is built from ASL
STATIC EFI_ACPI_DESCRIPTION_HEADER mDsdt = {
  .Signature = EFI_ACPI_6_3_DIFFERENTIATED_SYSTEM_DESCRIPTION_TABLE_SIGNATURE,
  .Length = 0,  // Filled at runtime
  .Revision = 2,
  .Checksum = 0,
  .OemId = "ONEPLS",
  .OemTableId = "WAFFLE  ",
  .OemRevision = 0x00000001,
  .CreatorId = "ONEP",
  .CreatorRevision = 0x00000001
};

// ─── Table Array ───────────────────────────────────────────────────────

STATIC EFI_ACPI_DESCRIPTION_HEADER *mAcpiTables[] = {
  (EFI_ACPI_DESCRIPTION_HEADER *)&mFadt,
  (EFI_ACPI_DESCRIPTION_HEADER *)&mMadt,
  (EFI_ACPI_DESCRIPTION_HEADER *)&mSpcr,
  (EFI_ACPI_DESCRIPTION_HEADER *)&mDsdt,
  NULL
};

// ─── Entry Point ───────────────────────────────────────────────────────

EFI_STATUS
EFIAPI
AcpiTablesEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS Status;
  EFI_ACPI_TABLE_PROTOCOL *AcpiTable;
  EFI_SMBIOS_PROTOCOL *Smbios;

  DEBUG ((DEBUG_INFO, "Waffle: Installing ACPI tables\n"));

  // Locate ACPI Table Protocol
  Status = gBS->LocateProtocol (&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&AcpiTable);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: Failed to locate ACPI Table Protocol: %r\n", Status));
    return Status;
  }

  // Locate SMBIOS Protocol
  Status = gBS->LocateProtocol (&gEfiSmbiosProtocolGuid, NULL, (VOID **)&Smbios);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: Failed to locate SMBIOS Protocol: %r\n", Status));
  }

  // Install ACPI tables
  Status = InstallAcpiTables (AcpiTable);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: Failed to install ACPI tables: %r\n", Status));
    return Status;
  }

  // Install SMBIOS tables
  if (!EFI_ERROR (Status)) {
    Status = InstallSmbiosTables (Smbios);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "Waffle: Failed to install SMBIOS tables: %r\n", Status));
    }
  }

  return Status;
}

// ─── Install ACPI Tables ────────────────────────────────────────────────

STATIC
EFI_STATUS
InstallAcpiTables (
  IN EFI_ACPI_TABLE_PROTOCOL  *AcpiTable
  )
{
  EFI_STATUS Status;
  UINTN TableKey;

  // Install XSDT
  Status = AcpiTable->InstallAcpiTable (
    AcpiTable,
    (VOID *)&mXsdt,
    mXsdt.Header.Length,
    &TableKey
  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: Failed to install XSDT: %r\n", Status));
    return Status;
  }

  // Install FADT
  Status = AcpiTable->InstallAcpiTable (
    AcpiTable,
    (VOID *)&mFadt,
    mFadt.Header.Length,
    &TableKey
  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: Failed to install FADT: %r\n", Status));
    return Status;
  }

  // Install MADT
  Status = AcpiTable->InstallAcpiTable (
    AcpiTable,
    (VOID *)&mMadt,
    mMadt.Header.Length,
    &TableKey
  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: Failed to install MADT: %r\n", Status));
    return Status;
  }

  // Install SPCR
  Status = AcpiTable->InstallAcpiTable (
    AcpiTable,
    (VOID *)&mSpcr,
    mSpcr.Header.Length,
    &TableKey
  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: Failed to install SPCR: %r\n", Status));
    return Status;
  }

  // Install DSDT (placeholder - actual DSDT loaded from file)
  DEBUG ((DEBUG_INFO, "Waffle: ACPI tables installed\n"));

  return EFI_SUCCESS;
}

// ─── Install SMBIOS Tables ─────────────────────────────────────────────

STATIC
EFI_STATUS
InstallSmbiosTables (
  IN EFI_SMBIOS_PROTOCOL  *Smbios
  )
{
  EFI_STATUS Status;
  EFI_SMBIOS_HANDLE SmbiosHandle;

  // Type 0 - BIOS Information
  SMBIOS_TABLE_TYPE0 BiosInfo = {
    .Hdr = { .Type = 0, .Length = sizeof(SMBIOS_TABLE_TYPE0), .Handle = 0 },
    .Vendor = "OnePlus",
    .BiosVersion = "1.0",
    .BiosReleaseDate = "12/06/2026",
    .BiosSize = 64,
    .BiosCharacteristics = 0x00000000,
    .BIOSCharacteristicsExtensionBytes = { 0x00, 0x00 },
    .SystemBiosMajorRelease = 1,
    .SystemBiosMinorRelease = 0,
    .EmbeddedControllerFirmwareMajorRelease = 0xFF,
    .EmbeddedControllerFirmwareMinorRelease = 0xFF
  };

  Status = Smbios->Add (Smbios, NULL, &SmbiosHandle, (EFI_SMBIOS_TABLE_HEADER *)&BiosInfo);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: Failed to add Type 0 SMBIOS: %r\n", Status));
    return Status;
  }

  // Type 1 - System Information
  SMBIOS_TABLE_TYPE1 SysInfo = {
    .Hdr = { .Type = 1, .Length = sizeof(SMBIOS_TABLE_TYPE1), .Handle = 0 },
    .Manufacturer = "OnePlus",
    .ProductName = "OnePlus 12",
    .Version = "1.0",
    .SerialNumber = "CPH2581",
    .Uuid = { 0xEA, 0x17, 0xCD, 0xFB, 0x30, 0xF1, 0x4C, 0xC0, 0x8B, 0xB8, 0x7B, 0xF5, 0x14, 0x82, 0xF7, 0x47 },
    .WakeUpType = 0x06,
    .SKUNumber = "CPH2581",
    .Family = "OnePlus 12"
  };

  Status = Smbios->Add (Smbios, NULL, &SmbiosHandle, (EFI_SMBIOS_TABLE_HEADER *)&SysInfo);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: Failed to add Type 1 SMBIOS: %r\n", Status));
    return Status;
  }

  // Type 2 - Base Board Information
  SMBIOS_TABLE_TYPE2 BoardInfo = {
    .Hdr = { .Type = 2, .Length = sizeof(SMBIOS_TABLE_TYPE2), .Handle = 0 },
    .Manufacturer = "OnePlus",
    .ProductName = "waffle",
    .Version = "1.0",
    .SerialNumber = "24825",
    .AssetTag = "OnePlus 12",
    .FeatureFlags = 0x01,
    .LocationInChassis = "System Board",
    .ChassisHandle = 0xFFFF,
    .BoardType = 0x0A,
    .NumberOfContainedObjectHandles = 0
  };

  Status = Smbios->Add (Smbios, NULL, &SmbiosHandle, (EFI_SMBIOS_TABLE_HEADER *)&BoardInfo);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: Failed to add Type 2 SMBIOS: %r\n", Status));
    return Status;
  }

  // Type 3 - Chassis Information
  SMBIOS_TABLE_TYPE3 ChassisInfo = {
    .Hdr = { .Type = 3, .Length = sizeof(SMBIOS_TABLE_TYPE3), .Handle = 0 },
    .Manufacturer = "OnePlus",
    .Type = 0x09,  // Portable
    .Version = "1.0",
    .SerialNumber = "CPH2581",
    .AssetTag = "OnePlus 12",
    .BootupState = 0x03,
    .PowerSupplyState = 0x03,
    .ThermalState = 0x03,
    .SecurityStatus = 0x03,
    .OemDefined = 0,
    .Height = 0,
    .NumberOfPowerCords = 1,
    .ContainedElementCount = 0,
    .ContainedElementRecordLength = 0
  };

  Status = Smbios->Add (Smbios, NULL, &SmbiosHandle, (EFI_SMBIOS_TABLE_HEADER *)&ChassisInfo);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: Failed to add Type 3 SMBIOS: %r\n", Status));
    return Status;
  }

  // Type 4 - Processor Information (8 CPUs)
  for (UINT8 i = 0; i < 8; i++) {
    SMBIOS_TABLE_TYPE4 ProcInfo = {
      .Hdr = { .Type = 4, .Length = sizeof(SMBIOS_TABLE_TYPE4), .Handle = 0 },
      .Socket = "CPU" + i,
      .ProcessorType = 0x03,  // Central Processor
      .ProcessorFamily = 0xA5,  // ARM64
      .ProcessorManufacturer = "ARM",
      .ProcessorId = { .Signature = 0x410FD080, .FeatureFlags = 0x00000000 },
      .ProcessorVersion = "Cortex-X4/A720/A520",
      .Voltage = 0x80,
      .ExternalClock = 0x1800,  // 24 MHz
      .MaxSpeed = (i == 0) ? 3300 : (i < 4) ? 3200 : 2300,
      .CurrentSpeed = (i == 0) ? 3300 : (i < 4) ? 3200 : 2300,
      .Status = 0x41,
      .ProcessorUpgrade = 0x01,
      .L1CacheHandle = 0xFFFF,
      .L2CacheHandle = 0xFFFF,
      .L3CacheHandle = 0xFFFF,
      .SerialNumber = "CPU" + i,
      .AssetTag = "CPU" + i,
      .PartNumber = "SM8650",
      .CoreCount = 1,
      .EnabledCoreCount = 1,
      .ThreadCount = 1,
      .ProcessorCharacteristics = 0x00,
      .ProcessorFamily2 = 0x00
    };

    Status = Smbios->Add (Smbios, NULL, &SmbiosHandle, (EFI_SMBIOS_TABLE_HEADER *)&ProcInfo);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "Waffle: Failed to add Type 4 SMBIOS for CPU %d: %r\n", i, Status));
      return Status;
    }
  }

  // Type 16 - Physical Memory Array
  SMBIOS_TABLE_TYPE16 MemArray = {
    .Hdr = { .Type = 16, .Length = sizeof(SMBIOS_TABLE_TYPE16), .Handle = 0 },
    .Location = 0x03,  // System Board
    .Use = 0x03,  // System Memory
    .MemoryErrorCorrection = 0x06,  // Multi-bit ECC
    .MaximumCapacity = 0x80000000,  // 2 GB per array (total 12-24 GB)
    .MemoryErrorInformationHandle = 0xFFFE,
    .NumberOfMemoryDevices = 4,
    .ExtendedMaximumCapacity = 0x800000000  // 32 GB
  };

  Status = Smbios->Add (Smbios, NULL, &SmbiosHandle, (EFI_SMBIOS_TABLE_HEADER *)&MemArray);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: Failed to add Type 16 SMBIOS: %r\n", Status));
    return Status;
  }

  // Type 17 - Memory Device (4 channels)
  for (UINT8 i = 0; i < 4; i++) {
    SMBIOS_TABLE_TYPE17 MemDevice = {
      .Hdr = { .Type = 17, .Length = sizeof(SMBIOS_TABLE_TYPE17), .Handle = 0 },
      .MemoryArrayHandle = 0x1000,
      .MemoryErrorInformationHandle = 0xFFFE,
      .TotalWidth = 64,
      .DataWidth = 64,
      .Size = 0x800,  // 2 GB per channel
      .FormFactor = 0x0D,  // Row of chips
      .DeviceSet = 0,
      .DeviceLocator = "DIMM" + i,
      .BankLocator = "BANK" + i,
      .MemoryType = 0x18,  // LPDDR5X
      .TypeDetail = 0x00,
      .Speed = 4266,
      .Manufacturer = "Samsung",
      .SerialNumber = 0,
      .AssetTag = "LPDDR5X",
      .PartNumber = "K3KL9L90CM",
      .Attributes = 0,
      .ExtendedSize = 0x2000,
      .ConfiguredMemorySpeed = 4266,
      .MinimumVoltage = 1100,
      .MaximumVoltage = 1200,
      .ConfiguredVoltage = 1100
    };

    Status = Smbios->Add (Smbios, NULL, &SmbiosHandle, (EFI_SMBIOS_TABLE_HEADER *)&MemDevice);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "Waffle: Failed to add Type 17 SMBIOS for DIMM %d: %r\n", i, Status));
      return Status;
    }
  }

  // Type 19 - Memory Array Mapped Address
  SMBIOS_TABLE_TYPE19 MemArrayMap = {
    .Hdr = { .Type = 19, .Length = sizeof(SMBIOS_TABLE_TYPE19), .Handle = 0 },
    .StartingAddress = 0x80000000,
    .EndingAddress = 0xFFFFFFFF,
    .MemoryArrayHandle = 0x1000,
    .PartitionWidth = 1
  };

  Status = Smbios->Add (Smbios, NULL, &SmbiosHandle, (EFI_SMBIOS_TABLE_HEADER *)&MemArrayMap);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: Failed to add Type 19 SMBIOS: %r\n", Status));
    return Status;
  }

  // Type 32 - System Boot Information
  SMBIOS_TABLE_TYPE32 BootInfo = {
    .Hdr = { .Type = 32, .Length = sizeof(SMBIOS_TABLE_TYPE32), .Handle = 0 },
    .BootStatus = 0x00
  };

  Status = Smbios->Add (Smbios, NULL, &SmbiosHandle, (EFI_SMBIOS_TABLE_HEADER *)&BootInfo);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Waffle: Failed to add Type 32 SMBIOS: %r\n", Status));
    return Status;
  }

  DEBUG ((DEBUG_INFO, "Waffle: SMBIOS tables installed\n"));
  return EFI_SUCCESS;
}