// "应用"的统一接口：主界面（Launcher）上的每个入口对应一个 App。
// 主程序只负责：把触摸和串口命令转交给当前 App，以及右上角那个"回主页"按钮。
#pragma once
#include <Arduino.h>

class App {
 public:
  virtual const char *name() = 0;          // 名字（串口里用）
  virtual void enter() = 0;                // 被打开时调用：初始化并画出第一屏
  virtual void exit() = 0;                 // 离开时调用：收尾
  virtual void draw() = 0;                 // 把整个画面重画到画布上（不刷新）
  virtual void tick() = 0;                 // 每圈 loop 调用一次：处理后台事务
  virtual void touchDown(int x, int y) = 0;
  virtual void touchMove(int x, int y) = 0;
  virtual void touchUp() = 0;
  virtual void command(String line) = 0;   // 串口命令（主界面已处理过的不会传进来）
  virtual void selfTest() = 0;             // 自检，逐项打印 [PASS] / [FAIL]
  virtual ~App() {}
};

extern App *launcherApp;
extern App *volumeApp;
extern App *wifiApp;
extern App *current;
extern int passCount, failCount;

void showApp(App *app);
void check(bool ok, const char *what);
