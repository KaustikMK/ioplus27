#!/usr/bin/env python3
"""
extract-waffle-firmware.py — Extract OnePlus 12 firmware for UEFI build
"""

import os
import sys
import tarfile
import shutil
from pathlib import Path

def extract_firmware(archive_path, extract_dir, delete_archive=False):
    """Extract firmware archive"""
    print(f"Extracting {archive_path} -> {extract_dir}")

    extract_dir = Path(extract_dir)
    extract_dir.mkdir(parents=True, exist_ok=True)

    try:
        with tarfile.open(archive_path, 'r:gz') as tar:
            tar.extractall(extract_dir)
    except Exception as e:
        print(f"error: extraction failed: {e}")
        return False

    print("Extraction complete")
    return True

def main():
    import argparse
    parser = argparse.ArgumentParser(description='Extract waffle firmware')
    parser.add_argument('--delete-archive', action='store_true', help='Delete archive after extraction')
    args = parser.parse_args()

    uefi = Path(os.environ.get('UNIXNU_UEFI', '../Mu_Silicium'))
    firmware_dir = uefi / 'Platforms' / 'OnePlus' / 'wafflePkg' / 'Firmware'
    archive_path = firmware_dir / 'firmware.tgz'
    extract_dir = firmware_dir / 'extracted'

    if not archive_path.exists():
        print(f"error: firmware archive not found: {archive_path}")
        return 1

    success = extract_firmware(archive_path, extract_dir, args.delete_archive)
    if not success:
        return 1

    if args.delete_archive:
        archive_path.unlink()
        print(f"Deleted archive: {archive_path}")

    return 0

if __name__ == '__main__':
    sys.exit(main())