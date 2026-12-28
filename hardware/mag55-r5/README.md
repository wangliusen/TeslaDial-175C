# TeslaDial 1.75C · Ø55 弧形磁吸后盖 R5

[对比四款后盖](../) · [整机效果](../Mag55-Installed.png) · [R6 圆线圈胶粘版](../mag55-r6/) · [R7 矩形线圈胶粘版](../mag55-r7/) · [R8 光感避让版](../mag55-r8/)

适用于微雪 ESP32-S3-Touch-AMOLED-1.75C 圆形表盘。后盖外径从 R4 的 60 mm 改为 **55 mm**，与中框等径。外沿圆滑收边，内侧去掉刻字，保留原 Ø48 螺纹、线圈槽和走线槽。

> 本版按取下原电池、内置无线供电接收板的空间设计。保留原电池时的装配间隙未验证。R5 已完成几何检查和试切，实物配合、粘接强度、温升和无线供电效果仍需测试。

![R4 与 R5 的侧面对比及引磁环嵌入效果](Mag55-R5.png)

## 下载

| 用途 | 文件 |
| --- | --- |
| 拓竹 A1，可修改参数再切片 | [Bambu Studio 3MF 工程](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r5/print/Mag55-R5-A1-04-PETG.3mf) |
| 拓竹 A1，0.4 mm 标准流量喷嘴、纹理 PEI 板、Generic PETG | [已切片 G-code 3MF](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r5/print/Mag55-R5-A1-04-PETG.gcode.3mf) |
| 用其他切片软件打印 | [下载后盖 STL](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r5/models/R5_Cover_D55_THREAD48.stl) · [在线查看模型](models/R5_Cover_D55_THREAD48.stl) |
| 修改模型或检查装配 | [后盖 STEP](models/R5_Cover_D55_THREAD48.step) · [引磁环 STEP](models/Ring_55x45x1.step) · [装配 STEP](models/Mag55_R5_Assembly.step) |
| 一次下载全部文件 | [CAD、打印文件、源文件与离线 3D 预览 ZIP](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r5/Mag55-R5-CAD.zip) |

两份 3MF 的打印路径相同，每盘一只后盖。引磁环另备。更换机型、喷嘴、板面或材料时，请用工程或 STL 重新切片。要查看引磁环如何嵌入，解压 ZIP 后用浏览器打开 **Mag55-R5-3D.html**，选择「分解」。

## 打印方向

把背面的中心凸台放在打印板上，**螺纹朝上，环槽朝下**。按 100% 比例打印。这个方向能让支撑避开螺纹，在四种试切方向中用料最少、耗时最短。

- A1 试切参数为层高 0.08 mm、首层 0.20 mm、4 道墙、25% 陀螺填充。只从热床生成普通贴合支撑，顶部间距 0.20 mm。关闭传统延时摄影。
- 含准备时间预计约 43 分钟，用料约 5.14 g。取件后只拆环槽下方的辅助支撑，保留圆弧外沿。可查看[四种摆放方向的切片结果](print/slice-check.json)。
- 先试旋螺纹并检查侧键和 USB 盖能否正常使用，再干放引磁环，确认齐平后居中粘贴。

![首层、环槽支撑与螺纹处的实际切片路径](print/Mag55-R5-layers.png)

## 引磁环和螺纹

引磁环外径和后盖相同，外缘没有挡墙。中心凸台给环定位，靠背胶固定。**1.00 mm 槽深按金属环与压实后背胶的总厚度设计。** 若金属环本身已经厚 1.00 mm，另加的背胶会让环高出背面。

| 部位 | 设计尺寸 |
| --- | --- |
| 后盖 | 外径 55.00 mm，含螺纹总高 4.10 mm |
| 引磁环 | 外径 55.00 mm，内径 45.00 mm，环宽 5.00 mm |
| 定位凸台 | 直径 44.80 mm，径向单边间隙 0.10 mm |
| 右旋单线外螺纹 | 牙顶直径 48.00 mm，螺距 0.80 mm，旋入段 1.90 mm |
| 内部空间依据 | 线圈 Ø30 × 0.8 mm，接收板 18 × 15 × 1.9 mm |

![引磁环、凸台与中框的局部剖面](Mag55-R5-Section.png)

![无刻字的内侧、线圈槽和走线槽](Mag55-R5-Inner.png)

## 复核设计

[几何记录](check/geometry.json)显示，R5 与已试装的 R4 基准在螺纹和止口比较区域内的双向布尔差体积为零。按微雪 20251218 版图纸，[装配计算](check/fit.json)得出上翻弧边至中框外曲面最近约 0.44 mm，[投影检查](check/drawing.json)得出弧边至 USB 盖边缘的轴向间距约 0.49 mm。原厂模型未提供中框内螺纹，静态计算未包含活动件行程、实际胶厚和打印偏差。

[设计目录](design/)里的 R4_ref.step 仅作建模基准，仍有旧版刻字。打印使用 [models](models/) 中的 R5 后盖。复建环境为 Python 3.12、CadQuery 2.8、trimesh 5.2、NumPy、SciPy、networkx、rtree 和 ezdxf。从本目录执行以下命令，第二步需自行准备微雪原厂 DXF 与 STP 所在目录。

```sh
python design/Mag55R5.py rebuild
python design/CheckFit.py /path/to/ESP32-S3-Touch-AMOLED-1.75C-2D3D rebuild
```
