#!/usr/bin/env bash
# 把板子恢复成「小智固件 + 狗头表情 + 原来的 Wi-Fi 和绑定」。
# 用在用 Arduino 程序（src/ 下）换下小智之后，想换回小智的时候。
#
# 用法: tools/restore-xiaozhi.sh [COM口]
# 例:   tools/restore-xiaozhi.sh COM3
#
# 做了什么：
#   1) 写回官方合并镜像（固件 + 分区表，地址 0x0）
#   2) 写回狗头表情资源（assets 分区 0x800000）
#   3) 写回换程序前备份的 nvs（Wi-Fi、绑定、音量等，0x9000）和 otadata（0xd000）
set -euo pipefail

PORT="${1:-COM3}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
FW="$ROOT/firmware-backup/xiaozhi-v2.6.0"
PY="${PY:-/c/Users/Administrator/.workbuddy/binaries/python/versions/3.13.12/python.exe}"
MERGED="$FW/merged-binary.bin"
DOG="$FW/assets-dog-320.bin"
LOW="$FW/low-0x0-0x20000-before-arduino-20261206.bin"

for f in "$MERGED" "$DOG" "$LOW"; do
  [ -f "$f" ] || { echo "缺少文件: $f"; exit 1; }
done

echo "== 1/3 从备份里切出 nvs 和 otadata =="
TMP="$(mktemp -d)"
TMP_WIN="$(cygpath -m "$TMP")"
"$PY" -c "import sys; d=open(sys.argv[1],'rb').read(); open(sys.argv[2],'wb').write(d[0x9000:0xd000]); open(sys.argv[3],'wb').write(d[0xd000:0xf000])" \
  "$(cygpath -m "$LOW")" "$TMP_WIN/nvs.bin" "$TMP_WIN/otadata.bin"
ls -la "$TMP"

echo "== 2/3 写入小智固件（整段 0x0 起，约 11MB）=="
"$PY" -m esptool --port "$PORT" -b 460800 write-flash 0x0 "$(cygpath -m "$MERGED")"

echo "== 3/3 写入狗头表情 + 原 Wi-Fi/绑定数据 =="
"$PY" -m esptool --port "$PORT" -b 460800 write-flash \
  0x800000 "$(cygpath -m "$DOG")" \
  0x9000 "$TMP_WIN/nvs.bin" \
  0xd000 "$TMP_WIN/otadata.bin"

rm -f "$TMP/nvs.bin" "$TMP/otadata.bin" && rmdir "$TMP"
echo "== 完成。板子已重启，应直接连上原来的 Wi-Fi 并保持绑定 =="
