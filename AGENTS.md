# OnePlus 12 (waffle) iOS Port — Agent Instructions

## iOSOnAnd Tracker

This port is tracked at: **https://hackios.appaiproxy.com/device/oneplus-12**

Follow the **iosonand-tracker skill** (`.claude/skills/iosonand-tracker/SKILL.md`; latest at https://hackios.appaiproxy.com/SKILL.md).

### Tracker Update Policy
- Ask once how tracker updates and release posts should go (auto, ask, off) — stored in `~/.config/iosonand/agent-prefs.json`
- Update after a phone boot or release as chosen
- **Always ask and show the file and caption before uploading any image or video**
- Only claim what a log, capture, or pushed doc shows

### Repo Lineage (record on tracker)
- Base: `UniXNU/UniXNU` — relation: `fork-of` (iOS 27 native XNU via UEFI)
- Uses: `qarzis/ios-waffle` — relation: `uses` (board config, touch, wifi, display)
- Uses: `akshaynexus/OneiOS` — relation: `uses` (GPU stack, video-encode, audio, BT bridges)
- Uses: `Droid-VM/NativeMetal` — relation: `uses` (Metal frontend for Adreno)
- Uses: `steelbrain/metal2vulkan` — relation: `uses` (Metal→Vulkan translation)
- Uses: `akshaynexus/iOSPlus10` — relation: `uses` (debug tooling: bootlog, panic, USB console)

---

## Language & Crate Import Rules (STRICT)

**Do not rewrite logic that exists in popular crates or reference repos.**

### 1. Popular crates.io first (standard formats/protocols)
`uefi`, `android-sparse`, `lzfse_rust`, `lzma-rs`, `flate2`, `zip`, `plist`, `simple_asn1`, `object`, `goblin`, `gimli`, `addr2line`, `macos-unifiedlogs`, `ureq`, `clap`, etc.

### 2. Import akshaynexus/OneiOS library crates via Cargo git dependencies (MIT)
Add to `Cargo.toml`:
```toml
oneios-image = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-imagebuild = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-tweaks = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-ios = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-sym = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-ksym = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-log = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-ioslog = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-a64 = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-prelink = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-kernel = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-phone = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-package = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-serve = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-conf = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-json = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-common = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }

# On-device runtime (Rust 1.85+)
xh-core = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
xnuhost-abi = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
xnuloader = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
onebridges = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
onecamera = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneencoder = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-display = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-switches = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
xnuhost = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
oneios-gunyah = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
drm2kgsl-sys = { git = "https://github.com/akshaynexus/OneiOS", rev = "<commit>" }
```

### 3. Install & call existing Rust CLIs via Cargo (MIT)
```bash
# UEFI/fastboot ports (HackiOS, ios-sweet, Mu-Silicium)
cargo install --git https://github.com/akshaynexus/iOSPlus10 op10tool

# General iOS/XNU tooling
cargo install --git https://github.com/akshaynexus/OneiOS oneios-tool
```

### 4. Only write new code when nothing above covers it
- **Rust**: boot tools, loaders, UEFI apps (`uefi` crate), host/flashing tools, daemons, services, driver logic behind thin C/C++ shim
- **C/C++ only where Rust can't go**: XNU itself, IOKit C++ interfaces, patches to existing C/C++, vendor ABIs
- **No Python** in anything that ships/runs on device; Python OK for small dev scripts

### 5. Licenses & Credit
- Keep all license headers
- Credit every imported/reused crate in `THIRD_PARTY_LICENSES.md` and `NOTICE`

---

## Boot Debugging (Phase 0 — Before First Boot)

Port these from `akshaynexus/iOSPlus10` (read raw GitHub, no clone needed):

| Patch/Script | Purpose | Source |
|--------------|---------|--------|
| `patches/xnu/0367-negroni-bootlog.patch` | Persist last boots console to userdata (survives USB loss) | https://raw.githubusercontent.com/akshaynexus/iOSPlus10/main/patches/xnu/0367-negroni-bootlog.patch |
| `patches/xnu/README-bootlog.md` | Bootlog patch docs | https://raw.githubusercontent.com/akshaynexus/iOSPlus10/main/patches/xnu/README-bootlog.md |
| `patches/xnu/0360-negroni-panic-usb.patch` | Keep USB alive after panic, log to live console | https://raw.githubusercontent.com/akshaynexus/iOSPlus10/main/patches/xnu/0360-negroni-panic-usb.patch |
| `patches/xnu/README-panic.md` | Panic USB patch docs | https://raw.githubusercontent.com/akshaynexus/iOSPlus10/main/patches/xnu/README-panic.md |
| `scripts/debug/usblog.sh` | UDP 5140 kernel console stream | https://raw.githubusercontent.com/akshaynexus/iOSPlus10/main/scripts/debug/usblog.sh |
| `docs/usb-network.md` | Host-side USB network docs | https://raw.githubusercontent.com/akshaynexus/iOSPlus10/main/docs/usb-network.md |
| `patches/xnu/README-usb.md` | USB gadget patches | https://raw.githubusercontent.com/akshaynexus/iOSPlus10/main/patches/xnu/README-usb.md |

### Unified Debug CLI (create in first commit)
```bash
./iosport boot-log      # capture/decode boot log (USB UDP 5140)
./iosport panic         # fetch + symbolize last panic
./iosport log --follow  # live console (UDP 5140 over USB)
./iosport ctl           # USB command server (UDP 5141)
./iosport phone         # stage/check images over adb
```
Wraps `op10tool` (native) — call its crates, don't reimplement.

---

## Porting Order (Phases)

| Phase | Focus | Tracker Areas |
|-------|-------|---------------|
| 0 | Debug infra, repo setup | — |
| 1 | Board bring-up: memory map, DT, UEFI, USB debug console | `boot` |
| 2 | Display, touch, storage (UFS 4.0/APFS), buttons | `display`, `touch`, `storage` |
| 3 | **GPU acceleration** (critical): NativeAdrenoMetal → metal2vulkan-rt → Turnip → drm2kgsl → KGSL → Adreno 750 | `gpu`, `metal`, `gles`, `video-encode` |
| 4 | Wi-Fi, audio, Bluetooth, battery, modem (parallel) | `wifi`, `audio`, `bluetooth`, `battery`, `modem` |

---

## Key References (cloned in ~/ios-port/)

| Repo | Purpose | Branch/Commit |
|------|---------|---------------|
| `UniXNU/UniXNU` | **Base** — iOS 27 XNU, UEFI boot, UniXNU boot manager | `main` |
| `qarzis/ios-waffle` | Board config, DT, working touch/wifi/boot (HackiOS iOS 16.5) | `main` |
| `akshaynexus/OneiOS` | GPU stack (NativeAdrenoMetal, metal2vulkan-rt, Turnip patches), video-encode, audio/BT bridges | `main` (commit `0cc96d48`) |
| `Droid-VM/NativeMetal` | Metal frontend for Adreno | `main` |
| `steelbrain/metal2vulkan` | Metal→Vulkan translation (32 rt + 42 A750 patches) | `main` |
| `akshaynexus/iOSPlus10` | Debug tooling (bootlog, panic, USB console, op10tool) | `main` |
| `LineageOS/android_device_oneplus_waffle` | Board config, DT, init, proprietary blobs | `lineage-23.0` |
| `LineageOS/android_kernel_oneplus_sm8650` | Kernel source (6.1), defconfig, drivers | `lineage-23.0` |

---

## Known GPU Issues to Preempt (from tracker)

| Symptom | Fix (from similar ports) |
|---------|---------------------------|
| White widgets/snapshots | `AppleVideoToolboxParavirtualizationDriver` + MediaCodec HEVC encoder (OneiOS `oneencoder` crate) |
| Black widgets/blurs/lock screen | Check Metal plug-in refusal logs; keep widgets on CPU path until Metal covers them |
| GPU faults/hangs/OOM | Fault recovery + logging (Tab S7+ pattern); you have 12-24GB RAM |
| Artifacts/tearing | `inFlightSemaphore` (max 2), `dw_surf_table` IOSurface tracking, `SWEET_MTL2_FLUSH=1` |

Log each: `node cli.mjs gpu-issue-add oneplus-12 "<symptom>" --kind <kind> --cause "..." --source "..."`

---

## Tracker Commands Cheatsheet

```bash
# Login (once)
node cli.mjs login

# Register repo + device
node cli.mjs repo-add YOUR_GITHUB/hakios-xnu-kernel-waffle --device oneplus-12

# Record lineage
node cli.mjs repo-lineage YOUR_GITHUB/hakios-xnu-kernel-waffle --base UniXNU/UniXNU --relation fork-of
node cli.mjs repo-lineage YOUR_GITHUB/hakios-xnu-kernel-waffle --base qarzis/ios-waffle --relation uses
node cli.mjs repo-lineage YOUR_GITHUB/hakios-xnu-kernel-waffle --base akshaynexus/OneiOS --relation uses

# Set area status (after each boot that proves something)
node cli.mjs status-set oneplus-12 boot in-progress --detail "Board bring-up: memory map, DT, UEFI" --source "https://github.com/YOUR_GITHUB/hakios-xnu-kernel-waffle/commit/<sha>"

# GPU record when drawing
node cli.mjs gpu-set oneplus-12 --method metal-vulkan --stack "NativeAdrenoMetal -> metal2vulkan-rt -> Turnip -> drm2kgsl -> KGSL -> Adreno 750" --fps "60-120" --fps-note "target" --repos "YOUR_GITHUB/hakios-xnu-kernel-waffle" --source "https://github.com/YOUR_GITHUB/hakios-xnu-kernel-waffle/commit/<sha>"
```