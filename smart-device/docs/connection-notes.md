# 连接排错记录

## 2026-12-06 实测结论

本机 `Get-PnpDevice` 结果：

- `USB 串行设备 (COM3)` — Status OK — `USB\VID_303A&PID_1001&MI_00\...`
- `USB JTAG/serial debug unit` — Status OK — `USB\VID_303A&PID_1001&MI_02\...`
- `USB Composite Device` — Status OK — `USB\VID_303A&PID_1001\...`

`VID_303A / PID_1001` = Espressif ESP32-S3 内置 USB-Serial-JTAG（乐鑫官方文档确认）。
Windows 10/11 自动安装驱动，无需 CP210x / CH340。本机另有
`未知 USB 设备(设备描述符请求失败)` = `VID_0000&PID_0002`，与本板无关。

**结论：线缆、供电、驱动、硬件四关都过了，板子已被电脑正常识别。**

本机环境：已装 Edge（支持 Web Serial）；无 Arduino IDE / PlatformIO / Thonny / esptool；
仅有 WorkBuddy 内置 Python 3.13。

## 「连不上」最可能的原因（按概率）

1. **网页烧录没选端口**：Web Serial 每次都要在浏览器弹窗里手动选 COM 口。
2. **浏览器不对**：仅桌面版 Chrome / Edge 支持，且页面必须是 HTTPS；Firefox / Safari 不支持。
3. **端口被占用**：串口监视器、Arduino IDE、另一个烧录标签页会独占 COM3，同时只能一个程序用。
4. **没进下载模式**：板上运行的固件占用 USB 引脚时，端口会反复掉线。
   按住 BOOT → 插 USB（或按一下 RESET）→ 松开 BOOT，强制进入下载模式。
   微雪官方「USB 下载注意事项」也是这个步骤。
5. **纯充电线**：不通数据（本机已排除，板子能被识别说明线是数据线）。

## 官方依据

- 微雪使用说明（TF 卡非必需 + USB 下载注意事项）：
  https://docs.waveshare.net/ESP32-S3-Touch-AMOLED-2.16/Instructions-For-Use
- 英文版（Required Components 明确写 TF card not required）：
  https://docs.waveshare.com/ESP32-S3-Touch-AMOLED-2.16/Instructions-For-Use
- 微雪产品文档（板载资源、原生 USB 口）：
  https://docs.waveshare.net/ESP32-S3-Touch-AMOLED-2.16
- 乐鑫 USB-Serial-JTAG 与 VID/PID 对照表：
  https://docs.espressif.com/projects/esp-iot-solution/zh_CN/latest/usb/usb_overview/usb_device_const_COM.html
- 乐鑫 USB-Serial-JTAG 外设说明（Windows 自动装驱动）：
  https://espressif-docs.readthedocs-hosted.com/projects/espressif-esp-iot-solution/zh-cn/latest/usb/usb_serial_jtag.html
- Web Serial 要求（Chrome/Edge + HTTPS + 端口独占）：
  https://espflasher.app/index.html 、 https://synacl.com/help/troubleshoot-web-serial
- 微雪固件项目「摸鱼搭子 Desk Buddy」：https://hub.waveshare.net/projects/WS-G6EE99MA
- 该固件源码：https://github.com/Waveshare-wulu/desk-buddy

## 下一步待确认

用户「一直无法连接」具体发生在哪个软件/网页、报什么提示，尚未说明。
确认后按上面 1–4 逐项定位。
