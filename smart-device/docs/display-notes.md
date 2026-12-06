# 屏幕显示要点

适用：ESP32-S3-Touch-AMOLED-2.16（CO5300 驱动，QSPI 接口，480×480，大圆角外形）+ GFX Library for Arduino 1.6.4。

## 先分清：真花屏 还是 示例本来就乱

- 官方 `01_HelloWorld` 在 5 秒后会**故意**满屏画随机位置、随机颜色、随机大小的文字。官方文档把这一点列为"正常运行现象"。
  它看起来像花屏，但串口会持续输出 `loop`，没有报错 —— 这不是故障。
- 真花屏的判断方法：烧一张**静止、规整**的测试图（色带 + 文字 + 网格 + 圆形），看是否干净。
- 判断程序是否在跑，以串口为准（见 `arduino-setup.md` 里的 `CDCOnBoot` 说明）。

## 这块屏的绘制限制（微雪官方教程 + Arduino_GFX issue #780）

CO5300 的刷新窗口要求**起点和宽高都是偶数**，驱动不会自动取整。后果：

- 直接画单像素、1 像素粗的线、小字 → 容易缺笔画、错位、不显示。
- 圆、斜线、带透明的位图直接画 → 边缘可能被填平。

**可靠做法：先在整屏画布（`Arduino_Canvas`）里画好，再 `flush()` 整块送上屏。**

```cpp
Arduino_Canvas *canvas = new Arduino_Canvas(480, 480, gfx);
canvas->begin();          // 只调用这一次！内部已经初始化了屏幕总线
bus->writeC8D8(0x36, 0xA0);
canvas->fillScreen(RGB565_BLACK);
// ... 在 canvas 上画 ...
canvas->flush();
```

踩过的坑：

- `gfx->begin()` 和 `canvas->begin()` **不能都调用**。第二次会报 `SPI bus already initialized` 并崩溃重启。
- 整屏画布约 450KB，需要 PSRAM（开发板选项 `PSRAM=opi`，本板 8MB，够用）。
- 整屏 flush 一次约 50~60 毫秒。

## 怎么在屏幕上放一张图片

1. 把图片放进程序目录的 `images/` 文件夹，例如 `src/02_DogAvatar/images/dog_avatar.png`。
2. 烧写脚本会自动调用 `tools/png-to-rgb565.py`，生成 `img_<名字>.c` / `img_<名字>.h`（已加入 `.gitignore`，不进版本库）。
3. 程序里 `#include "img_<名字>.h"`，然后：

```cpp
canvas->draw16bitRGBBitmap(0, 0, const_cast<uint16_t *>(<名字>_rgb565), <名字>_RGB565_W, <名字>_RGB565_H);
canvas->flush();
```

参数：

- 四角是大圆角，主角会被切到时，烧写前加 `IMG_OPTS="--margin 12"`（四周留白 12%，底色自动取图片左上角颜色）。
- 例：`IMG_OPTS="--margin 12" bash tools/build-and-flash.sh 02_DogAvatar COM3`
- 一张 480×480 的图约 450KB，会编进程序里；默认分区给程序的空间是 1.3MB，放 1~2 张没问题，更多要换大分区。

手动转换：`python tools/png-to-rgb565.py 图片.png 输出前缀 数组名 [--size 480] [--margin 12] [--bg auto|RRGGBB]`

## 官方资料

- Arduino 开发（含各示例"正常运行现象"和排查表）：https://docs.waveshare.net/ESP32-S3-Touch-AMOLED-2.16/Arduino/
- AMOLED 显示屏教程（对齐要求、画布用法）：https://docs.waveshare.net/ESP32-Peripheral-Tutorials/Display/AMOLED/
