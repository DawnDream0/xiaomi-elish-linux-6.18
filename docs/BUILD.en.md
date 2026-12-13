# Building and restoring elish

[Project](../README.en.md) · [中文](BUILD.md)

Run the commands from the repository root. For an unpacked K81A FPC package, keep the signed kernel and matching modules together. The build uses JDK 17 or newer, Android SDK 36, Build Tools 36.0.0, Node.js and the device tree compiler tools.

```bash
PACKAGE_DIR=/path/to/unpacked-release
bash scripts/build-face.sh
ELISH_FPC=1 ELISH_KERNEL_IMAGE=dist/Image \
  node scripts/pack-display.mjs "${PACKAGE_DIR:?}/images" build/display/images
```

Both variants contain the local 2D face service. The MiTEE experiment has a separate boot image. The following instructions cover the base build. They do not create a full fastboot package.

### Prerequisites

- **Host**: macOS (Apple Silicon) or Linux (ARM64/x86_64) with Docker, Python 3.10+, `dtc` (`device-tree-compiler`), `adb` / `fastboot`, and **Android NDK r27 / r28+** (with API 35 LLVM toolchain; set `ANDROID_NDK_HOME` if installed in a custom path).
- **Target Device**: Bootloader-unlocked Xiaomi Pad 5 Pro Wi-Fi (`elish` / `M2105K81AC`) running Xiaomi HyperOS 4 (Android 17) with root access on stock kernel for initial backup and firmware extraction.

### Step 1: Extract Stock Backups, Firmware Blobs & System Link Stubs

Proprietary firmware binaries and stock partition images are excluded from Git. Connect your tablet over ADB and run:

```bash
./scripts/extract-device-deps.sh "<YOUR_DEVICE_SERIAL>"
```

### Step 2: Build Userspace HALs & Mainline Linux 6.18.32 Kernel

```bash
# 1. Build 32/64-bit userspace HALs, GLES shim, KeyMint/Gatekeeper, FastRPC & runtime patchers
./scripts/build-userspace.sh

# 2. Build Docker image, fetch Linux 6.18.32 from kernel.org, and compile kernel + modules
./scripts/build-kernel.sh
```

### Step 3: Pack Boot v3 / Vendor Boot v3 / DTBO Images

Choose `csot` (most common) or `boe` matching your display panel:

```bash
export ANDROID_SERIAL="<YOUR_DEVICE_SERIAL>"
export PANEL="csot"   # or boe

python3 scripts/patch-elish-dtb-for-abl.py \
  --in "dist/dtbs/sm8250-xiaomi-elish-${PANEL}.dtb" \
  --out "dist/dtbs/sm8250-xiaomi-elish-${PANEL}-abl.dtb"

python3 scripts/build-dtbo.py --out dist/dtbo-6.18.32-elish.img

python3 scripts/pack-bootimg.py repack-vendor-boot \
  --base "backups/${ANDROID_SERIAL}/vendor_boot_a.img" \
  --dtb "dist/dtbs/sm8250-xiaomi-elish-${PANEL}-abl.dtb" \
  --extra-cmdline "panic=5 loglevel=7 ignore_loglevel clk_ignore_unused pd_ignore_unused androidboot.selinux=permissive" \
  --out "dist/vendor_boot-6.18.32-elish-${PANEL}-drm.img"

python3 scripts/pack-early-adb-boot.py \
  --base "backups/${ANDROID_SERIAL}/boot_a.img" \
  --out build/boot-6.18.32-elish-overlay.img

./scripts/patch-magisk-boot.sh /path/to/Magisk-v31.1.apk \
  build/boot-6.18.32-elish-overlay.img dist/boot-6.18.32-elish.img
```

---

## Flashing and restoring boot partitions

> Back up boot_a, vendor_boot_a and dtbo_a before flashing. Restoring these partitions does not restore super, app data or the previous credentials.

### Flash & Boot Linux 6.18.32 (in Fastboot mode)

```bash
# Defaults to csot panel; pass ELISH_PANEL=boe for BOE panels
ANDROID_SERIAL="<YOUR_DEVICE_SERIAL>" ./scripts/boot-618-safe.sh
```

### Restore Stock Linux 4.19 HyperOS 4

```bash
# Option A: Bit-for-bit stock boot_a / vendor_boot_a / dtbo_a restoration
ANDROID_SERIAL="<YOUR_DEVICE_SERIAL>" ./scripts/restore-stock.sh

# Option B: Stock 4.19 kernel with persistent early USB ADB before lockscreen unlock
ANDROID_SERIAL="<YOUR_DEVICE_SERIAL>" ./scripts/restore-stock.sh --early-adb
```
