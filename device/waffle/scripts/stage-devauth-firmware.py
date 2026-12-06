#!/usr/bin/env python3
"""
stage-devauth-firmware.py — Stage devauth firmware for iOS
"""

import os
import sys
import argparse
import shutil
from pathlib import Path

def main():
    parser = argparse.ArgumentParser(description='Stage devauth firmware')
    parser.add_argument('--firmware-dir', required=True, help='Source firmware directory')
    parser.add_argument('--out-dir', required=True, help='Output directory')
    args = parser.parse_args()

    src = Path(args.firmware_dir)
    dst = Path(args.out_dir) / 'firmware' / 'devauth'
    dst.mkdir(parents=True, exist_ok=True)

    # Copy devauth firmware files
    devauth_files = [
        'devauth.fw',
        'devauth.mbn',
        'devauth.mdt',
    ]

    for f in devauth_files:
        src_file = src / f
        if src_file.exists():
            shutil.copy2(src_file, dst / f)
            print(f"Staged {f}")
        else:
            print(f"WARNING: {f} not found in {src}")

    print(f"Devauth firmware staged to {dst}")
    return 0

if __name__ == '__main__':
    sys.exit(main())