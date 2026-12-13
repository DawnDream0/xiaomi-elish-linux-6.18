# 硬件与系统支持

[项目首页](../README.md) · [线刷说明](RELEASE.md) · [上游与许可证](REFERENCES.md)

实机为 K81A CSOT。表中记录了已实现的接口及已测试范围，未对 BOE 屏或 Goodix 指纹做实机验收。

| 模块 | 当前状态 | 主线驱动 / 自研桥接实现说明 |
| :--- | :---: | :--- |
| **高通 V816 ABL 引导** | 正常重启已确认 | 使用 Boot Header v3 并保留固件 `no-map` 内存区。恢复原厂普通重启模式后能进入系统，未验证内核崩溃后的自动恢复 |
| **11" 2560×1600 120 Hz 双路 DSI** | CSOT 亮屏已确认 | DRM 按面板指令分批广播，在新画面提交后点亮背光。120 Hz 为显示模式，应用切换仍有掉帧 |
| **Adreno 650 GPU Vulkan / GLES 加速** | 已接入 | Mesa 25.0.3 `Turnip` Vulkan 1.3 + Android 17 内置 `ANGLE` + 自研 `AIMapper V5` / `IAllocator V2` / `GLES` 垫片 |
| **澎湃实时毛玻璃与锁屏渐变模糊** | 已接入 | `SkiaVk` Kawase 背景模糊 + `MiuiSystemUI` 锁屏清晰壁纸与密码页 `backgroundBlurRadius=77` 全屏渐变毛玻璃 |
| **触控与主动笔** | 手指双击已确认 | `nt36523_ts.ko` 跟随 DRM 面板事件，独立恢复扫描。曾记录一次亮屏后触控看门狗，手写笔待实测 |
| **8× CS35L41 与麦克风** | 部分验证 | 按 K81A 通道匹配八份保护参数和出厂校准。双声道、语音、背面与有线耳麦切换待实测 |
| **USB 声卡及耳麦** | 策略已核对 | 使用原厂 `usb_audio_policy_configuration.xml`，由独立 USB HAL 处理输入输出。外设插拔和实际录放待测 |
| **前后置相机、自动对焦、录像与手电筒** | 已接入 | 主线 `camss` + 后置 `OV13B10`（13MP）+ `DW9714` 反差自动对焦 + 前置 `OV8856`（8MP）+ `PM8150L` 闪光灯 + 自研软 ISP Camera HAL3 |
| **Venus 硬件视频编解码** | 已接入 | 主线 `qcom-venus` 模块就绪 `/dev/video14`（解码）与 `/dev/video15`（编码），支持 1080p HEVC 录像与原画录屏 |
| **Wi-Fi 6 (`QCA6390`) 与澎湃妙享协同** | 已接入 | 主线 `ath11k_pci` + `pm8150_l16` 射频供电 + `bd_k81a.elf` + `wlan0`/`p2p0` 双接口，澎湃妙享手机投屏稳定建组 |
| **蓝牙 (`QCA6390`)** | 音箱播放已实测 | 软件 A2DP 输出。使用原厂 `LyraSdkSpp.apk` 补齐蓝牙扩展和音频监控的共享库依赖，扩展服务待复测 |
| **SLPI 45 路传感器与自动旋转** | 已枚举 45 路 | 通过本次启动在内存中的光感和惯性配置写入确认加载进度。仅在完全没有写入且 HAL 未启动时重试一次，实际旋转与光感待确认 |
| **音量加键与保护套开合** | 驱动已绑定 | 修复 `0010` 对键盘构建清单的覆盖，实机 Android 已启用 `gpio-keys` 输入设备，已注册 `KEY_VOLUMEUP`、`SW_LID` 和 `SW_TABLET_MODE`，保护套实体开合及折叠待验证 |
| **双电量计与背光调光** | 已实测 | `elish_dual_fg.ko` 汇总两路 GL56K251，系统可读取双电芯剩余电量与满充容量。`KTZ8866` 负责背光 |
| **锁屏密码、密钥库与小米云服务** | 原厂服务已注册 | `keystore2` 通过兼容层连接原厂 Keymaster，密钥协商成功。小米设备服务使用原厂 `cardapp`，首次设置通过。 |
| **USB 持久 ADB 与 MTP 文件传输** | 已接入 | ConfigFS `ffs.adb` + `ffs.mtp` 共存，并补齐 `/sys/class/android_usb/android0` 兼容节点 |
| **Type-C 与 OTG U 盘** | 机主确认识别、文件读写和安全弹出均通过，写入后复插可正常挂载 | 原厂 USB 1.2 服务上报 `port0`、双角色和电脑供电状态，`vold` 使用主线 xHCI 路径。内建 USB Storage、UAS、VFAT 和 exFAT。[有线调试角色切换](../scripts/ramdisk/elish618_otg.sh)仅处理纯 ADB 配置 |
| **关机充电** | 待实测 | 引导程序传入 `charger` 时由原厂充电服务接管显示。等待 USB、背光和两颗电量计就绪后映射临时节点，转入 Android 时撤销 |
| **WPS for PC、CAJ 和中望 CAD** | 镜像挂载已核对，文档读写待测 | ODM 提供 MSLg 运行时和镜像挂载服务。启动器在 90% 等待 EROFS 应用镜像挂载成功 |
| **侧边指纹与人脸** | FPC 与软件 2D 人脸已实测 | 两项均可录入及本人解锁。旧人脸模板需重新录入。软件人脸不支持 TEE 或支付，没有验证照片、视频防冒用。双击唤醒仍由独立服务同步。 |

