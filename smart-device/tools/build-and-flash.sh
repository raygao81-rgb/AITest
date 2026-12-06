#!/usr/bin/env bash
# 编译并烧写 smart-device/src 下的 Arduino 程序到 ESP32-S3-Touch-AMOLED-2.16
# 用法: tools/build-and-flash.sh <sketch-dir-name> [COM口]
# 例:   tools/build-and-flash.sh 01_HelloWorld COM3
set -euo pipefail

SKETCH="${1:?用法: $0 <sketch-dir-name> [COM口]}"
PORT="${2:-COM3}"

CLI="/d/Arduino/cli/arduino-cli.exe"
CFG="D:/Arduino/arduino-cli.yaml"
# CDCOnBoot=cdc 必须开启：否则 Serial 被映射到 UART0 排针引脚，USB 口收不到任何输出
# PSRAM=opi：本板为 ESP32-S3R8，叠封 8MB 八线 PSRAM；FlashSize=16M 与板载 16MB Flash 一致
# PartitionScheme：默认 default（应用区 1.25MB）。带 WiFi 的程序放不下时用环境变量换成 huge_app（应用区 3MB）：
#   PARTITION=huge_app bash tools/build-and-flash.sh 04_Launcher COM3
FQBN="esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,MSCOnBoot=default,DFUOnBoot=default,UploadMode=default,CPUFreq=240,FlashMode=qio,FlashSize=16M,PartitionScheme=${PARTITION:-default},DebugLevel=none,PSRAM=opi,LoopCore=1,EventsCore=1,EraseFlash=none,JTAGAdapter=default,ZigbeeMode=default"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SKETCH_PATH="$(cygpath -m "$ROOT/src/$SKETCH")"
BUILD_PATH="D:/Arduino/build/$SKETCH"

mkdir -p "$BUILD_PATH"

# 程序目录下若有 images/*.png，先转换成屏幕用的 img_<名字>.c/.h（转换结果不进版本库）
# 可用环境变量 IMG_OPTS 传转换参数，例如 IMG_OPTS="--margin 12"（四周留白，适配圆角屏）
IMGDIR="$ROOT/src/$SKETCH/images"
if [ -d "$IMGDIR" ] && ls "$IMGDIR"/*.png >/dev/null 2>&1; then
  for png in "$IMGDIR"/*.png; do
    name="$(basename "$png" .png)"
    echo "== 转换图片 $name =="
    # shellcheck disable=SC2086
    python "$ROOT/tools/png-to-rgb565.py" "$png" "$ROOT/src/$SKETCH/img_$name" "${name}_rgb565" ${IMG_OPTS:-}
  done
fi

echo "== 编译 $SKETCH =="
"$CLI" --config-file "$CFG" compile \
  --fqbn "$FQBN" \
  --build-path "$BUILD_PATH" \
  --output-dir "$BUILD_PATH/out" \
  "$SKETCH_PATH"

echo "== 烧写到 $PORT =="
"$CLI" --config-file "$CFG" upload \
  --fqbn "$FQBN" \
  --build-path "$BUILD_PATH" \
  --port "$PORT" \
  "$SKETCH_PATH"

echo "== 完成。烧录产物: $BUILD_PATH/out =="
