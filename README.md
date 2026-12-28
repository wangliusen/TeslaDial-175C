# TeslaDial 1.75C · lab8.9

用一块 **微雪 ESP32-S3-Touch-AMOLED-1.75C** 圆屏，通过蓝牙读取特斯拉的车速、挡位、电量和剩余续航。安装时只需供电，无需接入 CAN。没有车辆也可以在浏览器里体验。

[下载离线网页预览](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/web/index.html) · [固件下载](#固件下载) · [自动亮度与接线图](hardware/veml7700/) · [磁吸后盖与打印文件](hardware/) · [反馈问题](https://github.com/wangliusen/TeslaDial-175C/issues)

| 基础表盘 | 夏日圆盘 | 点阵表盘 |
|:---:|:---:|:---:|
| ![基础表盘，模拟车速 68 和续航 318 km](docs/preview/basic.png) | ![夏日圆盘，模拟车速 68 和电量 76%](docs/preview/summer.png) | ![点阵表盘，模拟车速 68 和电量 76%](docs/preview/matrix.png) |

下载 `index.html` 后用浏览器打开。选「P 挡」或「行驶」，再左右滑动切换表盘。在「模拟环境光」里切换夜间与白天，试试上下滑动调亮度。[查看网页操作说明](web/README.md)

> 这是独立开发的实验性辅助显示项目，与 Tesla 和微雪无官方合作关系。数据可能延迟或中断，请以原车仪表、中控和警示信息为准。停车后再安装、刷写、配对和调整设置。

## lab8.9 更新了什么

- **自动亮度。** 接入 VEML7700-TR 后，屏幕随环境光平滑变亮或变暗。上下滑动仍可随时调整，系统会记住你在当前光线下偏好的亮度。
- **点阵表盘。** 恢复正视 9 × 15 点阵数字和随车速点亮的刻度。长按调整字号和刻度颜色，轻点下方切换续航与电量。
- **行驶中防闪。** 车速短时过期时显示双横线，保留表盘背景和仍然有效的电量。夏日圆盘同时隐藏指针，收到新数据后恢复。
- **网页预览。** 支持三款表盘与模拟环境光，离线即可体验。不读取电脑或手机的传感器。

<details>
<summary>蓝牙、车速和电量的更新规则</summary>


- 车速与电量分开读取。收到有效 P 挡即可尝试查询，即使车辆没有附上速度。缺少电量或剩余公里时，约 2 秒后再试一次。
- D 挡优先更新车速。车速稳定且最近一次查询耗时较短时，约每 25 秒尝试更新电量，缺项约 5 秒后可再查一次。R、N 挡暂停电量查询。
- 电量和公里数独立计时。只收到一项会显示可用项和正确单位，保留原来的显示偏好。真实的 0% 可以显示。超过 60 秒没有新数据的项目会过期。
- 断连和电量查询分别记录。只在 P 挡测试也能保存电量诊断。行驶中出现符合条件的蓝牙超时会自动重连。D 挡车速连续 600 毫秒没有新样本时隐藏数字。

</details>

## 固件下载

**两个固件只选一个。** 仅适配 [ESP32-S3-Touch-AMOLED-1.75C](https://docs.waveshare.net/ESP32-S3-Touch-AMOLED-1.75C/)，466 × 466，32 MB Flash，8 MB PSRAM。请核对板名末尾的 C。

| 使用场景 | 下载 | 写入地址 | 对已有数据的影响 |
|---|---|---|---|
| 已安装 TeslaDial，且[分区表](partitions.csv)相同 | [应用升级包](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/firmware/TeslaDial-175C-app-0x10000.bin) | `0x10000` | 保留 NVS 配对和诊断记录。自动读取兼容的旧表盘设置 |
| 新板首次安装或明确需要重新初始化 | [完整固件](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/firmware/TeslaDial-175C-full-0x0.bin) | `0x0` | **覆盖 NVS，清除原配对、偏好和诊断记录** |

下载后对照 [SHA-256 校验清单](firmware/SHA256SUMS.txt)。保持供电稳定，关闭占用串口的程序。应用升级时不要全片擦除。三个待机动画都已包含在公开版固件中，无需另外写入素材。

使用 ESP-IDF v5.5.5 附带的 esptool 时，把 `PORT` 替换为实际串口，按上表选择一条命令。

```sh
# 同分区应用升级
python -m esptool --chip esp32s3 --port PORT write_flash 0x10000 TeslaDial-175C-app-0x10000.bin

# 新板首次安装，会覆盖 NVS
python -m esptool --chip esp32s3 --port PORT write_flash 0x0 TeslaDial-175C-full-0x0.bin
```

## 自动亮度与接线

**上滑调亮，下滑调暗**，范围 1% 至 100%。待机、三款表盘、HUD、演示和设置共用亮度。安装传感器后无需开启开关。松手后保持 2 秒，相同光线下沿用你的选择，光线改变后继续自动调节。未接传感器时沿用手动亮度。

选用下图的 **VEML7700-TR 四脚侧向受光芯片**，感光面对准表壳的挂绳孔，后盖无需开孔。搭配 23 × 30 mm 矩形线圈时可用 [R8 光感避让后盖](hardware/mag55-r8/)。图中商品仅作型号参考。点图可放大。

[![VEML7700-TR SMD-4P 商品原图](hardware/veml7700/VEML7700-TR-Taobao.png)](hardware/veml7700/VEML7700-TR-Taobao.png)

**断开全部供电后再焊接，只接 3.3 V。** 芯片感光面朝自己、四脚向下，从左到右按下表接线。将一颗 **100 nF（104）无极性陶瓷电容** 就近并在第 2 脚和第 3 脚之间。[微雪焊点图](https://files.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-1.75C/ESP32-S3-Touch-AMOLED-1.75C-schematic.pdf#page=3) · [Vishay 参考电路](https://www.vishay.com/docs/84323/designingveml7700.pdf#page=2)

| 1 · SCL | 2 · VDD | 3 · GND | 4 · SDA |
|---|---|---|---|
| TP7 · GPIO14 | TP4 · 3V3 | TP19 · GND | TP8 · GPIO15 |

**[完整接线、安装朝向与测试](hardware/veml7700/)** · [接线大图 PNG](hardware/veml7700/VEML7700-TR-wiring.png) · [下载接线图 PDF](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/veml7700/VEML7700-TR-wiring.pdf)

装好后，在稳定光线下遮住挂绳孔约 5 秒，再松开。屏幕应先暗后亮。也可以[用 USB 检查光感读数](#读取诊断)。

## 待机与操作

上电直接播放上次选择的待机动画。收到 P 挡或有效车速后，画面用约 220 毫秒渐变到表盘。0 km/h 也有效。仅连接蓝牙时继续待机。

| 光环 | 双轨 | 螺旋 |
|:---:|:---:|:---:|
| ![蓝色同心光环](docs/preview/standby.png) | ![蓝橙两条轨道](docs/preview/orbit.png) | ![白色双螺旋](docs/preview/star.png) |

| 操作 | 功能 |
|---|---|
| 左右滑动 | 待机时循环切换三段动画，收到车况后按基础 → 夏日 → 点阵的顺序循环切换 |
| 点按续航或电量 | 基础和点阵点下方，夏日点上方，切换公里和百分比 |
| 长按约 0.7 秒 | 自定义表盘。滑块只调车速或 P 的大小，电量字号固定 |
| 长按纯色色块 | 选色并实时预览。基础表盘末格循环彩虹色，夏日和点阵的末格随车速变化 |
| 上下滑动 | 连续调节亮度，范围 1% 至 100% |
| 双击 BOOT | 切换 HUD 上下镜像，设置页保持正向 |
| 短按 PWR | 进入设置，可选择演示模式或配对车辆 |

## 首次配对

1. 停车挂 P 挡，保持车辆清醒、已解锁，准备已授权的实体钥匙卡。在圆表上短按 PWR，选择「配对车辆」。
2. 用手机扫码加入圆表的临时 Wi-Fi，在本地页面填入本车 17 位 VIN。若未弹出页面，连接热点后打开 `http://192.168.4.1/`。也可以在圆表上手动输入。
3. 在圆表上核对 VIN，再发送配对申请。按车机提示在读卡位置放置钥匙卡。固件申请车辆监测角色，不要求 Tesla 账号密码。
4. 看到 P 后继续供电约 10 秒，轻点续航行检查两种读数。车辆软件、授权状态和无线环境可能影响数据可用性。

VIN 和本机私钥保存在设备 NVS。请勿公开配网二维码、实际 VIN、存储分区或原始日志。设备遗失或转让时，在车辆端移除对应钥匙。

## 读取诊断

停车后将圆表接到电脑，退出其他串口程序。在项目根目录执行以下命令，先查串口，再将 `PORT` 替换为圆表的端口名。以下三个工具每次只运行一个。

```sh
python3 -m pip install pyserial
python3 -m serial.tools.list_ports -v
python3 tools/light89.py --port PORT
python3 tools/read86.py --port PORT
python3 tools/fps.py --port PORT
```

- [`light89.py`](tools/light89.py) 每隔约 2 秒显示估算照度、自动基准、上次手动值、屏幕亮度指令和读取异常计数。按 Ctrl+C 退出。[测试与排查](hardware/veml7700/#确认光感工作)
- `read86.py` 在本地生成带时间的路测记录。先看「结果.txt」与「电量诊断.csv」，再核对「历史」中的启动标记和中断明细。电量统计只记录字段是否收到及请求结果。掉电可能丢失最近尚未保存的记录。
- 完整行程汇总需要有效行驶样本、返回 P 挡并收到精确零车速。没有新的停车汇总时，旧行程的中断次数不能代表本次行驶。短时车速停更也可能没有触发断连。
- `fps.py` 分开显示调度频率和完成传屏帧率。目标调度频率为 60 Hz，静止画面会跳过不必要的传屏。按 Ctrl+C 退出。

## 构建与验证

使用 ESP-IDF v5.5.5，激活环境后进入仓库根目录。首次构建时会按 `dependencies.lock` 获取依赖。待机素材由 [tools/standby.py](tools/standby.py) 自动生成，只需 Python 标准库。

```sh
idf.py build
python3 tools/package.py build release
bash tests/check.sh
node web/test.cjs
python3 web/pack.py
```

镜像打包工具会核对板型、分区、地址、大小和镜像校验值。桌面回放需要 Clang、C++20 和 Python 3，网页打包还需要 FFmpeg 及 libx264。协议回归可在 ESP-IDF 环境运行 `sh tests/protocol.sh`。

lab8.9 公开版使用三段原创待机动画。已检查两种镜像，通过 5,249 帧桌面回放、1,050 帧渐变对照和离线网页测试。光感测试包含模拟 I²C 异常、手动调节、偏好恢复和挂绳孔实测数据回放。公开版镜像尚未刷入实机或进行道路测试。

## 硬件与历史版本

### Mag55 磁吸后盖

[四款对比与文件下载](hardware/) · [整机安装效果](hardware/Mag55-Installed.png) · [R5 螺纹圆槽](hardware/mag55-r5/) · [R6 胶粘圆槽](hardware/mag55-r6/) · [R7 胶粘矩形槽](hardware/mag55-r7/) · [R8 光感避让](hardware/mag55-r8/)

#### R8 光感避让后盖

**23 × 30 mm 矩形线圈搭配 VEML7700-TR 时选 R8。** 保留 R7 的线圈槽和直装胶粘方式，内侧定位圈局部降低 2.14 mm，给传感器、胶和引线留出空间。感光面朝表壳挂绳孔，后盖背面保持封闭。

[安装说明与剖面图](hardware/mag55-r8/) · [下载 STL](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r8/models/R8_Cover_D55_Coil23x30_ALS.stl) · [拓竹 A1 黑色 PETG 工程](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r8/print/Mag55-R8-ALS-A1-04-PETG.3mf) · [完整包与离线 3D 预览](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r8/Mag55-R8-CAD.zip)

[![R8 内侧缺口朝向光感，另一端宽槽朝 USB 接口。右侧为 R7 和 R8 对比](hardware/mag55-r8/Mag55-R8.png)](hardware/mag55-r8/)

#### 其他线圈与固定方式

Ø30 mm 圆线圈可选 R5 或 R6。引线已焊好、合盖时不方便旋转，选 R6。23 × 30 mm 矩形线圈无需避让光感时可选 R7。四款均按拆除原电池后的空间设计，粘接前请先试合。

[![R5、R6、R7 的线圈槽和安装结构对比](hardware/Mag55-R5-R6-R7.png)](hardware/)

#### 整机安装效果

![Mag55 后盖装上圆表后的正面、背面、USB 接口侧和按键侧](hardware/Mag55-Installed.png)

#### R7 矩形线圈安装

![R7 后盖与圆表的分层装配、无线充电线圈及接收板的走线和合盖位置](hardware/Mag55-R7-Assembly.png)

### 历史版本

本项目在 `main` 根目录维护当前版本。以后更新沿用上面的固件和网页下载地址。[旧版 v0.8.24 六表盘固件与模拟器](https://github.com/wangliusen/TeslaDial-175C/releases/tag/v0.8.24) 仍可单独下载。

代码采用 [AGPL-3.0-only](LICENSE)。第三方代码、字体和署名详见 [THIRD_PARTY.md](THIRD_PARTY.md)。
