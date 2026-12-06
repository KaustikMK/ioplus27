#!/usr/bin/env python3
"""
check-waffle.py — Verify waffle UEFI build
"""

import os
import sys
from pathlib import Path

def check_uefi_build(uefi_dir):
    """Verify UEFI build outputs"""
    print(f"Checking UEFI build in {uefi_dir}")

    uefi = Path(uefi_dir)
    build_dir = uefi / 'Build' / 'wafflePkg' / 'DEBUG_CLANGPDB' / 'FV'

    required_files = [
        'SILICIUM_UEFI.fd',
    ]

    for f in required_files:
        path = build_dir / f
        if path.exists():
            size = path.stat().st_size
            print(f"  OK: {f} ({size} bytes)")
        else:
            print(f"  MISSING: {f}")
            return False

    return True

def main():
    uefi = Path(os.environ.get('UNIXNU_UEFI', '../Mu_Silicium'))

    success = check_uefi_build(uefi)
    return 0 if success else 1

if __name__ == '__main__':
    sys.exit(main())