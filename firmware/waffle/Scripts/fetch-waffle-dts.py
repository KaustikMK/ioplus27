#!/usr/bin/env python3
"""
fetch-waffle-dts.py — Fetch and prepare waffle device tree for UEFI build
"""

import os
import sys
import subprocess
import shutil
from pathlib import Path

def run_cmd(cmd, cwd=None):
    """Run command and return (success, output)"""
    try:
        result = subprocess.run(cmd, shell=True, cwd=cwd, capture_output=True, text=True)
        return result.returncode == 0, result.stdout + result.stderr
    except Exception as e:
        return False, str(e)

def main():
    # Get paths from environment
    tree = Path(os.environ.get('UNIXNU_TREE', '.'))
    uefi = Path(os.environ.get('UNIXNU_UEFI', '../Mu_Silicium'))
    out = Path(os.environ.get('UNIXNU_OUT', 'out'))

    if not uefi.exists():
        print(f"error: UEFI path not found: {uefi}")
        return 1

    # Source DTS from device tree
    src_dts = tree / 'device' / 'waffle' / 'dts' / 'waffle.dts'
    if not src_dts.exists():
        print(f"error: source DTS not found: {src_dts}")
        return 1

    # Destination in UEFI tree
    dst_dir = uefi / 'Platforms' / 'OnePlus' / 'wafflePkg' / 'Dts'
    dst_dir.mkdir(parents=True, exist_ok=True)
    dst_dts = dst_dir / 'waffle.dts'

    # Copy DTS
    shutil.copy2(src_dts, dst_dts)
    print(f"Copied {src_dts} -> {dst_dts}")

    # Copy SOC DTS include
    src_soc = tree / 'soc' / 'sm8650' / 'dts' / 'sm8650.dtsi'
    if src_soc.exists():
        dst_soc = dst_dir / 'sm8650.dtsi'
        shutil.copy2(src_soc, dst_soc)
        print(f"Copied {src_soc} -> {dst_soc}")

    # Compile DTB
    dtb_out = out / 'waffle.dtb'
    dtb_out.parent.mkdir(parents=True, exist_ok=True)

    # Use dtc from UEFI tree
    dtc = uefi / 'BaseTools' / 'Source' / 'C' / 'bin' / 'dtc'
    if not dtc.exists():
        # Try system dtc
        success, output = run_cmd('which dtc')
        if success:
            dtc = Path(output.strip())
        else:
            print("error: dtc not found")
            return 1

    cmd = f'"{dtc}" -I dts -O dtb -o "{dtb_out}" "{dst_dts}"'
    success, output = run_cmd(cmd)
    if not success:
        print(f"error: dtc failed: {output}")
        return 1

    print(f"Compiled DTB: {dtb_out}")
    return 0

if __name__ == '__main__':
    sys.exit(main())