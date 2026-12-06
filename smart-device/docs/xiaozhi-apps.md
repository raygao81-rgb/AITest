# 小智 + 应用（音量 / WiFi 并入小智）

用户选的路线：**以小智为主界面**，把音量应用和 WiFi 应用并进小智固件里。
做法是拿小智 v2.6.0 源码，在本板的板级目录里加一组「迷你应用」，核心代码一行没动。

- 源码：`xiaozhi/`（小智 v2.6.0 原样 + 本板新增的应用目录；`build/`、`managed_components/`、`sdkconfig` 不进版本库）
- 应用代码：`xiaozhi/main/boards/waveshare/esp32-s3-touch-amoled-2.16/apps/`
  - `mini_apps.{h,cc}` —— 应用宿主：全屏覆盖层、50ms 节拍、串口命令入口、`shot`（截图）、`tree`（对象树）
  - `ui_kit.{h,cc}` —— 配色、字体、按钮/标题栏等小部件
  - `app_volume.cc` —— 音量应用
  - `app_wifi.cc` —— WiFi 应用（扫描列表 + 软键盘输入）
  - `ui_fonts/` —— 编译进固件的中文字形（`tools/gen-lvgl-fonts.py` 生成，改界面文字后要重新生成）
- 板级接线：同目录上一级的 `esp32-s3-touch-amoled-2.16.cc`（PWR/KEY 按键、`Attach`、串口输入），`main/CMakeLists.txt`（把 `apps/*.cc` 加进构建、依赖 `esp_wifi`）

## 怎么用

| 操作 | 效果 |
| --- | --- |
| 不碰它 | 就是原版小智（喊「你好，小智」或按 BOOT 键对话） |
| 短按 **PWR** | 打开「应用」主界面（两个方块：音量、WiFi）；再按一次收回小智 |
| 短按 **KEY** | 从任何应用界面直接回小智 |
| 屏上「返回」按钮 | 回上一级；主界面的「返回小智」回小智 |
| 长按 PWR 数秒 | 硬件断电（AXP2101 行为，程序拦不住） |

小智的聊天界面在应用层下面继续运行，关掉应用层就恢复显示。
原版电源管理没动：**闲置 60 秒屏幕调暗，闲置 5 分钟自动关机**（`PowerSaveTimer(-1, 60, 300)` → `pmic_->PowerOff()`），关机后要按一下电源键或重插 USB。

## WiFi 应用的行为

- 进应用自动扫描；列表可上下滑动，每行显示名称、「已保存 / 开放」标签和信号格
- 点一行 → 输入屏（已保存的网络会带出密码）；「手动输入」→ 名称和密码都自己打
- 软键盘三层固定循环：字母 → 数字 → 符号 → 字母，覆盖全部 95 个可打印 ASCII（**不能输中文**）
- 连接：把凭据交给小智自己的 `SsidManager`（NVS，和原版配网存的是同一处），再重启 WiFi 站点，
  小智的网络事件回调会让它自动恢复；成功后约 2 秒回到列表
- **扫描时要短暂断网**（停站点 → 扫描 → 重启站点，约 2.5 秒），期间 MQTT 会掉线重连

## 编译和烧写

环境（都在 D 盘）：ESP-IDF **v6.1.0**（小智 v2.6.0 要求 ≥ v6.0.1）在 `D:\esp\v6.1\esp-idf`，
工具链 `D:\esp\tools`，Python 虚拟环境 `D:\esp\python_env`。小智不能用 Arduino 编译。

```powershell
# 在 PowerShell 里，项目根目录 D:\AITest\smart-device
.\tools\build-xiaozhi.ps1                 # 只编译
.\tools\build-xiaozhi.ps1 -Flash          # 编译 + 只写应用分区（保留 Wi-Fi、绑定和狗头表情）
.\tools\build-xiaozhi.ps1 -Flash -Full    # 连 bootloader / 分区表 / otadata 一起写
.\tools\build-xiaozhi.ps1 -Reconfigure    # 改了 Kconfig 或第一次在新目录编译时先跑
```

编译结果约 2.9 MB，ota_0 分区 4 MB，还剩 29%。板型和语言的选择在 `xiaozhi/sdkconfig.apps-amoled-2.16`
（和官方 release 一致：en-US、不用微信气泡样式），所以不用重新配网和激活。

日常只更新程序用 `-Flash` 就够；它只写 `0x20000`，**不碰** nvs（Wi-Fi、绑定）和 `0x800000` 的资源分区（狗头表情）。

## 串口调试

