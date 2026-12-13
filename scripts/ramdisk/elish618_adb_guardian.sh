#!/system/bin/sh
# 保留显示、供电和无线联网任务，不再启动或重启第二个 ADB 进程。
SF_LOCKED=0
BOOT_TUNED=0
WLAN_WAS_UP=0
WIFI_PS_TICK=0
SCREEN_PERF_STATE="active"

# 息屏后降低常驻轮询频率，亮屏的性能切换由 Composer3 同步完成。
while true; do
  if [ "$SCREEN_PERF_STATE" = idle ]; then
    sleep 4
  else
    sleep 1
  fi
  if [ "$SF_LOCKED" -eq 0 ] && [ "$(getprop init.svc.surfaceflinger 2>/dev/null)" = "running" ]; then
    /system/bin/service call SurfaceFlinger 1035 i32 0 >/dev/null 2>&1 && SF_LOCKED=1 || true
  fi
  if [ "$BOOT_TUNED" -eq 0 ] && [ "$(getprop sys.boot_completed 2>/dev/null)" = "1" ]; then
    BOOT_TUNED=1
    /system/bin/nsenter -t 1 -m -- /system/bin/service call SurfaceFlinger 1035 i32 0 >/dev/null 2>&1 || true
    /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put system peak_refresh_rate 120.0 2>/dev/null || true
    /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put system min_refresh_rate 120.0 2>/dev/null || true
    /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put system user_refresh_rate 120 2>/dev/null || true
    /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put system speed_mode 1 2>/dev/null || true
    /system/bin/nsenter -t 1 -m -- /system/bin/cmd device_config put surface_flinger_native_boot toolkit_set_frame_rate_read_only false 2>/dev/null || true
    /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put system accelerometer_rotation 1 2>/dev/null || true
    /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put secure lock_screen_lock_after_timeout 0 2>/dev/null || true
    /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put system deviceLevelList "v:1,c:3,g:3" 2>/dev/null || true
    # 仅在首次配置时写入默认动画、模糊和亮度设置。
    if [ ! -f /data/system/.elish618_anim_init_v7 ]; then
      /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put system miui_home_animation_rate 1 2>/dev/null || true
      /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put system background_blur_enable 1 2>/dev/null || true
      /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put secure background_blur_enable 1 2>/dev/null || true
      /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put secure material_style 1 2>/dev/null || true
      /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put global enable_back_animation 1 2>/dev/null || true
      /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put global window_animation_scale 1.0 2>/dev/null || true
      /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put global transition_animation_scale 1.0 2>/dev/null || true
      /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put global animator_duration_scale 1.0 2>/dev/null || true
      /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put system screen_brightness_mode 0 2>/dev/null || true
      /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put system screen_brightness 128 2>/dev/null || true
      /system/bin/nsenter -t 1 -m -- /system/bin/cmd display set-brightness 0.5 2>/dev/null || true
      touch /data/system/.elish618_anim_init_v7 2>/dev/null || true
    fi
    if [ ! -f /data/system/.elish618_weather_gl_v1 ]; then
      rm -rf /data/user_de/0/com.miui.weather2/mgl_shader_cache/* /data/user/0/com.miui.weather2/cache/* 2>/dev/null || true
      touch /data/system/.elish618_weather_gl_v1 2>/dev/null || true
    fi
    if [ ! -f /data/system/.elish618_cam_13mp_cache_v1 ]; then
      rm -f /data/data/com.android.camera/shared_prefs/*camera_cache*.xml /data/user_de/0/com.android.camera/shared_prefs/*camera_cache*.xml 2>/dev/null || true
      touch /data/system/.elish618_cam_13mp_cache_v1 2>/dev/null || true
    fi
    # 覆盖原厂 init.rc on property:sys.boot_completed=1 写回的 watermark_scale_factor=1 与低频保底
    echo 0 > /proc/sys/vm/watermark_boost_factor 2>/dev/null || true
    echo 65536 > /proc/sys/vm/min_free_kbytes 2>/dev/null || true
    echo 300 > /proc/sys/vm/watermark_scale_factor 2>/dev/null || true
    apply_perf_floors active
    SCREEN_PERF_STATE="active"
    chmod 0666 /dev/media* /dev/video* /dev/v4l-subdev* /dev/snd/* /sys/class/leds/*/brightness /sys/class/leds/*/max_brightness 2>/dev/null || true
    (
      sleep 5
      echo 0 > /proc/sys/vm/watermark_boost_factor 2>/dev/null || true
      echo 65536 > /proc/sys/vm/min_free_kbytes 2>/dev/null || true
      echo 300 > /proc/sys/vm/watermark_scale_factor 2>/dev/null || true
      if [ "$(cat /sys/class/backlight/ktz8866-backlight/bl_power 2>/dev/null)" = 0 ]; then
        apply_perf_floors active
      fi
      chmod 0666 /dev/media* /dev/video* /dev/v4l-subdev* /dev/snd/* /sys/class/leds/*/brightness /sys/class/leds/*/max_brightness 2>/dev/null || true
    ) &
    if [ ! -f /data/system/.elish618_stayon_clean_v1 ]; then
      /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put global stay_on_while_plugged_in 0 2>/dev/null || true
      /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put secure screensaver_enabled 0 2>/dev/null || true
      /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put secure doze_always_on 0 2>/dev/null || true
      touch /data/system/.elish618_stayon_clean_v1 2>/dev/null || true
    elif [ "$(/system/bin/nsenter -t 1 -m -- /system/bin/cmd settings get global stay_on_while_plugged_in 2>/dev/null)" = "15" ]; then
      /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put global stay_on_while_plugged_in 0 2>/dev/null || true
    fi
    /system/bin/nsenter -t 1 -m -- /system/bin/pm disable-user --user 0 com.goodix.gftest >/dev/null 2>&1 || true
    /system/bin/nsenter -t 1 -m -- /system/bin/pm disable-user --user 0 com.xiaomi.aicr >/dev/null 2>&1 || true
    /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put global wifi_power_save 0 2>/dev/null || true
    # 关闭澎湃云控网络优先级/后台流量丢包限速开关与已连接状态跨信道定位扫频（保留 ble_scan_always_enabled=1 供澎湃妙享发现）
    /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put global cloud_network_priority_enabled off 2>/dev/null || true
    /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put global cloud_mtk_wifi_traffic_priority_mode off 2>/dev/null || true
    /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put global wifi_scan_always_enabled 0 2>/dev/null || true
    /system/bin/nsenter -t 1 -m -- /system/bin/cmd settings put global ble_scan_always_enabled 1 2>/dev/null || true
    echo on > /sys/bus/pci/devices/0000:00:00.0/power/control 2>/dev/null || true
    echo on > /sys/bus/pci/devices/0000:01:00.0/power/control 2>/dev/null || true
    for aspm_f in /sys/bus/pci/devices/0000:01:00.0/link/*aspm*; do
      [ -f "$aspm_f" ] && echo 0 > "$aspm_f" 2>/dev/null || true
    done
    /system/bin/nsenter -t 1 -m -- /system/bin/cmd wifi force-country-code enabled CN 2>/dev/null || true
    echo "reno bbr cubic" > /proc/sys/net/ipv4/tcp_allowed_congestion_control 2>/dev/null || true
    echo cubic > /proc/sys/net/ipv4/tcp_congestion_control 2>/dev/null || true
    tune_wifi_netdev wlan0
    tune_wifi_netdev p2p0
    # 首次设置完成并息屏后再编译，减少与前台应用争用 CPU。
    (
      while true; do
        sleep 15
        setup_done=$(/system/bin/nsenter -t 1 -m -- /system/bin/cmd settings get secure user_setup_complete 2>/dev/null)
        bl_idle=$(cat /sys/class/backlight/ktz8866-backlight/bl_power 2>/dev/null)
        if [ "$setup_done" = "1" ] && [ -n "$bl_idle" ] && [ "$bl_idle" != "0" ]; then
          break
        fi
      done
      # dumpsys 通过管道发送整份包信息，读取端必须消费完输出，不能提前关闭。
      if ! /system/bin/nsenter -t 1 -m -- /system/bin/dumpsys package com.android.systemui | grep -F "status=speed" >/dev/null; then
        for pkg in com.android.systemui miui.systemui.plugin com.miui.home com.android.settings com.xiaomi.account com.miui.cloudservice com.miui.securitycenter com.miui.personalassistant com.xiaomi.mi_connect_service com.xiaomi.mirror com.xiaomi.market; do
          bl_now=$(cat /sys/class/backlight/ktz8866-backlight/bl_power 2>/dev/null)
          [ "$bl_now" = "0" ] && break
          /system/bin/nsenter -t 1 -m -- /system/bin/cmd package compile -m speed -f "$pkg" >/dev/null 2>&1 || true
        done
        logk "completed idle screen-off AOT speed dexopt"
      fi
    ) &
    logk "locked SurfaceFlinger activeConfig=0 (120Hz), initialized fast animation/blur, disabled aicr, and tuned Wi-Fi (tx=off, rps=fe, cc=cubic, ps=off)"
  fi
  # 常驻守护 kswapd 空闲页水位 (防 Mimd/SmartPower 改回 1 触发 1.4s Gralloc 同步回收卡顿) 并随屏幕开关切换 CPU/GPU/UFS 保底频率
  if [ "$BOOT_TUNED" -eq 1 ]; then
    [ "$(cat /proc/sys/vm/watermark_scale_factor 2>/dev/null)" != "300" ] && echo 300 > /proc/sys/vm/watermark_scale_factor 2>/dev/null || true
    [ "$(cat /proc/sys/vm/min_free_kbytes 2>/dev/null)" != "65536" ] && echo 65536 > /proc/sys/vm/min_free_kbytes 2>/dev/null || true
    [ "$(cat /proc/sys/net/ipv4/tcp_congestion_control 2>/dev/null)" != "cubic" ] && echo cubic > /proc/sys/net/ipv4/tcp_congestion_control 2>/dev/null || true
    blp=$(cat /sys/class/backlight/ktz8866-backlight/bl_power 2>/dev/null)
    if [ "$blp" = "0" ] && [ "$SCREEN_PERF_STATE" != "active" ]; then
      apply_perf_floors active
      run_iw dev wlan0 set power_save off || true
      SCREEN_PERF_STATE="active"
    elif [ -n "$blp" ] && [ "$blp" != "0" ] && [ "$SCREEN_PERF_STATE" != "idle" ]; then
      apply_perf_floors idle
      run_iw dev wlan0 set power_save on || true
      SCREEN_PERF_STATE="idle"
    fi
  fi
  # 当 WifiManager 将 wlan0 从 DOWN 拉起到 UP 或动态创建 p2p-p2p0-* 时，自动关闭损坏的 TX 硬件校验和卸载、开启多核 RPS 并抑制亮屏省电
  if [ -f /sys/class/net/wlan0/flags ]; then
    ensure_p2p0
    for rq0 in /sys/class/net/wlan*/queues/rx-0/rps_cpus /sys/class/net/p2p*/queues/rx-0/rps_cpus; do
      if [ -f "$rq0" ] && [ "$(cat "$rq0" 2>/dev/null)" != "fe" ]; then
        ifn=${rq0#/sys/class/net/}
        ifn=${ifn%%/queues/*}
        tune_wifi_netdev "$ifn"
      fi
    done
    wflags=$(cat /sys/class/net/wlan0/flags 2>/dev/null)
    case "$wflags" in
      *[13579bBdDfF])
        if [ "$WLAN_WAS_UP" -eq 0 ]; then
          WLAN_WAS_UP=1
          WIFI_PS_TICK=0
          tune_wifi_netdev wlan0
          /vendor/bin/hw/wpa_cli -p /data/vendor/wifi/wpa/sockets -i wlan0 set country CN >/dev/null 2>&1 || /system/bin/wpa_cli -p /data/vendor/wifi/wpa/sockets -i wlan0 set country CN >/dev/null 2>&1 || true
        elif [ "$SCREEN_PERF_STATE" = "active" ]; then
          WIFI_PS_TICK=$((WIFI_PS_TICK + 1))
          if [ "$WIFI_PS_TICK" -ge 15 ]; then
            WIFI_PS_TICK=0
            run_iw dev wlan0 set power_save off || true
          fi
        fi
        ;;
      *)
        WLAN_WAS_UP=0
        ;;
    esac
  fi
done
