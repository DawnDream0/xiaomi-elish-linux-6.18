#!/system/bin/sh
# 保留本机音量曲线。主声卡只连机身和模拟耳机，A2DP 和 USB 各用厂商已有的独立 HAL。
awk '
  # 旧策略的 usb 模块只含附件模式。厂商完整 XML 还提供 USB 声卡和耳麦的双向端口。
  /<module name="usb" / {
    print "        <xi:include href=\"/vendor/etc/usb_audio_policy_configuration.xml\"/>"
    discard = "module"
    next
  }
  discard != "" {
    if (discard == "route" && /\/>/ || index($0, "</" discard ">"))
      discard = ""
    next
  }
  /<module name="primary" / { module = "primary" }
  /<module name="a2dp" / {
    module = "bluetooth"
    sub(/name="a2dp"/, "name=\"bluetooth\"")
    modules++
  }
  /<\/module>/ { module = "" }

  module == "primary" && /<mixPort name="(usb_surround_sound|hifi_input|hifi_playback)"/ {
    if ($0 !~ /\/>/) discard = "mixPort"
    next
  }
  module == "primary" && /<devicePort .*type="AUDIO_DEVICE_(OUT_BLUETOOTH_A2DP|(OUT|IN)_USB_)/ {
    if ($0 !~ /\/>/) discard = "devicePort"
    next
  }
  module == "primary" && /<route .*sink="(BT A2DP |USB Device Out|USB Headset Out|usb_surround_sound|hifi_input)/ {
    if ($0 !~ /\/>/) discard = "route"
    next
  }
  module == "primary" && /sources=/ {
    sub(/,USB Device In,USB Headset In/, "")
  }

  module == "bluetooth" && /<devicePort .*type="AUDIO_DEVICE_OUT_BLUETOOTH_A2DP/ {
    # 软件编码 HAL 接收 PCM，移除旧厂商路径的 LHDC 直通声明。
    sub(/ encodedFormats="[^"]*"/, "")
    ports++
  }
  module == "bluetooth" && /<route .*sink="BT A2DP / { routes++ }
  { print }
  END { if (modules != 1 || ports != 3 || routes != 3 || discard != "") exit 1 }
' "$1" > "$2"
