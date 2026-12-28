# Mag55 R7 · 矩形线圈胶粘后盖

[对比四款后盖](../) · [R5 螺纹版](../mag55-r5/) · [R6 圆形线圈版](../mag55-r6/) · [R8 光感避让版](../mag55-r8/)

微雪 ESP32-S3-Touch-AMOLED-1.75C 的无螺纹后盖，适配 **23 × 30 mm 矩形线圈**。沿用 R6 的定位圈和外侧环槽，内侧改用矩形槽，线圈引线从短边折回。

![R7 后盖内侧和走线槽](Mag55-R7-Inner.png)

## 文件下载

| 用途 | 文件 |
| --- | --- |
| 打印后盖 | [单件 STL](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r7/models/R7_Cover_D55_Coil23x30.stl) · [在线预览](models/R7_Cover_D55_Coil23x30.stl) · [拓竹 A1 可编辑 3MF](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r7/print/Mag55-R7-23x30-A1-04-PETG.3mf) |
| 修改结构 | [单件 STEP](models/R7_Cover_D55_Coil23x30.step) · [CadQuery 源文件和建模基准](design/) |
| 查看装配 | [装配 STEP](models/Mag55_R7_Assembly.step)，包含后盖、引磁环、线圈及接收板占位体、示意引线，仅供查看 |
| 完整下载 | [模型、源码、3MF 和离线 3D 预览 ZIP](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r7/Mag55-R7-CAD.zip) · [SHA-256 校验值](SHA256SUMS) |

解压后用浏览器打开 `Mag55-R7-3D.html`，拖动模型可旋转查看，左右箭头切换视图。

## 安装

1. 断电后，把 23 × 30 mm 线圈居中放入矩形槽，铜面靠近后盖，隔磁片朝向接收板。
2. 两根引线从短边宽口折回。15 × 18 mm 接收板居中叠放在隔磁片上，15 mm 边与线圈的 23 mm 边平行，元件朝主板。给焊点留出空间。
3. 沿轴向合盖试装，检查引线是否平放、接收板是否顶住主板、USB 盖和按键能否正常活动。确认无干涉后，在中框实际接触的环形平面上粘接。

![R7 整机分层、走线和合盖示意](../Mag55-R7-Assembly.png)

[后盖与接收板分层大图](Mag55-R7-Layers.png) · [查看安装后的四个角度](../Mag55-Installed.png)

图中接收板元件、极性标记和走线仅为示意。实际接线请以所用接收板的资料为准。

![R7 试装视图](Mag55-R7-Fit.png)

| 部位 | 名义尺寸 |
| --- | --- |
| 后盖 | 外径 55 mm，总高 4.10 mm，接缝到背面 2.20 mm |
| 光面定位圈 | 外径 46.60 mm，内径 44.80 mm，高 1.90 mm，入口倒角 0.20 mm |
| 环形台面 | 径向宽 1.20 mm，实际粘接宽度取决于中框接触面 |
| 线圈主槽 | 23.80 × 30.80 mm，深 0.80 mm，内角 R0.60 mm |
| 短边出线口 | 宽 18.40 mm，超出主槽 4.40 mm |
| 引线下沉区 | 17.60 × 10.80 mm，额外下沉 0.20 mm |
| 外侧引磁环 | 外径 55 mm，内径 45 mm，含背胶总厚按 1.00 mm 计算 |

本模型按**拆除原电池后的空间**设计。线圈含隔磁片厚 0.80 mm，接收板含元件厚 1.90 mm，两层胶分别厚 0.10 和 0.15 mm。这些都是设计假设。按原厂 STEP 估算，接收板上方余量约 0.55 mm，实物焊点、走线和打印误差都可能占用这些空间。原厂图纸缺少中框内螺纹最小通径，请先试合再涂胶。粘接强度、温升与供电能力需独立验证。

![R7 后盖截面](Mag55-R7-Section.png)

## 打印与复建

拓竹 A1、0.4 mm 喷嘴、黑色 Generic PETG、纹理 PEI 板。中心凸台贴板，定位圈朝上。保持 100% 比例，层高 0.08 mm、首层 0.20 mm、4 道墙、25% 陀螺填充，支撑仅从热床生成。试切 52 层，预计约 42 分钟、4.98 g。冷却后清除背面环槽下的支撑，再单独安装引磁环。

使用 Python 3.12、CadQuery 2.8.0、trimesh 5.2.5、NumPy、SciPy、networkx、rtree 和 ezdxf。在本目录执行第一行可生成模型。第二行是可选的装配核验，需自行准备微雪原厂 DXF 和 STP 所在目录。

```sh
python design/Mag55R7.py rebuild
python design/CheckFit.py "/path/to/ESP32-S3-Touch-AMOLED-1.75C-2D3D" rebuild
```

[几何检查](check/geometry.json) · [装配检查](check/fit.json) · [图纸核对](check/drawing.json) · [试切记录](check/slice.json)
