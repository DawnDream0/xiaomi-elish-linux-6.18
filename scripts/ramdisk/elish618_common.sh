#!/system/bin/sh
# early-init 和文件系统挂载后都要应用这组属性。阶段独有的设置留在调用方。
elish_prop() {
  /debug_ramdisk/resetprop "$@" 2>/dev/null || true
}

elish_prop debug.stagefright.c2inputsurface -1
elish_prop ro.hardware.egl angle
elish_prop persist.graphics.egl angle
elish_prop ro.hardware.vulkan adreno
elish_prop debug.angle.feature_overrides_disabled supportsSwapchainMaintenance1
elish_prop debug.angle.feature_overrides_enabled forceInitShaderVariables
elish_prop debug.sf.nobootanimation 0
elish_prop persist.sys.boot_audio.enabled 0
elish_prop persist.sys.bootanim.play_sound 0
elish_prop ro.config.PlayBootsound 0
elish_prop ro.sf.support_privacy_shield false
elish_prop ro.boot.verifiedbootstate green
elish_prop ro.boot.flash.locked 1
elish_prop ro.boot.vbmeta.device_state locked
elish_prop ro.secureboot.lockstate locked
elish_prop ro.boot.veritymode enforcing
elish_prop debug.renderengine.backend skiavkthreaded
elish_prop ro.hwui.use_vulkan true
elish_prop vendor.gralloc.disable_ubwc 1
elish_prop ro.surface_flinger.has_HDR_display false
elish_prop ro.surface_flinger.protected_contents false
elish_prop ro.surface_flinger.use_color_management false
elish_prop ro.surface_flinger.use_content_detection_for_refresh_rate false
elish_prop ro.surface_flinger.enable_frame_rate_override false
elish_prop ro.surface_flinger.set_touch_timer_ms 0
elish_prop ro.surface_flinger.set_idle_timer_ms 0
elish_prop vendor.display.enable_optimize_refresh 0
elish_prop persist.sys.smartpower.limit.normal.max.refresh.rate.enable false
elish_prop debug.sf.enable_advanced_sf_phase_offset 0
elish_prop debug.sf.enable_gl_backpressure 0
elish_prop debug.sf.disable_backpressure 1

# 120 Hz 下每帧 8.33 ms，SurfaceFlinger 和应用使用各自的时间预算。
elish_prop --delete debug.sf.high_fps_early_gl_phase_offset_ns
elish_prop --delete debug.sf.high_fps_early_phase_offset_ns
elish_prop --delete debug.sf.high_fps_late_app_phase_offset_ns
elish_prop --delete debug.sf.high_fps_late_sf_phase_offset_ns
elish_prop debug.sf.use_phase_offsets_as_durations 1
elish_prop debug.sf.late.sf.duration 6000000
elish_prop debug.sf.early.sf.duration 6000000
elish_prop debug.sf.earlyGl.sf.duration 6000000
elish_prop debug.sf.late.app.duration 8000000
elish_prop debug.sf.early.app.duration 8000000
elish_prop debug.sf.earlyGl.app.duration 8000000
elish_prop ro.vendor.display.default_fps 120
elish_prop ro.vendor.dfps.enable false
elish_prop ro.vendor.smart_dfps.enable false
elish_prop persist.vendor.dfps.level 120
elish_prop ro.surface_flinger.supports_background_blur 1
elish_prop debug.renderengine.blur_algorithm kawase2
elish_prop persist.sys.background_blur_supported true
elish_prop persist.sys.background_blur_status_default true
elish_prop persist.sys.background_blur_setting 1
elish_prop persist.sys.background_SFAnimation_refreshRate 120
elish_prop persist.sys.sf.hwblur.enable false
elish_prop persist.sys.background_qcom_blur false
elish_prop persist.sys.bionic_material_supported true
elish_prop persist.sys.add_blurnoise_supported false
elish_prop persist.sys.sf.dynamic.log 0
elish_prop persist.debug.dfx_blur_log false
elish_prop persist.wm.debug.sc.tx.log_match_call __elish_off__
elish_prop persist.wm.debug.sc.tx.log_match_name __elish_off__
elish_prop persist.sys.wm.debug.sc.tx.dog_fooding false

# 桌面模糊、动画和渲染缓存。
elish_prop --delete debug.sysui.screenshot_blur
elish_prop ro.miui.support_prune false
elish_prop ro.display.mimotion true
elish_prop persist.sys.computility.version 2025
elish_prop persist.sys.computility.cpulevel 6
elish_prop persist.sys.computility.gpulevel 6
elish_prop persist.sys.computilityV2.version 2026
elish_prop persist.sys.computilityV2.cpulevel 4
elish_prop persist.sys.computilityV2.gpulevel 4
elish_prop persist.sys.computilityV2.devicelevel 4
elish_prop persist.sys.trim_rendernode.enable false
elish_prop persist.sys.trim_rendernode_check.enable false
elish_prop ro.hwui.texture_cache_flushrate 0.0
elish_prop ro.hwui.texture_cache_size 144
elish_prop ro.hwui.layer_cache_size 96
elish_prop persist.miui.home_sf_anim true
elish_prop ro.launcher.blur.appLaunch 0
elish_prop ro.vendor.qspm.enable false
elish_prop persist.sys.perfdebug.monitor.enable 0
elish_prop persist.sys.miui_scout_enable false
elish_prop persist.sys.stability.scout.enable false
elish_prop persist.sys.stability.litescout.enable false
elish_prop persist.sys.stability.scout.check_frozen false
elish_prop persist.sys.sysrqOnAnr_D_state false

# 文件系统挂载阶段可能刚刚加载 ashmem，按当前节点选择实现。
elish_memory_props() {
  if [ -e /dev/ashmem ]; then
    elish_prop sys.use_memfd false
    elish_prop persist.sys.use_memfd false
  else
    elish_prop sys.use_memfd 1
    elish_prop persist.sys.use_memfd true
  fi
}
