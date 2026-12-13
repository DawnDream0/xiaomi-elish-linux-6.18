#include "drm_display.h"

bool DrmDisplay::import_slot_unlocked(int32_t slot, const acomm::NativeHandle& nh) {
    if (slot < 0 || slot >= 64) return false;
    if ((size_t)slot >= slots.size()) slots.resize((size_t)slot + 1);
    if (nh.fds.empty() || nh.ints.size() < ELISH618_NUM_INTS) {
        ALOGE("invalid clientTarget handle (fds=%zu ints=%zu)", nh.fds.size(), nh.ints.size());
        return false;
    }
    const uint32_t magic = (uint32_t)nh.ints[EH_MAGIC - 1];
    if (magic != ELISH618_HANDLE_MAGIC) {
        ALOGE("unexpected handle magic 0x%x", magic);
        return false;
    }
    uint32_t w = (uint32_t)nh.ints[EH_WIDTH - 1];
    uint32_t h = (uint32_t)nh.ints[EH_HEIGHT - 1];
    uint32_t stride_b = (uint32_t)nh.ints[EH_STRIDE_BYTES - 1];
    uint32_t fourcc = (uint32_t)nh.ints[EH_FOURCC - 1];
    int raw_fd = nh.fds[0].get();
    if (raw_fd < 0) return false;

    int dup_fd = dup(raw_fd);
    if (dup_fd < 0) return false;

    uint32_t gem = 0;
    if (drmPrimeFDToHandle(fd, dup_fd, &gem) != 0) {
        ALOGE("drmPrimeFDToHandle(fd=%d) failed: %s", dup_fd, strerror(errno));
        close(dup_fd);
        return false;
    }

    uint32_t handles[4] = { gem, 0, 0, 0 };
    uint32_t pitches[4] = { stride_b, 0, 0, 0 };
    uint32_t offsets[4] = { 0, 0, 0, 0 };
    uint32_t fb_id = 0;
    if (fourcc == 0 || fourcc == E6_DRM_FORMAT_ABGR8888) {
        fourcc = E6_DRM_FORMAT_XBGR8888;
    }
    int ret = drmModeAddFB2(fd, w, h, fourcc, handles, pitches, offsets, &fb_id, 0);
    if (ret != 0 && fourcc == E6_DRM_FORMAT_XBGR8888) {
        fourcc = E6_DRM_FORMAT_ABGR8888;
        ret = drmModeAddFB2(fd, w, h, fourcc, handles, pitches, offsets, &fb_id, 0);
    }
    if (ret != 0) {
        ALOGE("drmModeAddFB2(%ux%u pitch=%u fourcc=0x%x) failed: %s",
              w, h, stride_b, fourcc, strerror(errno));
        struct drm_gem_close creq { gem, 0 };
        drmIoctl(fd, DRM_IOCTL_GEM_CLOSE, &creq);
        close(dup_fd);
        return false;
    }

    if (slots[slot].fb_id != 0) {
        if (slots[slot].fb_id == active_fb_id) {
            retired_fbs.push_back(slots[slot]);
            slots[slot] = DrmFb {};
        } else {
            destroy_fb_unlocked(slots[slot]);
        }
    }
    slots[slot] = DrmFb { fb_id, gem, w, h, stride_b, fourcc, dup_fd };
    return true;
}

