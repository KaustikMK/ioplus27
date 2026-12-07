/*
 * Memory Map Library for OnePlus 12 (waffle)
 * SM8650 / Snapdragon 8 Gen 3
 */

#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/HobLib.h>
#include <Library/PcdLib.h>

/**
  Returns the memory map for the platform.

  @param[out] MemoryMap     Pointer to an array of ARM_MEMORY_REGION_DESCRIPTOR.
  @param[out] MemoryMapSize Pointer to the number of elements in MemoryMap.

  @return EFI_SUCCESS       Memory map returned successfully.
**/
EFI_STATUS
EFIAPI
GetMemoryMap (
  OUT ARM_MEMORY_REGION_DESCRIPTOR **MemoryMap,
  OUT UINTN *MemoryMapSize
  )
{
  STATIC ARM_MEMORY_REGION_DESCRIPTOR MemoryMap[] = {
    // Name, Address, Length, Attributes
    {
      "Hypervisor",
      0x80000000,
      0x04000000,
      ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK
    },
    {
      "UEFI FD",
      0x84000000,
      0x04000000,
      ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK
    },
    {
      "CPU Vectors",
      0x88000000,
      0x00200000,
      ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK
    },
    {
      "Stacks",
      0x88200000,
      0x00400000,
      ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK
    },
    {
      "Heap",
      0x88600000,
      0x02000000,
      ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK
    },
    {
      "DXE Heap",
      0x8A600000,
      0x04000000,
      ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK
    },
    {
      "FV",
      0x8E600000,
      0x04000000,
      ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK
    },
    {
      "Framebuffer",
      0x92600000,
      0x02000000,
      ARM_MEMORY_REGION_ATTRIBUTE_WRITE_THROUGH
    },
    {
      "UEFI Runtime",
      0x94600000,
      0x02000000,
      ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK
    },
    {
      "Reserved",
      0x96600000,
      0x02000000,
      ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK
    },
    {
      "System Memory",
      0x98600000,
      0x67A00000,
      ARM_MEMORY_REGION_ATTRIBUTE_WRITE_BACK
    },
    // Terminator
    {
      NULL,
      0,
      0,
      0
    }
  };

  *MemoryMap = MemoryMap;
  *MemoryMapSize = sizeof(MemoryMap) / sizeof(ARM_MEMORY_REGION_DESCRIPTOR);

  return EFI_SUCCESS;
}