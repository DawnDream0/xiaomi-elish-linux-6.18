#!/usr/bin/env bash
# 小米平板 5 Pro (elish) HyperOS 4 (OS4.0.6.0) + Linux 6.18.32 线刷脚本（清除用户数据）
# 使用 Bash 从命令行运行：
#   ./flash_all.sh -s <serial> [--panel csot|boe] [--no-magisk]
set -euo pipefail

BASE_DIR="$(cd "$(dirname "$0")" && pwd)"
FB_PASS_ARGS=()
FB_ONLY_ARGS=()

while [ $# -gt 0 ]; do
  case "$1" in
    --panel)
      FB_PASS_ARGS+=("$1" "$2")
      shift 2
      ;;
    --panel=*)
      FB_PASS_ARGS+=("$1")
      shift
      ;;
    --no-magisk)
      FB_PASS_ARGS+=("$1")
      shift
      ;;
    *)
      FB_PASS_ARGS+=("$1")
      FB_ONLY_ARGS+=("$1")
      shift
      ;;
  esac
done

ELISH_SKIP_REBOOT=1 "${BASE_DIR}/flash_all_except_storage.sh" ${FB_PASS_ARGS[@]+"${FB_PASS_ARGS[@]}"}

# 先处理 userdata，再写入 metadata。缺少 userdata 镜像时由设备在 early-fs 初始化 F2FS。
if [ -s "${BASE_DIR}/images/userdata.img" ]; then
  fastboot ${FB_ONLY_ARGS[@]+"${FB_ONLY_ARGS[@]}"} flash userdata "${BASE_DIR}/images/userdata.img" || { echo "Flash userdata error"; exit 1; }
else
  fastboot ${FB_ONLY_ARGS[@]+"${FB_ONLY_ARGS[@]}"} erase userdata || { echo "Erase userdata error"; exit 1; }
fi

if [ -s "${BASE_DIR}/images/metadata.img" ]; then
  fastboot ${FB_ONLY_ARGS[@]+"${FB_ONLY_ARGS[@]}"} flash metadata "${BASE_DIR}/images/metadata.img" || { echo "Flash metadata error"; exit 1; }
else
  fastboot ${FB_ONLY_ARGS[@]+"${FB_ONLY_ARGS[@]}"} erase metadata || { echo "Erase metadata error"; exit 1; }
fi

fastboot ${FB_ONLY_ARGS[@]+"${FB_ONLY_ARGS[@]}"} set_active a || fastboot ${FB_ONLY_ARGS[@]+"${FB_ONLY_ARGS[@]}"} --set-active=a || { echo "Set active slot a error"; exit 1; }
fastboot ${FB_ONLY_ARGS[@]+"${FB_ONLY_ARGS[@]}"} continue || fastboot ${FB_ONLY_ARGS[@]+"${FB_ONLY_ARGS[@]}"} reboot || { echo "Reboot error"; exit 1; }