int DrmDisplay::present_slot_unlocked(int32_t slot, int acquire_fence) {
    if (fd < 0 || !powered_on || slot < 0 || (size_t)slot >= slots.size()) {
        return -1;
    }
    const DrmFb& fb = slots[slot];
    if (fb.fb_id == 0) return -1;

    if (boot_splash_active_) {
        char boot_done[PROP_VALUE_MAX] = {};
        __system_property_get("sys.boot_completed", boot_done);
        if (boot_done[0] == '1' || boot_black_skipped_ >= 600) {
            boot_splash_active_ = false;
        } else {
            if (acquire_fence >= 0) {
                // 启动动画首帧可能还在 GPU 上写入，此时不能检查像素或阻塞合成线程数秒。
                if (!wait_fence_fd_ms(acquire_fence, 100)) return -1;
                acquire_fence = -1;
            }
            size_t nz = 0;
            size_t map_sz = (size_t)fb.stride_bytes * fb.height;
            if (fb.dmabuf_fd >= 0 && map_sz >= 4096) {
                struct dma_buf_sync s_start { DMA_BUF_SYNC_START | DMA_BUF_SYNC_READ };
                (void)ioctl(fb.dmabuf_fd, DMA_BUF_IOCTL_SYNC, &s_start);
                void* mp = mmap(nullptr, map_sz, PROT_READ, MAP_SHARED, fb.dmabuf_fd, 0);
                if (mp != MAP_FAILED) {
                    const uint32_t* px = (const uint32_t*)mp;
                    size_t n = map_sz / 4;
                    for (size_t k = n / 8; k < (n * 7) / 8; k += 389) {
                        if (px[k] & 0x00ffffffU) {
                            nz++;
                            break;
                        }
                    }
                    munmap(mp, map_sz);
                }
                struct dma_buf_sync s_end { DMA_BUF_SYNC_END | DMA_BUF_SYNC_READ };
                (void)ioctl(fb.dmabuf_fd, DMA_BUF_IOCTL_SYNC, &s_end);
            }
            if (nz == 0) {
                boot_black_skipped_++;
                return -1;
            }
            ALOGI("first non-black frame arrived after skipping %u black frames", boot_black_skipped_);
            boot_splash_active_ = false;
        }
    }

    int plane_in_fence = -1;
    if (acquire_fence >= 0) {
        // 同步提交时内核会在 ioctl 内等待 GPU，亮屏首帧用有上限的等待。
        if (modeset_done && prop_plane_in_fence != 0) {
            plane_in_fence = acquire_fence;
        } else if (!wait_fence_fd_ms(acquire_fence, 100)) {
            ALOGW("clientTarget acquire fence timed out before presentation");
            return -1;
        }
    }

    // OUT_FENCE_PTR 的内核 ABI 写入 s32，必须使用 32 位有符号 fd。
    auto build_atomic_req = [&](bool allow_modeset, int32_t* out_fence_ptr) -> drmModeAtomicReqPtr {
        drmModeAtomicReqPtr r = drmModeAtomicAlloc();
        if (!r) return nullptr;
        if (allow_modeset) {
            drmModeAtomicAddProperty(r, conn_id, prop_conn_crtc_id, crtc_id);
            drmModeAtomicAddProperty(r, crtc_id, prop_crtc_active, 1);
            drmModeAtomicAddProperty(r, crtc_id, prop_crtc_mode_id, mode_blob_id);
        }
        if (prop_crtc_out_fence && out_fence_ptr) {
            drmModeAtomicAddProperty(r, crtc_id, prop_crtc_out_fence,
                                     (uint64_t)(uintptr_t)out_fence_ptr);
        }
        drmModeAtomicAddProperty(r, plane_id, prop_plane_fb_id, fb.fb_id);
        if (prop_plane_in_fence) {
            drmModeAtomicAddProperty(r, plane_id, prop_plane_in_fence, (uint64_t)(int64_t)plane_in_fence);
        }
        drmModeAtomicAddProperty(r, plane_id, prop_plane_crtc_id, crtc_id);
        drmModeAtomicAddProperty(r, plane_id, prop_plane_src_x, 0);
        drmModeAtomicAddProperty(r, plane_id, prop_plane_src_y, 0);
        drmModeAtomicAddProperty(r, plane_id, prop_plane_src_w, (uint64_t)fb.width << 16);
        drmModeAtomicAddProperty(r, plane_id, prop_plane_src_h, (uint64_t)fb.height << 16);
        drmModeAtomicAddProperty(r, plane_id, prop_plane_crtc_x, 0);
        drmModeAtomicAddProperty(r, plane_id, prop_plane_crtc_y, 0);
        drmModeAtomicAddProperty(r, plane_id, prop_plane_crtc_w, (uint64_t)width);
        drmModeAtomicAddProperty(r, plane_id, prop_plane_crtc_h, (uint64_t)height);
        return r;
    };

    int32_t out_fence = -1;
    int ret = -1;
    int commit_errno = 0;
    const bool need_modeset = !modeset_done.load();
    if (need_modeset) {
        // 唤醒首帧必须完成翻转，后续帧恢复非阻塞提交和 120 Hz 节奏。
        drmModeAtomicReqPtr req = build_atomic_req(need_modeset, &out_fence);
        if (!req) return -1;
        ret = drmModeAtomicCommit(fd, req, need_modeset ? DRM_MODE_ATOMIC_ALLOW_MODESET : 0, nullptr);
        commit_errno = errno;
        drmModeAtomicFree(req);
    } else {
        drmModeAtomicReqPtr req = build_atomic_req(false, &out_fence);
        if (!req) return -1;
        ret = drmModeAtomicCommit(fd, req, DRM_MODE_ATOMIC_NONBLOCK, nullptr);
        commit_errno = errno;
        drmModeAtomicFree(req);
        if (ret != 0 && commit_errno == EBUSY) {
            // 等待上一帧的 VBlank fence（常规 2-4ms 唤醒，冷启着色器编译放宽至 36ms），唤醒后立即非阻塞重试。
            const int64_t deadline = monotonic_ns() + 36000000LL;
            bool waited_fence = false;
            if (prev_out_fence >= 0) {
                waited_fence = wait_fence_fd_ms(prev_out_fence, 36);
                if (waited_fence) {
                    close(prev_out_fence);
                    prev_out_fence = -1;
                }
            }
            bool first_retry = waited_fence;
            while (ret != 0 && commit_errno == EBUSY && (first_retry || monotonic_ns() < deadline)) {
                if (!first_retry) {
                    usleep(200);
                }
                first_retry = false;
                if (out_fence >= 0) close(out_fence);
                out_fence = -1;
                drmModeAtomicReqPtr nreq = build_atomic_req(false, &out_fence);
                if (!nreq) break;
                ret = drmModeAtomicCommit(fd, nreq, DRM_MODE_ATOMIC_NONBLOCK, nullptr);
                commit_errno = errno;
                drmModeAtomicFree(nreq);
            }
        }
        if (ret != 0 && commit_errno == EINVAL) {
            if (out_fence >= 0) close(out_fence);
            out_fence = -1;
            if (!wait_fence_fd_ms(plane_in_fence, 100)) {
                ALOGW("dropping unfinished frame before modeset retry");
                return -1;
            }
            plane_in_fence = -1;
            drmModeAtomicReqPtr sync_req = build_atomic_req(true, &out_fence);
            if (!sync_req) return -1;
            ret = drmModeAtomicCommit(fd, sync_req, DRM_MODE_ATOMIC_ALLOW_MODESET, nullptr);
            commit_errno = errno;
            drmModeAtomicFree(sync_req);
        }
    }

    if (ret != 0) {
        ALOGE("drmModeAtomicCommit(fb=%u) failed: %s", fb.fb_id, strerror(commit_errno));
        if (out_fence >= 0) close(out_fence);
        return -1;
    }
    if (prev_out_fence >= 0) {
        close(prev_out_fence);
        prev_out_fence = -1;
    }
    if (out_fence >= 0) {
        prev_out_fence = dup(out_fence);
    }

    modeset_done = true;
    active_fb_id = fb.fb_id;
    frame_count++;

    // 首帧提交使用同步 modeset，返回时当前用户的画面已经交给扫描引擎。
    if (need_modeset) {
        apply_brightness_unlocked();
        ALOGI("display first frame fb=%u", fb.fb_id);
    }
    if ((frame_count % 2400) == 0) {
        ALOGI("presented frame #%" PRIu64 " (fb=%u %ux%u 120Hz zero-copy)",
              frame_count, fb.fb_id, fb.width, fb.height);
    }
    flush_retired_unlocked();
    return out_fence;
}

