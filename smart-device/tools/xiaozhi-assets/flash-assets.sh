#!/usr/bin/env bash
# 只重写小智固件的 assets 分区（表情 / 字体 / 唤醒词资源包）。
# 不碰固件、Wi-Fi 和绑定信息，板子重启后直接生效。
#
# 用法: tools/xiaozhi-assets/flash-assets.sh <assets.bin> [COM口]
# 例:   tools/xiaozhi-assets/flash-assets.sh firmware-backup/xiaozhi-v2.6.0/assets-dog-320.bin COM3
#
# 步骤: 读分区表确认 assets 位置 -> 把板上现有 assets 分区备份到 firmware-backup -> 写入新包
set -euo pipefail

ASSETS="${1:?用法: $0 <assets.bin> [COM口]}"
PORT="${2:-COM3}"
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
TOOLS="$ROOT/tools/xiaozhi-assets"
BACKUP_DIR="$ROOT/firmware-backup/xiaozhi-v2.6.0"
PY="${PY:-/c/Users/Administrator/.workbuddy/binaries/python/versions/3.13.12/python.exe}"
STAMP="$(date +%Y%m%d-%H%M%S)"

[ -f "$ASSETS" ] || { echo "找不到文件: $ASSETS"; exit 1; }
mkdir -p "$BACKUP_DIR"
ASSETS_WIN="$(cygpath -m "$(cd "$(dirname "$ASSETS")" && pwd)/$(basename "$ASSETS")")"

esptool() { "$PY" -m esptool --port "$PORT" -b 460800 "$@"; }

echo "== 1/4 读取分区表，确认 assets 分区位置 =="
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
esptool read-flash 0x8000 0x1000 "$(cygpath -m "$TMP")/parttable.bin" >/dev/null
PART_INFO="$("$PY" "$(cygpath -m "$TOOLS")/find_assets_partition.py" "$(cygpath -m "$TMP")/parttable.bin")"
PART_OFF="${PART_INFO%% *}"
PART_SIZE="${PART_INFO##* }"
echo "assets 分区: 偏移 $PART_OFF, 大小 $PART_SIZE 字节"
FILE_SIZE="$(stat -c %s "$ASSETS")"
if [ "$FILE_SIZE" -gt "$PART_SIZE" ]; then
  echo "新资源包 $FILE_SIZE 字节，超过分区大小 $PART_SIZE，停止"; exit 1
fi

echo "== 2/4 读取板上现有资源包头，计算实际占用长度 =="
esptool read-flash "$PART_OFF" 0x1000 "$(cygpath -m "$TMP")/head.bin" >/dev/null
USED="$("$PY" -c "import struct,sys; d=open(sys.argv[1],'rb').read(); n=struct.unpack_from('<I',d,8)[0]; print(((n+12+4095)//4096)*4096)" "$(cygpath -m "$TMP")/head.bin")"
echo "板上现有资源占用 $USED 字节"

echo "== 3/4 备份板上现有资源到 firmware-backup =="
BACKUP="$BACKUP_DIR/assets-onboard-backup-$STAMP.bin"
esptool read-flash "$PART_OFF" "$USED" "$(cygpath -m "$BACKUP")" >/dev/null
"$PY" "$(cygpath -m "$TOOLS")/inspect_assets.py" "$(cygpath -m "$BACKUP")" 0 "$USED" | head -n 2
echo "备份完成: $BACKUP"
echo "如需还原: python -m esptool --port $PORT -b 460800 write-flash $PART_OFF $BACKUP"

echo "== 4/4 写入新资源包（只写 assets 分区）=="
esptool write-flash "$PART_OFF" "$ASSETS_WIN"

echo "== 完成。板子已自动重启，Wi-Fi 与绑定信息不受影响 =="
