// 02_DogAvatar：在屏幕上显示一张卡通头像（根据用户头像生成的卡通狗）。
// 图片放在 images/ 下，编译前由 tools/build-and-flash.sh 自动转换成 img_*.c/.h。
#include <Arduino.h>
#include "Arduino_GFX_Library.h"
#include "pin_config.h"
#include "img_dog_avatar.h"

Arduino_DataBus *bus = new Arduino_ESP32QSPI(
  LCD_CS, LCD_SCLK, LCD_SDIO0, LCD_SDIO1, LCD_SDIO2, LCD_SDIO3);

Arduino_CO5300 *gfx = new Arduino_CO5300(
  bus, LCD_RESET, 0, LCD_WIDTH, LCD_HEIGHT, 0, 0, 0, 0);

// 整屏画布：先在内存里画好，再整块送上屏（CO5300 直接画细小内容会缺笔画、错位）
Arduino_Canvas *canvas = new Arduino_Canvas(LCD_WIDTH, LCD_HEIGHT, gfx);

void setup() {
  Serial.begin(115200);
  delay(500);
  Serial.println();
  Serial.println("== 02_DogAvatar START ==");

  // canvas->begin() 内部会初始化屏幕总线，只需调用这一次
  if (!canvas->begin()) {
    Serial.println("canvas->begin() failed!");
  }
  bus->writeC8D8(0x36, 0xA0);

  canvas->fillScreen(RGB565_BLACK);
  // 该绘图接口的参数不是 const 指针，但库不会修改数据，这里显式去掉 const
  canvas->draw16bitRGBBitmap((LCD_WIDTH - DOG_AVATAR_RGB565_W) / 2,
                             (LCD_HEIGHT - DOG_AVATAR_RGB565_H) / 2,
                             const_cast<uint16_t *>(dog_avatar_rgb565),
                             DOG_AVATAR_RGB565_W, DOG_AVATAR_RGB565_H);

  uint32_t t0 = millis();
  canvas->flush();
  Serial.printf("image %d x %d flushed in %lu ms\n",
                DOG_AVATAR_RGB565_W, DOG_AVATAR_RGB565_H, (unsigned long)(millis() - t0));

  gfx->setBrightness(200);
  Serial.println("== 02_DogAvatar DONE: image is static now ==");
}

void loop() {
  Serial.println("loop");
  delay(1000);
}
