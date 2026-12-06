# 固件整片备份记录

## 本轮状态

- 备份完成于 2026-12-06 11:55；方案 **B** 的整片擦除已于同日约 12:07 执行，结果见 `erase-record.md`。
- 这个备份文件是回到出厂状态的唯一凭据，**请勿删除或移动**。
- `v1.0` 是固件改动前的基线存档点，指向提交 `d4ca563`，已推送 GitHub。

## 设备信息（esptool 实测，非推测）

| 项 | 值 |
| --- | --- |
| 芯片 | ESP32-S3 (QFN56) rev v0.2，双核 240MHz |
| Flash | **16MB**（Manufacturer 0x20 / Device 0x4018，eFuse: quad, 3.3V） |
| PSRAM | 8MB（叠封） |
| USB 模式 | USB-Serial/JTAG，端口 COM3 |
| MAC | f8:5b:1b:8c:11:bc |
| 当前固件 | 微雪出厂 Brookesia 桌面演示固件 |

## 备份文件

| 项 | 值 |
| --- | --- |
| 路径 | `D:\AITest\smart-device\firmware-backup\esp32s3-flash-16MB-20261206.bin` |
| 大小 | 16,777,216 字节（16MB，整片） |
| SHA-256 | `f260cef949b411b7264beaacbade71e0e98771ccc6293f9b5315afa0519ff5bb` |
| 时间 | 2026-12-06 11:55 |
| 命令 | `esptool --port COM3 -b 460800 read-flash 0 ALL <文件名>` |

**完整性校验**

- 大小精确匹配 16MB；`0x00` 处镜像魔数 `0xE9`（有效 bootloader）
- `0x8000` 处分区表魔数 `AA50`，符合 ESP32 分区表格式
- 空白 `0xFF` 占 35.2%，有效数据 10,875,259 字节（不是空片）
- 二次读回前 64KB 与备份逐字节一致

该文件已被 `smart-device/.gitignore` 的 `firmware-backup/` 排除，**不进版本库**（16MB 二进制），仅本地留存。

## 一键还原到原厂状态

烧坏或反悔时，把整片写回即可（约 1~2 分钟）：

```
esptool --port COM3 -b 460800 write-flash 0 D:\AITest\smart-device\firmware-backup\esp32s3-flash-16MB-20261206.bin
```

- 若提示镜像不兼容，在命令末尾加 `--force`。
- 还原前关掉其他串口监视器；若连不上，按住板上 **BOOT** 键重新插拔 USB 再松手。
- 这是**整片覆盖**，会清掉此后写入的任何程序与设置，还原后回到备份当时的状态。

## 2026-12-06 误删事故与恢复（如实记录）

- **经过**：搭小智编译环境时执行了 `rm -rf tmp_font/..`，本意是删一个临时目录，实际把整个 `D:\AITest\smart-device` 删了
  （包括 `firmware-backup/` 里全部备份、`xiaozhi/` 源码、`tools/` 里当天写的脚本）。
- **恢复**：
  - git 跟踪的 44 个文件：`git checkout -- smart-device` 原样恢复。
  - 没进版本库的 `firmware-backup/`（7 个文件，约 35MB）：板子上的数据已经不存在（出厂固件早被擦掉），
    只能从硬盘上找回——自写了只读的 NTFS MFT 恢复脚本，直接解析 D 盘的 MFT 记录和数据簇链，7 个文件全部原样找回。
    脚本留在 `tools/ntfs-recover/`（`recover_tree.py` 入口，管理员运行，源卷只读，输出到另一块盘）。
  - `xiaozhi/` 源码重新下载，字体生成器等脚本重写。
- **校验结果**（恢复后逐个核对）：
  - `merged-binary.bin` 与 release 压缩包里的合并镜像逐字节一致；
  - `assets-onboard-backup-20261206-134537.bin` 与官方镜像的资源分区（0x800000 起）0 差异；
  - release 压缩包完整；出厂整片镜像头部和内部字符串正常；nvs 备份的页头正常。
- **额外副本**：整个 `firmware-backup/` 另存了一份到 `D:\esp\backups\smart-device-firmware-backup-20261206\`。
- **规矩**（已记入长期备忘）：删除只用绝对路径、删前先 `ls` 确认；禁止任何带 `..` 的 `rm -rf`。

## 参考（均已联网核对）

- esptool 官方 `read-flash 0 ALL` / `write-flash`：https://docs.espressif.com/projects/esptool/en/latest/esp32s3/esptool/basic-commands.html
- 微雪官方规格（16MB Flash + 8MB PSRAM）：https://docs.waveshare.net/ESP32-S3-Touch-AMOLED-2.16
