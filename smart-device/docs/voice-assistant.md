# 语音对话（小智 AI）

板子现在烧的是开源项目 **小智 AI（xiaozhi-esp32）** 的官方固件，用来和板子语音对话。

## 先明白一件事

AI 的"大脑"在云端，不在板子上。板子只负责听（双麦克风）和说（喇叭）。
所以必须满足两件事才能对话：**板子连上 Wi-Fi（仅 2.4G）** + **在小智官网有一个账号并把设备绑上去**。
不需要内存卡。断网就不能用。

## 现在装的是什么

| 项目 | 内容 |
| --- | --- |
| 固件 | xiaozhi-esp32 **v2.6.0**（2026-11-13 发布），官方 release 资产 `v2.6.0_waveshare-esp32-s3-touch-amoled-2.16.zip` |
| 板型 | `esp32-s3-touch-amoled-2.16`（启动日志已确认识别正确） |
| 烧录方式 | 整片擦除后，合并镜像 `merged-binary.bin` 写入地址 `0x0`（官方文档规定） |
| 固件留存 | `firmware-backup/xiaozhi-v2.6.0/`（只留本地，不进版本库） |
| 云端 | 默认连小智官方服务器，额度与角色设置在 https://xiaozhi.me 控制台 |

## 第一次使用：配网 + 激活

**配网（让板子连 Wi-Fi）**

1. 板子开机后如果没配过网，会自己开一个热点，名字形如 `Xiaozhi-XXXX`（本次是 `Xiaozhi-11BD`）。
2. 用**手机**连这个热点（没有密码），连上后一般会自动弹出配置页；没弹就在浏览器打开 `http://192.168.4.1`。
3. 在页面里选家里的 Wi-Fi（**只能选 2.4G 的**），输入密码，点连接。
4. 板子重启后会自动连这个 Wi-Fi，以后不用再配。

**激活（把设备绑到账号）**

1. 联网后板子会显示/播报一个 **6 位验证码**。
2. 电脑浏览器打开 https://xiaozhi.me ，注册并登录（手机号）。
3. 控制台里「新建智能体」→「添加设备」→ 输入那 6 位码。
4. 绑定成功后，说唤醒词「你好，小智」或按 **BOOT** 键，就能对话。

验证码只在自己的账号里用，不要发给别人或公开。

## 怎么换回自己写的程序

小智固件和 `src/` 里我们自己写的 Arduino 程序**不能同时存在**，换哪个就烧哪个：

```bash
# 换回卡通狗头像
cd D:/AITest/smart-device
IMG_OPTS="--margin 12" bash tools/build-and-flash.sh 02_DogAvatar COM3
```

再换回小智：

```bash
PY=/c/Users/Administrator/.workbuddy/binaries/python/versions/3.13.12/python.exe
cd /d/AITest/smart-device/firmware-backup/xiaozhi-v2.6.0
"$PY" -m esptool --port COM3 erase-flash
"$PY" -m esptool --port COM3 -b 460800 write-flash 0x0 merged-binary.bin
```

注意：每次整片擦除都会清掉板子里存的 Wi-Fi 和绑定信息，换回小智后要重新配网、重新激活。

## 遇到问题

| 现象 | 先查什么 |
| --- | --- |
| 找不到 `Xiaozhi-XXXX` 热点 | 板子是否刚开机且未配过网；已配过网的热点不会出现。重新配网的方法见小智官网文档 |
| 连上热点但打不开 192.168.4.1 | 确认手机连着板子热点，关掉移动数据，手动在浏览器输入地址 |
| 搜不到家里 Wi-Fi | 家里 Wi-Fi 是不是 5G 频段；板子只认 2.4G |
| 板子没报验证码 | Wi-Fi 密码是否输对、能不能上网；按 BOOT 键再试一次 |
| 验证码无效 | 用最新一次播报的码；设备若绑过别的账号要先解绑 |

## 官方资料

- 小智固件烧录说明：https://docs.xiaozhi.me/zh/firmware/flashing.html
- 配网与绑定设备：https://docs.xiaozhi.me/zh/getting-started/wifi-and-binding.html
- 微雪小智应用教程：https://docs.waveshare.net/XiaoZhi_AI/
- 固件发布页：https://github.com/78/xiaozhi-esp32/releases
