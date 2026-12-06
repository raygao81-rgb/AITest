# Arduino 开发环境（全部装在 D 盘）

## 装了什么、在哪

| 项 | 位置 | 版本 / 说明 |
| --- | --- | --- |
| Arduino CLI | `D:\Arduino\cli\arduino-cli.exe` | 1.6.0（命令行版，不装图形界面） |
| CLI 配置文件 | `D:\Arduino\arduino-cli.yaml` | 数据、库、缓存目录全部指向 D 盘 |
| ESP32 开发板核心 | `D:\Arduino\Arduino15\packages\esp32` | **esp32:esp32 3.3.11**（微雪官方指定版本） |
| 库目录 | `D:\Arduino\sketchbook\libraries` | 来自微雪示例包，版本与官方要求逐项一致 |
| 编译输出 | `D:\Arduino\build\<程序名>` | 含 `.bin`、`.elf`、`.merged.bin` |
| 编译缓存 | `D:\Arduino\build-cache` | 加速重复编译 |
| 微雪官方示例仓库 | `D:\Arduino\waveshare-official` | Gitee 浅克隆，仅作参考，**不进 AITest 版本库** |

C 盘没有被占用（`AppData\Local\Arduino15` 仅一个空目录）。

所有 CLI 命令都要带 `--config-file D:/Arduino/arduino-cli.yaml`，否则会用 C 盘默认目录。

## 已安装的库（版本须严格一致）

| 库 | 版本 | 用途 |
| --- | --- | --- |
| GFX_Library_for_Arduino | 1.6.4 | 屏幕驱动与基础绘图 |
| SensorLib | 0.3.3 | 触摸（CST9220）与六轴传感器（QMI8658） |
| XPowersLib | 0.2.6 | 电源管理芯片（AXP2101） |
| lvgl | 8.4.0 | 图形界面框架（**不要装 v9，API 不兼容**） |
| Mylibrary | — | 板级引脚定义 `pin_config.h` |
| `lv_conf.h` | — | LVGL 配置，放在 `libraries` 根目录 |

## 开发板参数（FQBN）

```
esp32:esp32:esp32s3:USBMode=hwcdc,CDCOnBoot=cdc,FlashMode=qio,FlashSize=16M,
                    PartitionScheme=default,PSRAM=opi,CPUFreq=240,...
```

完整串见 `tools/build-and-flash.sh`。逐项依据：

| 参数 | 值 | 依据 |
| --- | --- | --- |
| FlashSize | `16M` | 板载 16MB Flash（esptool 实测 + 微雪规格） |
| PSRAM | `opi` | ESP32-S3R8 叠封 8MB 八线 PSRAM |
| FlashMode | `qio` | 出厂固件启动日志为 QIO |
| USBMode | `hwcdc` | 板载 USB 为芯片原生 USB-Serial/JTAG |
| **CDCOnBoot** | **`cdc`** | **必须开**。默认关闭时 `Serial` 会映射到 UART0 排针引脚，USB 口收不到任何输出（2026-12-06 实测踩坑） |

## 怎么编译并烧写

```
bash tools/build-and-flash.sh <src 下的程序目录名> [COM口]
# 例：
bash tools/build-and-flash.sh 01_HelloWorld COM3
```

脚本做两件事：编译到 `D:\Arduino\build\<程序名>`，再烧写到指定串口。首次编译约 1 分钟，之后有缓存会快很多。

## 重要：本机访问不了 github.com，下载要绕行

本机网络下 github.com 直连与走本机代理都不通（git push 同样受此影响）。Arduino 的 ESP32 核心及其工具链默认从 github.com 下载，会卡死。

**解决方式：用乐鑫中国镜像 `dl.espressif.cn/github_assets/…` 替换索引里的 github 地址**（实测约 40MB/s，文件大小与官方索引逐一吻合，安装时仍按官方 SHA-256 校验）。

做法（已完成，此处留档以备重装）：

1. `arduino-cli core update-index` 先拿到两份索引：`Arduino15\package_index.json` 和 `Arduino15\package_esp32_index.json`
2. 把两份文件里的 `https://github.com/` 全部替换为 `https://dl.espressif.cn/github_assets/`
3. 删除 `Arduino15\package_index.json.sig`（内容改过，签名不再适用）
4. `arduino-cli core install esp32:esp32@3.3.11`（**不要先再跑 `core update-index`，否则会把改好的索引覆盖回去**）

**注意**：必须两份索引都改。Arduino 主索引 `package_index.json` 也收录了乐鑫的工具（编译器等），且合并时主索引优先；只改乐鑫那份不生效。

镜像版乐鑫索引另存了一份：`D:\Arduino\package_esp32_index_mirror.json`。

## 第二重出厂保险

`D:\Arduino\waveshare-official\firmware\` 下有微雪官方出厂固件（16MB，`…FactoryOnly_20261030.bin`），与本地整片备份（`firmware-backup/`）互为补充。

## 官方依据（均已联网核对）

- 微雪 Arduino 章节（库版本、示例顺序、常见排查）：https://docs.waveshare.net/ESP32-S3-Touch-AMOLED-2.16/Arduino/
- 微雪官方示例仓库（Gitee）：https://gitee.com/waveshare/esp32-s3-touch-amoled-2.16
- Arduino CLI 配置项（directories.data / user / downloads）：https://arduino.github.io/arduino-cli/latest/configuration/
