# 构建与刷写

[项目首页](../README.md) · [线刷说明](RELEASE.md) · [English](BUILD.en.md)

从仓库根目录执行命令。更新现有 K81A FPC 包时，按下文的增量打包步骤操作。初始 boot 模板与完整线刷包的内容不同，单独替换 boot 不会更新 ODM 或 vendor。

## 1. 环境准备

- **宿主机**：macOS（Apple Silicon）或 Linux ARM64/x86_64，安装 Docker、Python 3.10+、`dtc`（`device-tree-compiler`）、`adb` / `fastboot`，以及 **Android NDK r27 / r28+**（包含 API 35 LLVM 工具链，可通过 `export ANDROID_NDK_HOME=...` 指定）。
- **目标设备**：小米平板 5 Pro Wi-Fi（`elish` / `M2105K81AC`），已解锁 Bootloader，系统为澎湃 OS 4（Android 17）并在原厂内核下具备临时或常驻 root 以提取分区备份与固件。

## 2. 从本人平板提取分区备份、专有微码与系统链接库

本仓库不包含任何受版权保护的高通/联咏专有固件或原厂系统镜像。首次构建前，连接平板并通过 ADB 提取到被 `.gitignore` 忽略的 `backups/`、`firmware/`、`build/` 目录：

```bash
# 若电脑同时连接了多台 Android 设备，请显式传入平板序列号或导出 ANDROID_SERIAL
./scripts/extract-device-deps.sh "<你的平板序列号>"
```

## 3. 编译用户态 HAL 与 Linux 6.18.32 主线内核

```bash
# 1. 编译全部 32/64 位用户态 HAL、GLES 垫片、KeyMint/Gatekeeper、FastRPC 与内存补丁工具
./scripts/build-userspace.sh

# 2. 自动构建 Docker 编译镜像、拉取 kernel.org Linux 6.18.32 源码并在区分大小写卷中编译内核与模块
./scripts/build-kernel.sh
```

内核、QTEE 和 FPC 共用 `elish-6.18.32` 构建卷。复用已有构建卷时，请在运行这三个脚本前将 `VOLUME_NAME` 统一设为该卷的名称。旧版 `0010` 可能覆盖键盘 Makefile，构建脚本会在编译前检查 `gpio_keys.o` 规则，链接后核对 `modules.builtin`。

指定仓库外的 PEM 文件可复用同一把内核模块签名密钥。PEM 需同时包含私钥和 X.509 证书，构建容器以只读方式读取该文件。

```bash
ELISH_MODULE_SIGNING_KEY=/path/to/module-signing.pem ./scripts/build-kernel.sh
```

### 增量构建的输入

FAT32 修复位于 [0025](../patches/0025-fat32-verify-fsinfo-free-hint.patch)。重新构建时应使用包含该补丁的 Image。只替换启动脚本不会更新 FAT32 写回逻辑。

仅重建 QTEE 模块时，在已有对应内核构建卷和 `ELISH_MODULE_SIGNING_KEY` 的环境下执行 `bash scripts/build-elish-qtee.sh`。脚本核对公钥，并用相同的内核 ABI 生成 `dist/qcomtee.ko`。完整内核构建也会生成该模块。

已有线刷包时，解包到独立目录，保留 Magisk 与免 Root 两个 boot。K81A FPC 版先运行 `bash scripts/build-elish-fpc.sh`，同时更新对应的 vendor_boot。编译当前内核和用户态后执行 `ELISH_FPC=1 node scripts/pack-display.mjs <已解包目录>/images build/display/images`。该工具按 newc 记录更新内核、双电量计等模块、启动脚本、显示服务、音频库、设置桥和固件映射，保留原有 ODM、Magisk 选项和两种 ABL 面板树的其余内容。需要 Node.js 和 `dtc`、`fdtoverlay`、`fdtget`、`fdtput`。打包覆盖层与普通设备树共用 `sm8250-xiaomi-elish-hall.dtsi`、`sm8250-xiaomi-elish-audio.dtsi` 和 `sm8250-xiaomi-elish-gpu.dtsi`。CSOT 打包还读取 `dist/dtbs/sm8250-xiaomi-elish-csot.dtb` 中的 PM8009 状态。只临时引导 boot 不更新 ODM、霍尔接线和板级功放参数。

