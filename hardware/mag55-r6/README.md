# Mag55 R6 · 圆形线圈胶粘后盖

[对比四款后盖](../) · [R5 螺纹版](../mag55-r5/) · [R7 矩形线圈版](../mag55-r7/) · [R8 光感避让版](../mag55-r8/)

微雪 ESP32-S3-Touch-AMOLED-1.75C 的无螺纹后盖，适配 **Ø30 mm 圆形线圈**。保持 R5 的圆形线圈槽和走线槽。光面定位圈用来对中，合盖时不用旋转引线。

![R6 后盖内侧和走线槽](Mag55-R6-Inner.png)

## 文件下载

| 用途 | 文件 |
| --- | --- |
| 打印后盖 | [单件 STL](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r6/models/R6_Cover_D55_Slip46p6.stl) · [在线预览](models/R6_Cover_D55_Slip46p6.stl) · [拓竹 A1 可编辑 3MF](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r6/print/Mag55-R6-A1-04-PETG.3mf) |
| 修改结构 | [单件 STEP](models/R6_Cover_D55_Slip46p6.step) · [CadQuery 源文件和建模基准](design/) |
| 查看装配 | [装配 STEP](models/Mag55_R6_Assembly.step)，包含后盖和引磁环，仅供查看 |
| 完整下载 | [模型、源码、3MF 和离线 3D 预览 ZIP](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r6/Mag55-R6-CAD.zip) · [SHA-256 校验值](SHA256SUMS) |

解压后用浏览器打开 `Mag55-R6-3D.html`，拖动模型可旋转查看，左右箭头切换视图。

## 安装

1. 断电后，把 Ø30 mm 线圈居中放入圆槽，两根引线对准走线槽。
2. 接收板按 18 × 15 mm 估算，放置时给焊点和导线留出空间。
3. 将定位圈对准中框直放，先试合。确认接缝均匀、引线不受挤压、USB 盖和按键能正常活动，再在中框实际接触的环形平面上粘接。

![R6 试装视图](Mag55-R6-Fit.png)

[查看装好后盖的正面、背面和侧面](../Mag55-Installed.png)

| 部位 | 名义尺寸 |
| --- | --- |
| 后盖 | 外径 55 mm，总高 4.10 mm，接缝到背面 2.20 mm |
| 光面定位圈 | 外径 46.60 mm，内径 44.80 mm，高 1.90 mm，入口倒角 0.20 mm |
| 环形台面 | 径向宽 1.20 mm，实际粘接宽度取决于中框接触面 |
| 线圈外形 | Ø30 mm 圆形 |
| 外侧引磁环 | 外径 55 mm，内径 45 mm，含背胶总厚按 1.00 mm 计算 |

本模型按**拆除原电池后的空间**设计。线圈含隔磁片厚 0.80 mm，接收板含元件厚 1.90 mm，两层胶分别厚 0.10 和 0.15 mm。这些都是设计假设。按原厂 STEP 估算，接收板上方余量约 0.55 mm，实物焊点、走线和打印误差都可能占用这些空间。原厂图纸缺少中框内螺纹最小通径，请先试合再涂胶。粘接强度、温升与供电能力需独立验证。

![R6 后盖截面](Mag55-R6-Section.png)

## 打印与复建

拓竹 A1、0.4 mm 喷嘴、黑色 Generic PETG、纹理 PEI 板。中心凸台贴板，定位圈朝上。保持 100% 比例，层高 0.08 mm、首层 0.20 mm、4 道墙、25% 陀螺填充，支撑仅从热床生成。试切 52 层，预计约 42 分钟、4.98 g。冷却后清除背面环槽下的支撑，再单独安装引磁环。

使用 Python 3.12、CadQuery 2.8.0、trimesh 5.2.5、NumPy、SciPy、networkx、rtree 和 ezdxf。在本目录执行第一行可生成模型。第二行是可选的装配核验，需自行准备微雪原厂 DXF 和 STP 所在目录。

```sh
python design/Mag55R6.py rebuild
python design/CheckFit.py "/path/to/ESP32-S3-Touch-AMOLED-1.75C-2D3D" rebuild
```

[几何检查](check/geometry.json) · [装配检查](check/fit.json) · [图纸核对](check/drawing.json) · [试切记录](check/slice.json)
