#!/usr/bin/env python3
"""
seed-data-skip-setup.py — Mark Setup.app as done in Data seed
"""

import os
import sys
import argparse
import plistlib
from pathlib import Path

def main():
    parser = argparse.ArgumentParser(description='Mark Setup as done in Data seed')
    parser.add_argument('--data-seed', required=True, help='Path to Data seed root')
    args = parser.parse_args()

    data_seed = Path(args.data_seed)

    # Create .setup_done file
    setup_done = data_seed / 'private' / 'var' / '.setup_done'
    setup_done.parent.mkdir(parents=True, exist_ok=True)
    setup_done.write_text('1\n')

    # Update Setup plist
    setup_plist = data_seed / 'private' / 'var' / 'mobile' / 'Library' / 'Preferences' / 'com.apple.Setup.plist'
    setup_plist.parent.mkdir(parents=True, exist_ok=True)

    plist_data = {
        'DidSeePrivacy': True,
        'DidSeeSync': True,
        'DidSeeSiri': True,
        'DidSeeAppAnalytics': True,
        'DidSeeiCloudLogin': True,
        'DidSeeiCloudKeychain': True,
        'DidSeeTouchID': True,
        'DidSeeFaceID': True,
        'DidSeePasscode': True,
        'LastSeenBuddyBuildVersion': '24A446',
        'LastSeenOSVersion': '27.0.1',
    }

    with open(setup_plist, 'wb') as f:
        plistlib.dump(plist_data, f)

    print(f"Marked Setup as done in {data_seed}")
    return 0

if __name__ == '__main__':
    sys.exit(main())