static void apply_display_perf_floors(bool active) {
    if (active) {
        write_sysfs_str("/sys/class/devfreq/3d00000.gpu/polling_interval", "10");
        write_sysfs_str("/sys/class/devfreq/3d00000.gpu/min_freq", "670000000");
        write_sysfs_str("/sys/devices/system/cpu/cpufreq/policy0/scaling_min_freq", "1248000");
        write_sysfs_str("/sys/devices/system/cpu/cpufreq/policy4/scaling_min_freq", "1958400");
        write_sysfs_str("/sys/devices/system/cpu/cpufreq/policy7/scaling_min_freq", "2265600");
        write_sysfs_str("/sys/class/devfreq/1d84000.ufshc/min_freq", "300000000");
    } else {
        write_sysfs_str("/sys/class/devfreq/3d00000.gpu/min_freq", "305000000");
        write_sysfs_str("/sys/devices/system/cpu/cpufreq/policy0/scaling_min_freq", "300000");
        write_sysfs_str("/sys/devices/system/cpu/cpufreq/policy4/scaling_min_freq", "710400");
        write_sysfs_str("/sys/devices/system/cpu/cpufreq/policy7/scaling_min_freq", "844800");
        write_sysfs_str("/sys/class/devfreq/1d84000.ufshc/min_freq", "37500000");
    }
}

