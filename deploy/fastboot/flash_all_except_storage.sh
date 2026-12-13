#!/usr/bin/env bash
# 小米平板 5 Pro (elish) HyperOS 4 (OS4.0.6.0) + Linux 6.18.32 线刷脚本（保留用户数据）
# 使用 Bash 从命令行运行：
#   ./flash_all_except_storage.sh -s <serial> [--panel csot|boe] [--no-magisk]
set -euo pipefail

BASE_DIR="$(cd "$(dirname "$0")" && pwd)"
IMG_DIR="${BASE_DIR}/images"

PANEL_TYPE="${ELISH_PANEL:-}"
NO_MAGISK="${ELISH_NO_MAGISK:-0}"
FB_ARGS=()

while [ $# -gt 0 ]; do
  case "$1" in
    --panel)
      PANEL_TYPE="$2"
      shift 2
      ;;
    --panel=*)
      PANEL_TYPE="${1#*=}"
      shift
      ;;
    --no-magisk)
      NO_MAGISK="1"
      shift
      ;;
    *)
      FB_ARGS+=("$1")
      shift
      ;;
  esac
done

# 宿主机存在多台 Fastboot 设备时必须显式指定 -s <serial> 或 ANDROID_SERIAL
HAS_SERIAL_ARG=0
for ((i = 0; i < ${#FB_ARGS[@]}; i++)); do
  if [ "${FB_ARGS[$i]}" = "-s" ] || [[ "${FB_ARGS[$i]}" == -s* ]]; then
    HAS_SERIAL_ARG=1
    break
  fi
done

if [ "${HAS_SERIAL_ARG}" -eq 0 ] && [ -z "${ANDROID_SERIAL:-}" ]; then
  FB_DEVS="$(fastboot devices | awk 'NF>=2 {print $1}')"
  DEV_COUNT="$(printf '%s\n' "${FB_DEVS}" | sed '/^$/d' | wc -l | tr -d ' ')"
  if [ "${DEV_COUNT}" -eq 0 ]; then
    echo "Error: No fastboot device detected." >&2
    exit 1
  elif [ "${DEV_COUNT}" -gt 1 ]; then
    echo "Error: Multiple fastboot devices detected (${DEV_COUNT}). Specify -s <serial> or ANDROID_SERIAL." >&2
    exit 1
  fi
fi

# 1. 严格核对机型代号为 elish
PRODUCT_OUT="$(fastboot ${FB_ARGS[@]+"${FB_ARGS[@]}"} getvar product 2>&1 || true)"
if ! printf '%s\n' "${PRODUCT_OUT}" | grep -q '^product: *elish$'; then
  echo "Missmatching image and device (expected product: elish)" >&2
  printf '%s\n' "${PRODUCT_OUT}" >&2
  exit 1
fi

# 2. 按是否启用 Magisk 选择 boot.img / boot_noroot.img；显式选择面板时只使用对应的 vendor_boot_<panel>.img。
if [ "${NO_MAGISK}" = "1" ]; then
  BOOT_IMG="${IMG_DIR}/boot_noroot.img"
else
  BOOT_IMG="${IMG_DIR}/boot.img"
fi
DTBO_IMG="${IMG_DIR}/dtbo.img"
if [ -n "${PANEL_TYPE}" ]; then
  if [ "${PANEL_TYPE}" != "csot" ] && [ "${PANEL_TYPE}" != "boe" ]; then
    echo "Error: Unsupported panel '${PANEL_TYPE}' (expected 'csot' or 'boe')." >&2
    exit 1
  fi
  VBOOT_IMG="${IMG_DIR}/vendor_boot_${PANEL_TYPE}.img"
else
  if [ -s "${IMG_DIR}/vendor_boot.img" ]; then
    VBOOT_IMG="${IMG_DIR}/vendor_boot.img"
  else
    VBOOT_IMG="${IMG_DIR}/vendor_boot_csot.img"
  fi
fi

VBMETA_IMG="${IMG_DIR}/vbmeta.img"
VBMETA_SYS_IMG="${IMG_DIR}/vbmeta_system.img"
SUPER_IMG="${IMG_DIR}/super.img"

for req_file in "${VBMETA_IMG}" "${VBMETA_SYS_IMG}" "${BOOT_IMG}" "${VBOOT_IMG}" "${DTBO_IMG}" "${SUPER_IMG}"; do
  if [ ! -s "${req_file}" ]; then
    echo "Error: Required image missing or empty: ${req_file}" >&2
    exit 1
  fi
done

echo "==> Target verified: elish | Linux 6.18.32 (${BOOT_IMG##*/}, ${VBOOT_IMG##*/}, ${DTBO_IMG##*/})"

# 3. 刷入关闭校验与 dm-verity 的 vbmeta / vbmeta_system (flags=0x00000003)
fastboot ${FB_ARGS[@]+"${FB_ARGS[@]}"} flash vbmeta_a "${VBMETA_IMG}" || { echo "Flash vbmeta_a error"; exit 1; }
fastboot ${FB_ARGS[@]+"${FB_ARGS[@]}"} flash vbmeta_b "${VBMETA_IMG}" || { echo "Flash vbmeta_b error"; exit 1; }
fastboot ${FB_ARGS[@]+"${FB_ARGS[@]}"} flash vbmeta_system_a "${VBMETA_SYS_IMG}" || { echo "Flash vbmeta_system_a error"; exit 1; }
fastboot ${FB_ARGS[@]+"${FB_ARGS[@]}"} flash vbmeta_system_b "${VBMETA_SYS_IMG}" || { echo "Flash vbmeta_system_b error"; exit 1; }

# 4. 刷入 Linux 6.18.32 内核启动链 (dtbo_a -> vendor_boot_a -> boot_a)
fastboot ${FB_ARGS[@]+"${FB_ARGS[@]}"} flash dtbo_a "${DTBO_IMG}" || { echo "Flash dtbo_a error"; exit 1; }
fastboot ${FB_ARGS[@]+"${FB_ARGS[@]}"} flash vendor_boot_a "${VBOOT_IMG}" || { echo "Flash vendor_boot_a error"; exit 1; }
fastboot ${FB_ARGS[@]+"${FB_ARGS[@]}"} flash boot_a "${BOOT_IMG}" || { echo "Flash boot_a error"; exit 1; }

# 5. 刷入动态分区容器 super
fastboot ${FB_ARGS[@]+"${FB_ARGS[@]}"} flash super "${SUPER_IMG}" || { echo "Flash super error"; exit 1; }

# 6. 激活 A 槽并复位启动重试计数
fastboot ${FB_ARGS[@]+"${FB_ARGS[@]}"} set_active a || fastboot ${FB_ARGS[@]+"${FB_ARGS[@]}"} --set-active=a || { echo "Set active slot a error"; exit 1; }

if [ "${ELISH_SKIP_REBOOT:-0}" != "1" ]; then
  fastboot ${FB_ARGS[@]+"${FB_ARGS[@]}"} continue || fastboot ${FB_ARGS[@]+"${FB_ARGS[@]}"} reboot || { echo "Reboot error"; exit 1; }
fi
