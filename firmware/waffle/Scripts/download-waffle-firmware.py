#!/usr/bin/env python3
"""
download-waffle-firmware.py — Download OnePlus 12 firmware for UEFI build
"""

import os
import sys
import hashlib
import urllib.request
from pathlib import Path

FIRMWARE_URL = "https://example.com/placeholder-firmware.tgz"  # TODO: Replace with actual URL
FIRMWARE_SHA256 = "placeholder"
FIRMWARE_MD5 = "placeholder"
FIRMWARE_SIZE = 0

def download_file(url, dest, expected_sha256, expected_md5, expected_size):
    """Download file with progress and verification"""
    print(f"Downloading {url} -> {dest}")

    def progress(block_num, block_size, total_size):
        if total_size > 0:
            percent = min(100, block_num * block_size * 100 // total_size)
            sys.stdout.write(f"\rProgress: {percent}% ({block_num * block_size}/{total_size})")
            sys.stdout.flush()

    try:
        urllib.request.urlretrieve(url, dest, progress)
        print()  # New line after progress
    except Exception as e:
        print(f"\nerror: download failed: {e}")
        return False

    # Verify size
    actual_size = dest.stat().st_size
    if expected_size > 0 and actual_size != expected_size:
        print(f"error: size mismatch: expected {expected_size}, got {actual_size}")
        return False

    # Verify MD5
    md5 = hashlib.md5()
    with open(dest, 'rb') as f:
        for chunk in iter(lambda: f.read(8192), b''):
            md5.update(chunk)
    if expected_md5 != "placeholder" and md5.hexdigest() != expected_md5:
        print(f"error: MD5 mismatch: expected {expected_md5}, got {md5.hexdigest()}")
        return False

    # Verify SHA256
    sha256 = hashlib.sha256()
    with open(dest, 'rb') as f:
        for chunk in iter(lambda: f.read(8192), b''):
            sha256.update(chunk)
    if expected_sha256 != "placeholder" and sha256.hexdigest() != expected_sha256:
        print(f"error: SHA256 mismatch: expected {expected_sha256}, got {sha256.hexdigest()}")
        return False

    print("Download verified successfully")
    return True

def main():
    uefi = Path(os.environ.get('UNIXNU_UEFI', '../Mu_Silicium'))
    firmware_dir = uefi / 'Platforms' / 'OnePlus' / 'wafflePkg' / 'Firmware'
    firmware_dir.mkdir(parents=True, exist_ok=True)

    firmware_path = firmware_dir / 'firmware.tgz'

    if firmware_path.exists():
        print(f"Firmware already exists: {firmware_path}")
        return 0

    if FIRMWARE_URL == "https://example.com/placeholder-firmware.tgz":
        print("WARNING: Using placeholder firmware URL")
        print("Please update FIRMWARE_URL in this script with actual OnePlus 12 firmware URL")
        # Create dummy firmware for testing
        firmware_path.write_bytes(b"DUMMY FIRMWARE")
        return 0

    success = download_file(FIRMWARE_URL, firmware_path, FIRMWARE_SHA256, FIRMWARE_MD5, FIRMWARE_SIZE)
    return 0 if success else 1

if __name__ == '__main__':
    sys.exit(main())