bool DrmDisplay::set_power(bool on) {
    std::lock_guard<std::mutex> lk(drm_mtx);
    if (on == powered_on.load()) return true;

    // 唤醒只接受新提交的客户帧。第一次 present 同时启用 CRTC 和图层，
    // 不复用息屏前的应用画面，不提交额外的常驻黑帧。
    if (!on && modeset_done.load()) {
        drmModeAtomicReqPtr req = drmModeAtomicAlloc();
        if (!req) return false;
        drmModeAtomicAddProperty(req, plane_id, prop_plane_fb_id, 0);
        drmModeAtomicAddProperty(req, plane_id, prop_plane_crtc_id, 0);
        drmModeAtomicAddProperty(req, conn_id, prop_conn_crtc_id, 0);
        drmModeAtomicAddProperty(req, crtc_id, prop_crtc_active, 0);
        drmModeAtomicAddProperty(req, crtc_id, prop_crtc_mode_id, 0);
        int ret = drmModeAtomicCommit(fd, req, DRM_MODE_ATOMIC_ALLOW_MODESET, nullptr);
        drmModeAtomicFree(req);
        if (ret) {
            ALOGE("display power off: %s", strerror(errno));
            return false;
        }
        // DRM 已依次通知触控、关背光和停流。亮度归零保证下次只在首帧后点亮。
        write_sysfs_str("/sys/class/backlight/ktz8866-backlight/brightness", "0");
        modeset_done.store(false);
        boot_splash_active_ = false;
        active_fb_id = 0;
        if (prev_out_fence >= 0) close(prev_out_fence);
        prev_out_fence = -1;
        flush_retired_unlocked();
    }
    apply_display_perf_floors(on);
    powered_on.store(on);
    return true;
}

void DrmDisplay::apply_brightness_unlocked() {
    char value[16];
    snprintf(value, sizeof(value), "%d", last_brightness_);
    if (!write_sysfs_str("/sys/class/backlight/ktz8866-backlight/brightness", value))
        ALOGE("backlight write: %s", strerror(errno));
}

void DrmDisplay::set_brightness(float b) {
    if (!(b > 0.0f)) return;
    std::lock_guard<std::mutex> lk(drm_mtx);
    b = std::min(b, 1.0f);
    // 保持 KTZ8866 的低亮线性区和正常亮度曲线。
    last_brightness_ = b < 0.015f
        ? std::max(1, (int)lroundf(b * 853.0f / 0.015f))
        : 550 + (int)lroundf(powf(b, 0.38f) * 1497.0f);
    if (powered_on && modeset_done) apply_brightness_unlocked();
}