### 重压缩 system_ext

旧版为容纳 PC 应用使用大块 LZMA。当前使用 Zstandard 和 64 KiB 压缩簇，内核需要 `CONFIG_EROFS_FS_ZIP_ZSTD=y`。以下命令针对从原线刷包提取的 `system_ext_a.img`，在独立构建目录中执行。需要 Go 1.21 以上和支持 LZMA、Zstandard 的 erofs-utils 1.8.6，`REPO` 指向仓库根目录。

```bash
set -eo pipefail
go build -o repack "$REPO/scripts/repack-system-ext.go"
fsck.erofs --extract=source --no-preserve system_ext_a.img
./repack tar system_ext_a.img source | mkfs.erofs -b4096 -zzstd,level=12 -C65536 --workers=6 -T1230768000 -U665eb250-af4a-5dbc-ab56-73db1ad558de --tar=f system_ext.img
./repack verify system_ext_a.img system_ext.img
fsck.erofs --extract=result --no-preserve system_ext.img
diff -qr --no-dereference source result
```

将新镜像和原包的另外六个分区交给 lpmake，保留原 super 大小、分组、只读标志和空 B 槽。新镜像比旧版大，必须按新分区表合成，不能原位覆盖旧偏移。

更新已合入 MSLg 的线刷包时，从待更新的 super 提取 `odm_a.img`，运行 `node scripts/pack-vendor-init.mjs <原 super.img> <odm_a.img> <新 super.img> odm`。该工具只替换 `/etc/init/mslgservice.rc` 的内联内容，保留其大小和所有其他字节。仅适用于本项目未压缩存放该文件的 ODM。存储路径只在初始化时挂载一次，重启 MSLGd 不触碰已有挂载。

处理旧版系统的启动项时，在项目根目录运行 `node scripts/pack-vendor-init.mjs <已解包目录>/images/super.img build/port-os4.0.6.0/elish_base/vendor_a.img build/display/super.img`。输出为新文件，原厂镜像保留。打包工具使用 `lpdump` 和 `dump.erofs` 定位未压缩的内联记录，跳过缺失的 UFS 调试脚本和当前内核未提供的 QSEECom 等待。恢复旧协议服务时需同步恢复该启动动作。

## 4. 打包可刷写的 Boot v3 / Vendor Boot v3 / DTBO 镜像

### 更新 K81A FPC 启动镜像

需有本地内核、已签名模块、原厂 VINTF 清单、已构建的图形和音频组件，以及一份已解包的 K81A FPC 线刷包。使用 JDK 17 以上、Android SDK 36、Build Tools 36.0.0、Node.js 和 dtc。脚本会下载并核对模型和 Android 库的 SHA-256。依赖许可见 [FACE-LICENSES.txt](FACE-LICENSES.txt)。

```bash
PACKAGE_DIR=/path/to/unpacked-release
bash scripts/build-face.sh
ELISH_FPC=1 ELISH_KERNEL_IMAGE=dist/Image \
  node scripts/pack-display.mjs "${PACKAGE_DIR:?}/images" build/display/images
```

输出目录中两种 boot 都包含软件 2D 人脸，原厂指纹、密码和独立触控服务保持启用。此命令不会刷写设备。线刷入口位于 [deploy/fastboot](../deploy/fastboot/)。发布时将其中的脚本与 [线刷说明](RELEASE.md)、[人脸组件许可](FACE-LICENSES.txt) 和 Magisk 安装包放在 `images/` 的同级目录，线刷说明命名为 `README.md`。随后为所有文件生成 `SHA256SUMS.txt`，连同顶层目录一起压缩。

### 初始镜像与设备树

根据面板型号选择 `csot`（华星光电，常见）或 `boe`（京东方）：

