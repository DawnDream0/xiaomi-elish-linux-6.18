#pragma once

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <linux/dma-buf.h>
#include <linux/dma-heap.h>
#include <math.h>
#include <poll.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/system_properties.h>
#include <time.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <android/log.h>
#include <xf86drm.h>
#include <xf86drmMode.h>

#include <aidl/android/hardware/graphics/composer3/BnComposer.h>
#include <aidl/android/hardware/graphics/composer3/BnComposerClient.h>
#include <aidl/android/hardware/graphics/composer3/IComposerCallback.h>

#include "graphics/elish618_gralloc.h"

#define LOG_TAG "elish618_composer3"
#define ALOGI(...) __android_log_print(ANDROID_LOG_INFO,  LOG_TAG, __VA_ARGS__)
#define ALOGW(...) __android_log_print(ANDROID_LOG_WARN,  LOG_TAG, __VA_ARGS__)
#define ALOGE(...) __android_log_print(ANDROID_LOG_ERROR, LOG_TAG, __VA_ARGS__)

namespace comp3 = aidl::android::hardware::graphics::composer3;
namespace gcomm = aidl::android::hardware::graphics::common;
namespace acomm = aidl::android::hardware::common;

static constexpr int64_t kPrimaryDisplayId = 0;
static constexpr int32_t kDefaultConfigId  = 0;

inline int64_t monotonic_ns() {
    struct timespec ts {};
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

inline bool write_sysfs_str(const char* path, const char* val) {
    int fd = open(path, O_WRONLY | O_CLOEXEC);
    if (fd < 0) return false;
    const size_t len = strlen(val);
    const bool written = write(fd, val, len) == (ssize_t)len;
    close(fd);
    return written;
}

inline bool wait_fence_fd_ms(int fd, int timeout_ms) {
    if (fd < 0) return true;
    const int64_t deadline = monotonic_ns() + (int64_t)timeout_ms * 1000000LL;
    struct pollfd pfd { fd, POLLIN, 0 };
    int remaining_ms = timeout_ms;
    for (;;) {
        int r = poll(&pfd, 1, remaining_ms);
        if (r >= 0 || errno != EINTR) {
            return r > 0 && (pfd.revents & POLLIN) && !(pfd.revents & POLLERR);
        }
        const int64_t remaining_ns = deadline - monotonic_ns();
        if (remaining_ns <= 0) return false;
        remaining_ms = (int)((remaining_ns + 999999LL) / 1000000LL);
    }
}

/**
 * 通过 Linux input_core 原生 inhibited 属性静默屏蔽/恢复电容触控与手写笔上报。
 */
struct DrmFb {
    uint32_t fb_id = 0;
    uint32_t gem_handle = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t stride_bytes = 0;
    uint32_t fourcc = 0;
    int      dmabuf_fd = -1;
};

class DrmDisplay {
public:
    int fd = -1;
    uint32_t conn_id = 0;
    uint32_t crtc_id = 0;
    int crtc_idx = 0;
    uint32_t plane_id = 0;
    uint32_t mode_blob_id = 0;
    drmModeModeInfo mode {};

    uint32_t prop_conn_crtc_id = 0;
    uint32_t prop_crtc_active = 0;
    uint32_t prop_crtc_mode_id = 0;
    uint32_t prop_crtc_out_fence = 0;
    uint32_t prop_plane_fb_id = 0;
    uint32_t prop_plane_in_fence = 0;
    uint32_t prop_plane_crtc_id = 0;
    uint32_t prop_plane_src_x = 0;
    uint32_t prop_plane_src_y = 0;
    uint32_t prop_plane_src_w = 0;
    uint32_t prop_plane_src_h = 0;
    uint32_t prop_plane_crtc_x = 0;
    uint32_t prop_plane_crtc_y = 0;
    uint32_t prop_plane_crtc_w = 0;
    uint32_t prop_plane_crtc_h = 0;

    int32_t width = 1600;
    int32_t height = 2560;
    int32_t vsync_period_ns = 8333333;
    int32_t dpi_x = 276000;
    int32_t dpi_y = 276000;

    std::atomic<bool> modeset_done { false };
    std::atomic<bool> powered_on { true };
    bool boot_splash_active_ = false;
    uint32_t boot_black_skipped_ = 0;

    int last_brightness_ = 1350;
    std::mutex drm_mtx;

    std::vector<DrmFb> slots;
    std::vector<DrmFb> retired_fbs;
    uint32_t active_fb_id = 0;
    int prev_out_fence = -1;
    uint64_t frame_count = 0;

    uint32_t find_prop(uint32_t obj_id, uint32_t obj_type, const char* name);
    bool init();
    void present_boot_splash_unlocked();
    void destroy_fb_unlocked(DrmFb& fb);
    void flush_retired_unlocked();

    bool import_slot_unlocked(int32_t slot, const acomm::NativeHandle& nh);
    int present_slot_unlocked(int32_t slot, int acquire_fence);
    bool set_power(bool on);
    void apply_brightness_unlocked();
    void set_brightness(float b);
};

extern DrmDisplay g_drm;
