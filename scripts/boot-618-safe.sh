#!/usr/bin/env bash
# 核对设备与原机备份后，写入 A 槽的 boot、vendor_boot 和 dtbo。
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "$0")/.." && pwd)"
PANEL="${ELISH_PANEL:-csot}"

resolve_fastboot_serial() {
  if [[ -n "${ANDROID_SERIAL:-}" ]]; then
    echo "${ANDROID_SERIAL}"
    return 0
  fi
  local fb_devs
  fb_devs="$(fastboot devices | awk 'NF>=2 {print $1}')"
  local count
  count="$(printf '%s\n' "${fb_devs}" | sed '/^$/d' | wc -l | tr -d ' ')"
  if [[ "${count}" -eq 1 ]]; then
    printf '%s\n' "${fb_devs}" | head -n 1
    return 0
  fi
  echo "错误: 检测到 ${count} 台 Fastboot 设备，请通过 ANDROID_SERIAL=<序列号> 显式指定目标平板。" >&2
  exit 1
}

SERIAL="$(resolve_fastboot_serial)"
BACKUP_DIR="${ROOT_DIR}/backups/${SERIAL}"

BOOT_IMG="${ROOT_DIR}/dist/boot-6.18.32-elish.img"
VBOOT_IMG="${ROOT_DIR}/dist/vendor_boot-6.18.32-elish-${PANEL}-drm.img"
DTBO_IMG="${ROOT_DIR}/dist/dtbo-6.18.32-elish.img"

for bf in boot_a.img vendor_boot_a.img dtbo_a.img; do
  if [ ! -s "${BACKUP_DIR}/${bf}" ]; then
    echo "错误: 缺少原机安全备份 ${BACKUP_DIR}/${bf}，请先运行 ./scripts/backup-device.sh！" >&2
    exit 1
  fi
done

for img in "${BOOT_IMG}" "${VBOOT_IMG}" "${DTBO_IMG}"; do
  if [ ! -s "${img}" ]; then
    echo "错误: 缺少目标镜像 ${img}" >&2
    exit 1
  fi
done

python3 "${ROOT_DIR}/scripts/pack-bootimg.py" verify --boot "${BOOT_IMG}" --vendor-boot "${VBOOT_IMG}"

echo "==> [1/4] 复位设备 ${SERIAL} 活动槽位 a 重试计数..."
fastboot -s "${SERIAL}" set_active a

echo "==> [2/4] 刷入匹配的 6.18.32 vendor_boot_a (${PANEL}) 与 dtbo_a..."
fastboot -s "${SERIAL}" flash vendor_boot_a "${VBOOT_IMG}"
fastboot -s "${SERIAL}" flash dtbo_a "${DTBO_IMG}"

echo "==> [3/4] 刷入匹配的 6.18.32 boot_a..."
fastboot -s "${SERIAL}" flash boot_a "${BOOT_IMG}"

echo "==> [4/4] 重启进入 Linux 6.18.32..."
fastboot -s "${SERIAL}" reboot