板子通过 USB 口（COM3）出日志，也能收命令。工具：`tools/xiaozhi-serial.ps1`。

```powershell
.\tools\xiaozhi-serial.ps1 -Seconds 10                      # 看日志
.\tools\xiaozhi-serial.ps1 -Reset -Seconds 15               # 复位后看启动日志
.\tools\xiaozhi-serial.ps1 -Commands @("open", "app wifi")  # 发命令
.\tools\xiaozhi-serial.ps1 -Commands @("shot") -ShotFile xiaozhi\build\shots\x.jpg   # 截屏存成 JPG
```

打开串口时不动 DTR/RTS，所以不会复位板子。命令列表发 `?`：

| 命令 | 作用 |
| --- | --- |
| `open` / `close` / `btn pwr` / `btn key` | 打开、关闭、模拟两个实体键 |
| `apps` | 当前开着没有、在哪个界面 |
| `app launcher\|volume\|wifi` / `home` | 切换界面 |
| `vol` / `vol set N` / `vol +10` / `vol -10` | 音量（要在音量应用界面） |
| `scan` / `list` / `open N` / `manual` / `fld ssid\|pass` / `type 文字` | WiFi 扫描、列表、输入 |
| `key shift\|bs\|layer\|space\|ok` / `show` / `hide` / `connect` / `forget N` / `saved` / `back` | 软键盘按键和连接 |
| `s` | 自检共 41 项（宿主 10 + 音量 9 + WiFi 22），结束恢复原音量并关掉应用层 |
| `shot` | 当前屏幕截图，JPG 以 base64 放在 `[SHOT] begin … end` 之间 |
| `tree` | 应用层的 LVGL 对象树（坐标、标志、文字），排查「屏幕到底画了什么」 |

`s` 会做一次真实扫描（断网约 2.5 秒）。串口里出现 `[TOUCH]` 之类无关日志时说明有人在碰屏幕，别跑自检。

## 截图的两个坑

- `shot` 自己渲染屏幕而不是用小智的 `Display::SnapshotToJpeg()`：后者渲染前不清缓冲区，
  WiFi 刚重连那几秒内存紧张时底部若干行会没画到，露出脏数据；而且它做了 RGB565 字节交换，
  配这版 JPEG 编码器会把颜色打乱（深色背景变粉色）。`shot` 先把缓冲区填成品红再渲染，
  没画到的像素会计数并写在 `[SHOT] begin … unpainted N` 里，非 0 自动重拍。
- 截图是「对象树渲染结果」，能看出排版、遮挡、缺字；颜色也和屏幕一致（2026-12-06 待真机目视复核）。

## 踩过的坑

- IDF 源码从 jihulab 镜像拉（`https://jihulab.com/esp-mirror/espressif/esp-idf`，约 10MB/s），
  github 直连只有 33KB/s；openthread 的嵌套子模块拉不下来，不影响本板。
- `idf_tools.py` 在 Git Bash 里报「MSys 不支持」，要在 PowerShell 里跑，并设 `IDF_TOOLS_PATH=D:\esp`；
  `export.ps1` 之前要把虚拟环境的 `Scripts` 放进 PATH。
- `idf.py` 的 `-DBOARD_NAME=...` 里不能带这种带很多点的名字（会被当成 ninja 目标），不传也行，
  板型由 Kconfig 决定。
- 自写 LVGL 字体生成器：SPARSE 字符表（非连续的中文）必须**按码点升序**，LVGL 用二分查找；
  num72 这种非连续 ASCII 也要走 SPARSE。
- 刚创建的 LVGL 对象 `lv_obj_get_width()` 读到的是旧坐标（布局还没刷新），要马上用尺寸就用
  `lv_obj_get_style_width()`（软键盘按键宽度曾因此在某条路径下算成负数，键盘整个不显示）。
- 应用层重进时不能沿用上次的「输入屏」状态：键盘只在 `OpenEntry` 路径里创建，
  所以 `Build()` 一律从列表开始。
- **删除操作只允许绝对路径，禁止带 `..` 的 `rm -rf`**：2026-12-06 曾因 `rm -rf tmp_font/..` 误删整个
  `smart-device`，靠 git 和自写的 NTFS 恢复脚本找回，详见 `docs/backup-notes.md`。

## 换回别的东西

- 换回 Arduino 的 `04_Launcher`：`bash tools/build-and-flash.sh 04_Launcher COM3`
- 换回**原版**小智（不带应用）：`bash tools/restore-xiaozhi.sh COM3`
