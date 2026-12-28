# Mag55 R8 · 光感避让后盖

[对比四款后盖](../) · [R7 矩形线圈版](../mag55-r7/) · [VEML7700-TR 接线与安装](../veml7700/) · [返回 TeslaDial](../../)

适用于微雪 **ESP32-S3-Touch-AMOLED-1.75C**，搭配 **23 × 30 mm 矩形线圈**和装在挂绳孔内侧的环境光传感器。R8 以 R7 为基础，保留 Ø55 mm 外形、引磁环槽、矩形线圈槽和直装胶粘方式。内侧定位圈在光感处降低 2.14 mm，并给导线留出浅槽。

**感光面朝表壳的挂绳孔。后盖背面保持封闭，无需另开透光孔。**

![R8 后盖内侧、光感缺口与线圈出线槽的方向，右侧为 R7 和 R8 局部对比](Mag55-R8.png)

## 文件下载

| 用途 | 文件 |
|---|---|
| 打印单件 | [后盖 STL](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r8/models/R8_Cover_D55_Coil23x30_ALS.stl) · [在线查看模型](models/R8_Cover_D55_Coil23x30_ALS.stl) |
| 拓竹 A1 | [0.4 mm 喷嘴、黑色 PETG 的 3MF 工程](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r8/print/Mag55-R8-ALS-A1-04-PETG.3mf) |
| 修改结构 | [后盖 STEP](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r8/models/R8_Cover_D55_Coil23x30_ALS.step) · [CadQuery 建模脚本与 R7 基准](design/) |
| 核对装配 | [装配 STEP](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r8/models/Mag55_R8_Assembly.step)，含引磁环、线圈、接收板占位体及示意引线。只打印后盖 |
| 完整下载 | [CAD、打印工程、源码、安装图和离线 3D 预览 ZIP](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r8/Mag55-R8-CAD.zip) · [SHA-256 校验值](SHA256SUMS) |

解压完整包，用浏览器打开 `Mag55-R8-3D.html`。在内侧视图切换「R7 原版」「R8 新版」和「局部放大」即可比较缺口。拖动旋转，滚轮缩放，双击恢复视角。剖面绿色斜纹标出从 R7 去掉的材料。

## 安装方向与间隙

1. **断电后先试合。** 从圆表背面看，让 USB-C 口朝下，挂绳孔在上。定位圈的缺口对准上方光感，下方的宽槽对准线圈引线。保持芯片感光面和挂绳孔之间畅通。
2. 线圈居中放入矩形槽，引线从短边的宽槽折回。把光感细线放在靠缺口一侧的浅槽，避开接缝和引磁环。
3. 沿轴向轻放后盖，不用旋转。检查接缝是否平齐，胶块、焊点和细线有无受压。如果要用力才能合上，先移开后盖检查干涉位置。
4. 确认无干涉后，只在实际接触的胶面粘接，光感缺口留空。引磁环单独安装。合盖后遮住挂绳孔约 5 秒再松开，按[光感测试步骤](../veml7700/#确认光感工作)复查。

![R8 后盖内侧的矩形线圈槽、导线浅槽与定位圈缺口](Mag55-R8-Inner.png)

[分层装配图](Mag55-R8-Layers.png) · [试装示意图](Mag55-R8-Fit.png) · [封闭背面](Mag55-R8-Back.png)

| 部位 | 名义尺寸 |
|---|---|
| 外形与定位圈 | 外径 55 mm，总高 4.10 mm，光面定位圈外径 46.60 mm，内径 44.80 mm |
| 光感缺口 | 中心线左右各 24°，定位圈内沿直线净宽约 18.22 mm |
| 缺口高度 | 距背面 1.96 mm，较原圈顶降低 2.14 mm，较原胶面下沉 0.24 mm |
| 光感导线浅槽 | 深 0.64 mm，槽底保留 1.16 mm，向缺口斜面过渡 |
| 光感与引磁环之间 | 最薄处保留 0.96 mm 塑料 |
| 线圈主槽 | 23.80 × 30.80 × 0.80 mm，原出线口宽 18.40 mm |
| 引磁环 | 外径 55 mm，内径 45 mm，含背胶总厚按 1.00 mm 计算 |

![光感中线剖面，标出定位圈切低区域、导线槽和背面保留厚度](Mag55-R8-Section.png)

**试合时重点检查胶面。** 局部可容纳高出原胶面约 0.24 mm 的胶块，打印误差会进一步影响间隙。模型按已拆除原电池、接收板居中放置计算。模拟胶块和线束在居中、左右各偏转 1° 时与 R8 均无交叠。实际胶层、芯片、焊点和引线高度需以实物为准。粘接强度、温升和无线供电表现仍需实测。

## 打印与建模

A1 工程包含一只后盖。黑色 Generic PETG、0.4 mm 喷嘴、纹理 PEI 板，保持 100% 比例。背面中心贴板，定位圈朝上。层高 0.08 mm，首层 0.20 mm，4 道墙，25% 陀螺填充，支撑仅从热床生成。试切 52 层，预计 4.87 g、41 分 56 秒。冷却后清除引磁环台阶下的支撑。更换机型或材料时请重新切片。

用 Python 3.12、CadQuery 2.8、trimesh 5、NumPy、SciPy、networkx、rtree 和 ezdxf 可以复建。建模坐标中 +X 指向光感，−X 指向线圈出线口。在本目录运行第一行生成模型，输出到 `rebuild`。第二行可选，需要微雪原厂 DXF 和 STP 文件所在的目录。

```sh
python design/Mag55R8.py rebuild
python design/CheckFit.py "/path/to/ESP32-S3-Touch-AMOLED-1.75C-2D3D" rebuild
```

[几何检查](check/geometry.json) · [装配检查](check/fit.json) · [图纸核对](check/drawing.json) · [试切记录](check/slice.json) · [3D 预览检查](check/viewer.json)
