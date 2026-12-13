#!/system/bin/sh
# 在装入已签名的 QSEECom 模块后，读取它对原厂清单和 TA 的只读校验结果。
set -e
umask 022
test "$(cat /sys/module/elish_qseecom/parameters/miface_verified)" = Y
manifest=/debug_ramdisk/miface__miface.sha256
root=/dev/elish618_ov/miface-odm
mkdir -p "$root/bin/hw" "$root/lib64/miface" "$root/mitee/ta" "$root/etc/permissions"
while read -r digest path; do
    cp "/debug_ramdisk/miface__${path##*/}" "$root/$path"
done < "$manifest"
# 验证实际挂载的副本，避免校验源文件后又复制未经授权的库。
(cd "$root" && sha256sum -cs "$manifest")
chmod 0755 "$root/bin/hw/mifaced"
cp /debug_ramdisk/miface__android.hardware.biometrics.face.xml "$root/etc/permissions/android.hardware.biometrics.face.xml"
chmod 0644 "$root"/lib64/miface/* "$root"/mitee/ta/* "$root"/etc/permissions/*
chcon -R u:object_r:vendor_file:s0 "$root"
chcon u:object_r:hal_face_default_exec:s0 "$root/bin/hw/mifaced"
mount -t overlay overlay -o ro,lowerdir="$root:/odm" /odm
cp /debug_ramdisk/miface__elish.xml /dev/elish618_ov/miface-elish.xml
chmod 0644 /dev/elish618_ov/miface-elish.xml
chcon u:object_r:system_file:s0 /dev/elish618_ov/miface-elish.xml
mount -o bind /dev/elish618_ov/miface-elish.xml /product/etc/device_features/elish.xml
# 通过检查后才给人脸试验进程的独立 OEM 组授权，保留 root 所有权。
chown 0:2998 /dev/tee0
chmod 0660 /dev/tee0
setprop vendor.elish.miface.files_verified 1
log -t elish-miface "piano face HAL mounted in memory"
