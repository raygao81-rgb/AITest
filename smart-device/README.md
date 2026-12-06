# 智能硬件子项目

这是 `AITest` 里的一个文件夹，专门用来写智能硬件的程序。
按约定**没有另开新版本** —— 它仍然属于 AITest，和别的内容共用一个 GitHub 仓库。

## 我的板子

- 型号：Waveshare（微雪）**ESP32-S3-Touch-AMOLED-2.16**
- 一块带 2.16 寸触摸屏的小开发板，内置 Wi-Fi、蓝牙、双麦克风、喇叭、六轴传感器
- 用一根 **Type-C 数据线** 连电脑就能写程序，不需要额外的下载器
- 官方资料：https://docs.waveshare.net/ESP32-S3-Touch-AMOLED-2.16/
- 使用说明：https://docs.waveshare.net/ESP32-S3-Touch-AMOLED-2.16/Instructions-For-Use

## 现在的状态（2026-12-06 实测）

板子**已经连上电脑了**：系统认到 `COM3`，设备名 `USB JTAG/serial debug unit`，驱动正常。
硬件编号 `VID_303A&PID_1001` 是乐鑫官方 ESP32-S3 原生 USB 口，Windows 10/11 会自动装驱动，不用手动装。

**没有插内存卡，不影响连接。** 微雪官方文档写明「Micro SD 卡非必需，仅 SD 卡示例需要」。
内存卡只影响「播放卡里的视频 / 音乐」这类功能，不影响电脑识别、烧程序、亮屏、触摸。

**现在的进展（2026-12-06）**：出厂预装的一堆演示应用已经全部清空，板子里现在只有我们自己写的程序。
第一个程序 `01_HelloWorld` 已烧进去并在运行：屏幕上先是红色一行 `Hello World!`，随后满屏随机位置、随机颜色地蹦字。
**注意：那个示例 5 秒后满屏乱彩字是官方设计的"正常现象"，看起来像花屏，但不是板子坏了。**

**当前状态（2026-12-06 15:20）**：板子里烧的是 **`04_Launcher`**（应用主界面，入口：**音量**、**WiFi**），三组自检全部通过（11 / 16 / 30），详见 `docs/launcher-apps.md`。
开机即主界面，点方块打开应用，右上角房子按钮回主界面；不需要任何按键或手势唤醒。
实体键：**PWR** 短按回主界面（长按数秒是硬件断电），**KEY**（或 BOOT）短按退出当前应用。

要语音对话就换回小智：`bash tools/restore-xiaozhi.sh COM3`（小智 v2.6.0 + 狗头表情 + 原 Wi-Fi/绑定，不用重新配网）。
小智的唤醒方式是喊「你好，小智」或按板上的 BOOT 键。卡通狗头像画面 `02_DogAvatar` 也随时能烧回去。
小智和自写程序不能同时存在，换哪个烧哪个。

`03_VolumeControl` 是音量应用的独立旧版，功能已并入 `04_Launcher`，保留备查，详见 `docs/volume-app.md`。

之前自己写过两个程序：`01_HelloWorld`（官方示例，5 秒后满屏随机彩字是它的"正常现象"，看着像花屏但不是坏了）、
`02_DogAvatar`（卡通狗头像，按用户头像生成，保留了丸子头、玳瑁圆框眼镜、黑色高领三个特征）。
开发工具用的是 **Arduino**，全部装在 `D:\Arduino`（没占 C 盘），详见 `docs/arduino-setup.md`。

## 目录

- `src/` —— 自己写的程序都放这里，一个程序一个文件夹（如 `src/01_HelloWorld`、`src/02_DogAvatar`）
- `src/<程序>/images/` —— （可选）放图片，编译时自动转成屏幕能用的格式
- `tools/build-and-flash.sh` —— 一条命令编译并烧写
- `tools/png-to-rgb565.py` —— 图片转屏幕格式（一般不用手动跑，烧写脚本会自动调用）
- `docs/voice-assistant.md` —— 语音对话：配网、激活、换回方法、常见问题
- `docs/volume-app.md` —— 音量调节程序：怎么用、串口命令、换回小智的方法
- `docs/launcher-apps.md` —— 应用主界面（音量 + WiFi 入口）：怎么用、软键盘、串口命令、程序结构
- `tools/restore-xiaozhi.sh` —— 把板子恢复成小智 + 狗头表情 + 原 Wi-Fi/绑定
- `docs/display-notes.md` —— 屏幕显示要点：怎么画才不出错、怎么放图片、花屏怎么判断
- `docs/arduino-setup.md` —— Arduino 环境说明：装了什么、在哪、怎么用、踩过的坑
- `docs/connection-notes.md` —— 连接排错记录和官方链接
- `docs/backup-notes.md` —— 出厂固件备份记录和一键还原方法
- `docs/erase-record.md` —— 清空预装应用的执行记录
- `firmware-backup/` —— 出厂固件备份文件（16MB，只留本地，不进版本库，**别删**）
- `.gitignore` —— 挡掉编译产生的临时文件

## 以后怎么用

程序写在 `src/` 里。想存到 GitHub，**跟我说一句「提交到 GitHub」** 就行，
我会挑出改动、写一句说明、上传。不用开终端、不用记命令、不用输密码。

## 备注

你给的链接 https://hub.waveshare.net/projects/WS-G6EE99MA 是微雪固件社区里一个叫
「摸鱼搭子 Desk Buddy」的**现成固件项目**，不是硬件的产品页。
板子型号确实是 ESP32-S3-Touch-AMOLED-2.16，判断没错；
那个项目可以在网页上直接烧进板子玩，但跟「写自己的程序」是两件事。
