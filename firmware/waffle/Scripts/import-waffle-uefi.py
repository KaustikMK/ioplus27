#!/usr/bin/env python3
"""
import-waffle-uefi.py — Import extracted firmware into UEFI build
"""

import os
import sys
import shutil
from pathlib import Path

def import_firmware(src_dir, dst_dir):
    """Import firmware files into UEFI tree"""
    print(f"Importing firmware from {src_dir} -> {dst_dir}")

    src = Path(src_dir)
    dst = Path(dst_dir)
    dst.mkdir(parents=True, exist_ok=True)

    # Copy all firmware files
    for item in src.rglob('*'):
        if item.is_file():
            rel = item.relative_to(src)
            target = dst / rel
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(item, target)

    print("Firmware import complete")
    return True

def main():
    uefi = Path(os.environ.get('UNIXNU_UEFI', '../Mu_Silicium'))
    extract_dir = uefi / 'Platforms' / 'OnePlus' / 'wafflePkg' / 'Firmware' / 'extracted'
    import_dir = uefi / 'Platforms' / 'OnePlus' / 'wafflePkg' / 'Firmware' / 'Imported'

    if not extract_dir.exists():
        print(f"error: extracted firmware not found: {extract_dir}")
        return 1

    success = import_firmware(extract_dir, import_dir)
    return 0 if success else 1

if __name__ == '__main__':
    sys.exit(main())