#!/vendor/bin/sh
set -eu

rootfs=/data/vendor/rootfs
version=$(getprop ro.vendor.mslg.rootfs.version)
case "$version" in
    rootfs-[0-9][0-9].[0-9][0-9].[0-9][0-9].tgz) ;;
    *) echo "MSLg: 无法识别 rootfs 版本 $version" >&2; exit 1 ;;
esac

archive=/odm/etc/assets/$version
test -s "$archive"
test -s /odm/etc/assets/mslgusrimg
setprop vendor.mslgrootfs.isready 0
installed=$(cat "$rootfs/version.txt" 2>/dev/null || true)
# /bin 指向单独挂载的 /usr，启动准备阶段用基础系统自己提供的文件检查解包。
if [ "$installed" != "$version" ] || [ ! -s "$rootfs/etc/passwd" ] || [ ! -d "$rootfs/usr" ]; then
    # 更新原厂 rootfs 时备份用户的本地及云文档设置。失败后保留旧版本标记供下次重试。
    config=$rootfs/home/xiaomi/.config/Kingsoft
    backup=$(mktemp -d "$rootfs/.wps-settings.XXXXXX")
    restore_settings() {
        for file in Office.conf WPSCloud.conf; do
            if [ -f "$backup/$file" ]; then
                mkdir -p "$config"
                mv -f "$backup/$file" "$config/$file"
            fi
        done
        rmdir "$backup"
    }
    trap restore_settings EXIT
    for file in Office.conf WPSCloud.conf; do
        if [ -f "$config/$file" ]; then
            cp -p "$config/$file" "$backup/$file"
        fi
    done

    tar -xzf "$archive" -C "$rootfs"
    test -s "$rootfs/etc/passwd"
    test -d "$rootfs/usr"
    restore_settings
    trap - EXIT
    printf '%s\n' "$version" > "$rootfs/.version.new"
    mv -f "$rootfs/.version.new" "$rootfs/version.txt"
fi

# 沿用原厂 init 的 loop 挂载及 RDP 启动条件，只有实际运行时就绪才继续。
setprop vendor.mslgrootfs.version "$version"
setprop persist.vendor.unzip.mslgrootfs disable
setprop vendor.mslgrootfs.isready 1
setprop vendor.setup.mslgrootfs 1
