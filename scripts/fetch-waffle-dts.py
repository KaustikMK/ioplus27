#!/usr/bin/env python3
"""
fetch-waffle-dts.py — Fetch waffle device tree for kernel build
"""

import os
import sys
import shutil
from pathlib import Path

def main():
    parser = argparse.ArgumentParser(description='Fetch waffle DTS for kernel')
    parser.add_argument('--out', required=True, help='Output directory')
    args = parser.parse_args()

    out_dir = Path(args.out)
    out_dir.mkdir(parents=True, exist_ok=True)

    # Copy from device tree
    src_dts = Path('device/waffle/dts/waffle.dts')
    src_soc = Path('soc/sm8650/dts/sm8650.dtsi')

    if src_dts.exists():
        shutil.copy2(src_dts, out_dir / 'waffle.dts')
        print(f"Copied {src_dts}")
    else:
        print(f"WARNING: {src_dts} not found")

    if src_soc.exists():
        shutil.copy2(src_soc, out_dir / 'sm8650.dtsi')
        print(f"Copied {src_soc}")
    else:
        print(f"WARNING: {src_soc} not found")

    print(f"DTS files copied to {out_dir}")
    return 0

if __name__ == '__main__':
    sys.exit(main())