```bash
export ANDROID_SERIAL="<你的平板序列号>"
export PANEL="csot"   # 或 boe

# 1. 生成适配 V816 ABL 的设备树与空操作匹配 DTBO
python3 scripts/patch-elish-dtb-for-abl.py \
  --in "dist/dtbs/sm8250-xiaomi-elish-${PANEL}.dtb" \
  --out "dist/dtbs/sm8250-xiaomi-elish-${PANEL}-abl.dtb"

python3 scripts/build-dtbo.py --out dist/dtbo-6.18.32-elish.img

# 2. 基于原机备份重打包 vendor_boot 与带 overlay.d 内存桥接层的 boot 镜像
python3 scripts/pack-bootimg.py repack-vendor-boot \
  --base "backups/${ANDROID_SERIAL}/vendor_boot_a.img" \
  --dtb "dist/dtbs/sm8250-xiaomi-elish-${PANEL}-abl.dtb" \
  --extra-cmdline "panic=5 loglevel=7 ignore_loglevel clk_ignore_unused pd_ignore_unused androidboot.selinux=permissive" \
  --out "dist/vendor_boot-6.18.32-elish-${PANEL}-drm.img"

python3 scripts/pack-early-adb-boot.py \
  --base "backups/${ANDROID_SERIAL}/boot_a.img" \
  --out build/boot-6.18.32-elish-overlay.img

# 3. 使用与线刷包附带管理器同一份官方 Magisk APK 修补启动镜像
./scripts/patch-magisk-boot.sh /path/to/Magisk-v31.1.apk \
  build/boot-6.18.32-elish-overlay.img dist/boot-6.18.32-elish.img
```

触控 ramdisk 按 elish 的原厂 K81A 设备树选择 `firmware/novatek/novatek_nt36523_k81a_fw01.bin`（CSOT）和 `novatek_nt36523_k81a_fw02_pen.bin`（BOE）。使用原厂内置固件时，按这两个原始文件名保存，以便打包时确认对应面板。

## 5. 为线刷包构建 PC 应用的 ODM

WPS for PC、CAJ 和中望 CAD 共用同版本 HyperOS 的 MSLg `rootfs`、`mslgusrimg` 和原厂辅助脚本。将从原厂镜像提取的 elish ODM 目录保存为 `stock-odm/`。将设备上的 `find /odm -exec ls -ldnZ {} +` 输出保存为 `stock-odm-meta.txt`，以保留文件权限和 SELinux 标签。将 MSLg 资产保存为 `mslg-odm-<ODM 相对路径用连字符连接>`，例如 `mslg-odm-etc-assets-mslgusrimg`。使用含 LZMA 支持的 `erofs-utils` 构建并校验文件系统。

```bash
python3 scripts/build-mslg-odm.py --sources /path/to/odm-sources --out build/odm-with-mslg.img
```

合成线刷包的 `super.img` 时，将生成的镜像作为 `odm_a`。启动后由 `src/mslg/` 内的脚本准备运行时。PC 应用首次打开会解包各自的镜像，挂载成功后启动器继续加载。

---

## 刷写与恢复启动分区

> 先核对原机备份。以下两个脚本会写入 A 槽的 boot、vendor_boot 和 dtbo。恢复这三个分区不会还原 super、用户数据或密钥。原厂认证服务和旧软件凭据之间不能直接迁移密码。

### 刷入并启动 Linux 6.18.32（平板进入 Fastboot 模式后执行）

```bash
# 默认刷入 csot 面板镜像；若为京东方屏幕可指定 ELISH_PANEL=boe
ANDROID_SERIAL="<你的平板序列号>" ./scripts/boot-618-safe.sh
```

### 从备份恢复原机的三个启动分区

```bash
# 方式 A：逐字节恢复原机备份的 boot_a / vendor_boot_a / dtbo_a
ANDROID_SERIAL="<你的平板序列号>" ./scripts/restore-stock.sh

# 方式 B：恢复原厂 4.19 内核并附带锁屏早期 USB ADB
ANDROID_SERIAL="<你的平板序列号>" ./scripts/restore-stock.sh --early-adb
```
