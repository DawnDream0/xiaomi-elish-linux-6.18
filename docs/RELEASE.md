# 小米平板 5 Pro Wi-Fi 线刷说明

适用于 **elish / K81A，FPC 侧边指纹**。系统为澎湃 OS 4（OS4.0.6.0.XPYCNXM），内核为 Linux 6.18.32。请勿用于 5G 版或其他机型。

## 刷机前

- 确认 Bootloader 已解锁，备份个人文件和应用数据，准备好绑定的小米账号。刷入后不要重新锁定 Bootloader。
- 在电脑上安装 Android SDK Platform-Tools，确认能在终端运行 `fastboot`。完整解压压缩包，保留所有文件的相对位置。
- 核对下载文件的 SHA-256。解压后可在包内执行 `shasum -a 256 -c SHA256SUMS.txt`，Linux 可用 `sha256sum -c SHA256SUMS.txt`。如有不一致，请停止刷入。
- 平板关机后按住电源键和音量下键进入 Fastboot。连接电脑，只接一台设备，运行 `fastboot getvar product`，确认结果为 `elish`。

## 选择一个脚本

**仅当现有系统采用相同的原厂硬件认证服务和数据分区格式时，才可保留数据升级。** 从软件凭据或其他系统迁移时，旧密码和应用密钥可能失效。请先导出数据，确认备份可用后再选择清空刷入。

| 用户数据 | Root | macOS / Linux | Windows |
| --- | --- | --- | --- |
| 保留 | Magisk | `./flash_all_except_storage.sh` | `flash_all_except_storage.bat` |
| 保留 | 无 | `./flash_all_except_storage_no_magisk.sh` | `flash_all_except_storage_no_magisk.bat` |
| **清空** | Magisk | `./flash_all.sh` | `flash_all.bat` |
| **清空** | 无 | `./flash_all_no_magisk.sh` | `flash_all_no_magisk.bat` |

在解压目录中运行所选命令。默认面板为华星光电（CSOT）。京东方（BOE）面板需在命令后加 `--panel boe`，例如 `./flash_all_except_storage.sh --panel boe`。BOE 尚未实机验证。若无法确定面板型号，请先核实再刷入。

脚本写入启动和系统分区并激活 A 槽。保留数据入口跳过 `userdata` 和 `metadata`，**清空入口会擦除全部用户数据并重写 metadata**。刷写过程中不要拔线。出现错误时请保留终端输出，停止后续操作。

## 首次开机与使用限制

- 首次启动可能需要用绑定的小米账号激活。请设置并记住锁屏密码。使用 USB 调试时，首次连接需在平板上确认授权。
- 带 Root 版本可安装随包提供的 Magisk 31.1 管理器。无 Root 版本仍使用 magiskinit 引导，不启用 Magisk 的 Root 服务。
- 本移植系统关闭了 AVB 校验，SELinux 处于 Permissive 模式，用户数据未启用文件级加密。请勿将本机用于存放敏感数据。
- 指纹使用原厂认证服务。人脸解锁采用 2D 软件比对，未接入 TEE，不能用于支付认证。相关开源许可见 `FACE-LICENSES.txt`。
- 启动画面切换可能短暂黑屏。原生分辨率支持 120 Hz，部分应用开关动画仍会掉帧。低电量关机充电和长时间待机后的唤醒尚未完整验证。
