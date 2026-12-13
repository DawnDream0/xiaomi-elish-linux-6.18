#!/vendor/bin/sh
set -eu

# init 可能同时准备基础环境和应用镜像，共用锁以免分配到同一个 loop。
exec 9>/dev/msl/elish-loop.lock
# Android 的 mksh 默认关闭额外描述符，显式把锁的描述符传给 toybox flock。
flock -x 9 9>&9

attach_readonly() {
    image=$1
    test -s "$image" || return 1
    retries=0
    while [ "$retries" -lt 12 ]; do
        # loop-control 可先于 ueventd 创建设备节点，短暂等待并重试。
        if device=$(losetup -f 2>/dev/null); then
            case "$device" in /dev/block/loop[0-9]*) ;; *) return 1 ;; esac
            if [ -b "$device" ] && losetup -r "$device" "$image"; then
                printf '%s\n' "$device"
                return 0
            fi
        fi
        retries=$((retries + 1))
        sleep 0.1
    done
    echo "MSLg: 无法挂载 $image" >&2
    return 1
}

mount_image() {
    mounted_loop=$(attach_readonly "$1") || return 1
    if ! mount -t erofs -o ro "$mounted_loop" "$2"; then
        losetup -d "$mounted_loop"
        return 1
    fi
    printf '%s\n' "$mounted_loop"
}

qt_launcher_relpath() {
    case "$1" in
        zwcad2025) printf '%s\n' "ZWCADRUN.sh" ;;
        apps) printf '%s\n' "net.cnki.cajviewer/files/bin/start.sh" ;;
        *) return 1 ;;
    esac
}

# 中望 CAD 与 CAJViewer 基于 Qt5 xcb 运行：
# - ZWCAD 自带 PassThrough，固定 2.5x 可避免冷启动早于 Xft.dpi 写入导致的 1x 竞态；
# - CAJViewer 内部会叠加 Xft.dpi，需使用 QT_AUTO_SCREEN_SCALE_FACTOR=1 并短暂等待 Xft.dpi 就绪。
apply_qt_hidpi_bind() {
    name=$1
    target=$2
    rel=$(qt_launcher_relpath "$name") || return 0
    launcher=$target/$rel
    wrapper=/dev/msl/elish-qt-${name}.sh
    [ -s "$launcher" ] || return 0
    if mountpoint -q "$launcher" 2>/dev/null; then
        return 0
    fi
    IFS= read -r shebang < "$launcher" || return 0
    {
        printf '%s\n' "$shebang"
        if [ "$name" = "zwcad2025" ]; then
            printf '%s\n' 'export QT_AUTO_SCREEN_SCALE_FACTOR=0'
            printf '%s\n' 'export QT_SCALE_FACTOR=2.5'
        else
            printf '%s\n' 'export QT_AUTO_SCREEN_SCALE_FACTOR=1'
            printf '%s\n' 'for _i in 1 2 3 4 5 6 7 8 9 10; do xrdb -query 2>/dev/null | grep -q Xft.dpi && break; sleep 0.2; done'
        fi
        tail -n +2 "$launcher"
    } > "$wrapper"
    chmod 0755 "$wrapper"
    mount -o bind "$wrapper" "$launcher"
}

remove_qt_hidpi_bind() {
    name=$1
    target=$2
    rel=$(qt_launcher_relpath "$name") || return 0
    launcher=$target/$rel
    if mountpoint -q "$launcher" 2>/dev/null; then
        umount "$launcher" || true
    fi
}

rootfs=/data/vendor/rootfs
case "${1:-}" in
    bootup)
        if mountpoint -q "$rootfs/usr"; then
            exit 0
        fi
        mkdir -p "$rootfs/tmp/msl/rdp"
        chmod -R 0755 "$rootfs/tmp/msl"
        for name in kingsoft apps zwcad2025; do
            image=$rootfs/mslg${name}img
            target=$rootfs/opt/$name
            # 应用可能在启动期间完成安装。已有挂载直接复用，损坏的应用镜像跳过。
            if [ -s "$image" ] && ! mountpoint -q "$target"; then
                if loop=$(mount_image "$image" "$target"); then
                    setprop "vendor.mslg.mslg${name}img" "$loop"
                    apply_qt_hidpi_bind "$name" "$target"
                fi
            fi
        done
        loop=$(mount_image /odm/etc/assets/mslgusrimg "$rootfs/usr")
        setprop vendor.mslg.mslgusrimg "$loop"
        ;;
    kingsoft|apps|zwcad2025)
        name=$1
        property=vendor.mslg.mslg${name}img
        target=$rootfs/opt/$name
        previous=$(getprop "$property")
        remove_qt_hidpi_bind "$name" "$target"
        if mountpoint -q "$target"; then
            umount "$target"
        fi
        if [ -n "$previous" ]; then
            # 有些 loop 会在卸载时自动解绑，设备节点仍存在。
            if [ -e "/sys/block/${previous##*/}/loop/backing_file" ]; then
                losetup -d "$previous"
            fi
            setprop "$property" ""
        fi
        loop=$(mount_image "$rootfs/mslg${name}img" "$target")
        apply_qt_hidpi_bind "$name" "$target"
        # 启动器在 90% 等待这个属性清空，此时 Linux 应用文件必须已经可读。
        setprop "$property" "$loop"
        setprop sys.install.optimg null
        setprop sys.mslg.optimg.setup ""
        ;;
    null|'') ;;
    *) echo "MSLg: 不支持的应用镜像 $1" >&2; exit 1 ;;
esac
