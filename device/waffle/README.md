# OnePlus 12 (waffle) — UniXNU Device Port

## Device Information
- **Model**: OnePlus 12 (CPH2581 / PJD110)
- **SoC**: Snapdragon 8 Gen 3 (SM8650)
- **GPU**: Adreno 750 (Gen 7.9.1)
- **RAM**: 12/16/24 GB LPDDR5X
- **Storage**: 256/512/1 TB UFS 4.0
- **Display**: 6.82" LTPO AMOLED, 1440×3168 (516 PPI), 1–120 Hz, 4500 nits peak HDR
- **Touch**: Synaptics S3910 (in-display optical fingerprint)
- **Wi-Fi/BT**: Qualcomm WCN7850 (Wi-Fi 7, Bluetooth 5.4)
- **Audio**: ADSP AudioReach + dual NXP TFA9874
- **Battery**: ADSP PMIC (PMIC_RTR_ADSP_APPS)
- **Modem**: Qualcomm X75 5G (integrated)

## Boot Flow
```
Android → fastboot boot → UEFI (Mu-Silicium) → DarwinBoot → XNU (UniXNU) → iOS 27 userspace
```

## Current Status
| Area | Status | Notes |
|------|--------|-------|
| Boot | 🔄 In Progress | Board bring-up: memory map, DT, UEFI |
| Display | 📋 Planned | 1440×3168 LTPO AMOLED |
| Touch | 📋 Planned | Synaptics S3910 |
| GPU | 📋 Planned | Adreno 750 via NativeAdrenoMetal → metal2vulkan-rt → Turnip → drm2kgsl → KGSL |
| Wi-Fi | 📋 Planned | WCN7850 / ath12k |
| Audio | 📋 Planned | ADSP AudioReach + TFA9874 |
| Battery | 📋 Planned | ADSP PMIC |
| Bluetooth | 📋 Planned | WCN7850 BT |
| Modem | 📋 Planned | X75 5G |
| Storage | 📋 Planned | UFS 4.0 |

## Reference Ports
- **qarzis/ios-waffle** (HackiOS, iOS 16.5): Working boot, display, touch, Wi-Fi, GPU (Mesa GLES), audio, battery
- **akshaynexus/OneiOS** (OneiOS, iOS 27): Working Metal on Adreno 750 (S24 Ultra), video-encode, audio, BT bridges
- **UniXNU/UniXNU-sheng** (UniXNU, iPadOS 27): SM8550/Adreno 740 reference

## Build
```bash
# From UniXNU root
./unixnu build --device device/waffle
```

## Debug
Unified debug CLI (to be created in Phase 0):
```bash
./iosport boot-log      # Capture/decode boot log (USB UDP 5140)
./iosport panic         # Fetch + symbolize last panic
./iosport log --follow  # Live console (UDP 5140 over USB)
./iosport ctl           # USB command server (UDP 5141)
./iosport phone         # Stage/check images over adb
```

## Tracker
Device page: https://hackios.appaiproxy.com/device/oneplus-12