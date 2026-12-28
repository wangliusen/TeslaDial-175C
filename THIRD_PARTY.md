# 第三方来源与变更

- 2026-12-14，v0.8.21 修改 TeslaBLE 的 `include/vehicle.h` 和 `src/vehicle.cpp`。允许写入确认等待期间只处理接收消息，已建立会话的限时被动查询可在同轮任务中发出，组包直接使用接收缓冲区解码。保留请求关联、认证、重放检查和确认后的回复时限。

- 2026-12-13，v0.7.3 修改 TeslaBLE 的 `include/client.h`、`src/client.cpp`、`include/vehicle.h`、`src/vehicle.cpp`，让被动行车请求按需同时选择 DriveState 与 ChargeState，保留原有单项读取接口的默认行为。

- 2026-12-13，v0.7.2 修改 TeslaBLE 的 `include/vehicle.h` 和 `src/vehicle.cpp`。新增仅用于被动 DriveState 读取的 `latest_drive_poll`，允许回复窗口到期后释放已过期的单次请求。保留原配对、会话认证、签名校验和其他命令的重试流程。

- v0.7.0 使用 LVGL 9.5.0 随附的 [Project Nayuki 二维码编码器](https://www.nayuki.io/page/qr-code-generator-library)，MIT 许可副本在 `licenses/qrcodegen-MIT.txt`。热点引导参照[乐鑫 ESP-IDF v5.5.5 的 Captive Portal 示例](https://github.com/espressif/esp-idf/tree/v5.5.5/examples/protocols/http_server/captive_portal)。

- 2026-12-12，v0.2.0 从 `proto/vehicle.options` 移除 DriveState 和 ChargeState 时间戳的忽略选项，用 nanopb 0.4.9.3 重新生成 vehicle.pb.c 和 vehicle.pb.h，供本机待机时钟校时。

- [TeslaBLE 6.7.0](https://github.com/yoziru/tesla-ble/tree/8d176ea092324ab65778a5cab7869e46e2b90fbd) 由 AGPL-3.0-only 授权。保留了库的源文件、生成的协议文件、LICENSE、NOTICE 和 VERSION。2026-12-12，TeslaDial 修改了 `src/vehicle.cpp` 的 CarServer 分发条件，仅向应用交付通过认证且匹配当前请求的回复。构建文件改为直接使用随附 nanopb 和组件管理器的 zlib，启用压缩回包支持。压缩标记来自该社区库，兼容性须实测。
- [Tesla Vehicle Command](https://github.com/teslamotors/vehicle-command) 的 Protobuf 定义由 TeslaBLE 提供。Apache-2.0 原文在 `components/teslable/proto/LICENSE`。
- [nanopb 0.4.9.3](https://github.com/nanopb/nanopb/tree/93550bb52a6216a7396d0a168a42b3a88223d811) 的运行时源文件和许可位于 `components/teslable/nanopb`。
- [ESP-IDF v5.5.5](https://github.com/espressif/esp-idf/tree/b774170ff46c393eeb5e495ea37936038d3f4f4f) 及其 Mbed TLS 和 NimBLE 子模块。BSP 为微雪 3.0.1，LVGL 为 9.5.0，zlib 为 1.4.0。组件版本和哈希见 dependencies.lock，主要许可副本收录在 licenses 中。
- Noto Sans SC Medium，© 2014–2021 Adobe，SIL Open Font License 1.1。像素字形子集由 `tools/fonts.py` 维护，字库源文件 SHA-256 为 `7633f5a016d4dd95e685a69633d818aabc4644c4b08e26bd35b1b30c45ed5dda`。许可见 `tools/NotoSansSC-OFL.txt`。
- [A3D 0.9.4](https://github.com/0015/a3d)，© 2026 Eric Nam，Apache-2.0。保留原有渲染头文件及静态光晕生成工具，本版夏日圆盘读取静态亮度表。六份原版头文件、许可原文、署名与上游压缩包校验值见 `third_party/a3d/`。


## lab8.9 公开版

- 新增的中文界面字形来自 Source Han Sans SC Normal，参见 [SIL Open Font License 1.1](licenses/SourceHanSansSC-OFL.txt)。原有 Noto Sans SC 字形保留原许可。
- 光环、双轨和螺旋由 `tools/standby.py` 中的几何与光照计算生成。`web/frames.cpp` 复用固件解码器生成静音预览帧。公开版不包含第三方待机视频。
- [VEML7700-TR 商品截图](hardware/veml7700/VEML7700-TR-Taobao.png)来自淘宝「深圳市新纶电子」商品页面，仅供识别器件。截图中的商标、商品图和页面内容归各自权利人所有，项目代码许可不涵盖这些内容。
- 接线与器件说明参考 [Vishay 数据手册](https://www.vishay.com/docs/84286/veml7700.pdf)、[Vishay 应用说明](https://www.vishay.com/docs/84323/designingveml7700.pdf) 和 [微雪 1.75C 原理图](https://files.waveshare.com/wiki/ESP32-S3-Touch-AMOLED-1.75C/ESP32-S3-Touch-AMOLED-1.75C-schematic.pdf)。