## 显示服务

Android 通过 `android.hardware.graphics.composer3.IComposer/default` 调用[项目的 Composer3 服务](../src/composer3/elish618_composer3.cpp)。[init](../scripts/ramdisk/init.elish618.base.rc) 直接启动 `/debug_ramdisk/elish618_composer3`。[早期挂载](../scripts/ramdisk/elish618_early.sh)还把同一个文件覆盖到高通的 `/vendor/bin/hw/vendor.qti.hardware.display.composer-service` 路径。

当前服务向 SurfaceFlinger 请求 `CLIENT` 合成，再由 [DRM 代码](../src/composer3/drm_display_present.cpp) 提交合成结果。排查帧率时应区分面板刷新率、应用绘制和最终送显。

## 实机截图

> 截图来自小米平板 5 Pro Wi-Fi 的 CSOT 面板实机，界面可能随系统设置变化。

<table>
  <tr>
    <td align="center" width="50%">
      <img src="images/desktop-home-hyperos4.png" alt="澎湃 OS 4 横屏桌面与组件渲染" width="100%" />
      <br />
      <sub><b>澎湃 OS 4 横屏桌面（120Hz Turnip Vulkan + ANGLE）</b><br />桌面小部件与充电状态图标，120 Hz 为显示模式，应用帧率会波动</sub>
    </td>
    <td align="center" width="50%">
      <img src="images/control-center-blur.png" alt="控制中心实时 Kawase 毛玻璃与高光描边" width="100%" />
      <br />
      <sub><b>控制中心实时 Kawase 毛玻璃</b><br /><code>SkiaVk</code> 背景模糊与高光边缘</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="images/lockscreen-charging-6.18.32.png" alt="锁屏原彩壁纸与双电芯充电状态" width="100%" />
      <br />
      <sub><b>锁屏原彩壁纸与充电状态上报</b><br />锁屏壁纸清晰显示，双电芯 <code>bq27z561</code> 充电百分比与闪电图标正常同步</sub>
    </td>
    <td align="center" width="50%">
      <img src="images/magisk-v31.1.png" alt="Magisk v31.1 单流 Ramdisk 实机状态" width="100%" />
      <br />
      <sub><b>Magisk <code>v31.1 (31100)</code> 单流 Ramdisk</b><br />标准单流 gzip CPIO，官方直修保留 <code>overlay.d/</code>，另有免 Root 镜像</sub>
    </td>
  </tr>
  <tr>
    <td align="center" colspan="2">
      <img src="images/boot-splash-hyperos.png" alt="early-init 双路 C-PHY DSI 横屏澎湃开机画面" width="68%" />
      <br />
      <sub><b>early-init 双通道 C-PHY DSI 引导画面交接</b><br />保留 UEFI <code>cont-splash</code>（SMMU 1:1 映射 + MDSS/DPU PM + 双路 DSI PLL bias），首次接管仍完整初始化面板，从 A 槽启动时背光关闭 <code>147–150 ms</code></sub>
    </td>
  </tr>
</table>
