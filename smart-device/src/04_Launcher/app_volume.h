// 音量应用：屏幕显示当前音量（大数字 + 滑条），点「−」「+」每次加减 10，点或拖动滑条直接定位。
// 每次调整后播放一声提示音（音高随音量升高）。音量存在 ES8311 编解码器里（0~100），断电记住。
// 逻辑与最早的独立程序 03_VolumeControl 相同，这里改成主界面里的一个应用。
#pragma once
#include "app.h"
#include "es8311.h"

class VolumeApp : public App {
 public:
  const char *name() override { return "volume"; }
  void enter() override;
  void exit() override;
  void draw() override;
  void tick() override;
  void touchDown(int x, int y) override;
  void touchMove(int x, int y) override;
  void touchUp() override;
  void command(String line) override;
  void selfTest() override;

  // 下面这些公开出来，方便自检直接调用
  int setVolume(int v, bool withBeep);
  void persistVolume();
  int codecGetVolume();
  size_t playTone(int freq, int ms);
  void beep();

  int volume = 50;  // 0~100
  bool codec_ok = false;

 private:
  bool audioInit();
  void changeFromX(int x);
};
