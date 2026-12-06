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

## 目录

- `src/` —— 以后程序都放这里
- `docs/connection-notes.md` —— 连接排错记录和官方链接
- `.gitignore` —— 挡掉编译产生的临时文件

## 以后怎么用

程序写在 `src/` 里。想存到 GitHub，**跟我说一句「提交到 GitHub」** 就行，
我会挑出改动、写一句说明、上传。不用开终端、不用记命令、不用输密码。

## 备注

你给的链接 https://hub.waveshare.net/projects/WS-G6EE99MA 是微雪固件社区里一个叫
「摸鱼搭子 Desk Buddy」的**现成固件项目**，不是硬件的产品页。
板子型号确实是 ESP32-S3-Touch-AMOLED-2.16，判断没错；
那个项目可以在网页上直接烧进板子玩，但跟「写自己的程序」是两件事。
