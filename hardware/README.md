# Mag55 磁吸后盖

适用于微雪 ESP32-S3-Touch-AMOLED-1.75C。四款后盖外径均为 **55 mm**。按线圈形状、合盖方式和光感所需空间选型。图为黑色 PETG 效果渲染。

> **加装自动亮度前**，请先查看 [VEML7700-TR 接线图和电容接法](veml7700/) 与 [后盖避让示意](veml7700/#安装朝向)。光线从表壳挂绳孔进入。合盖前要给传感器、焊点和引线留出空间。

## 选型与下载

使用 23 × 30 mm 矩形线圈并在挂绳孔内安装感光芯片时，优先选 **[R8 光感避让版](mag55-r8/)**。R6、R7、R8 都能沿轴向直接合盖，已经焊好的引线无需扭转。

| 版本 | 线圈外形 | 后盖固定方式 | 文件与说明 |
| --- | --- | --- | --- |
| **R5** | Ø30 mm 圆形 | Ø48 mm 右旋螺纹，螺距 0.80 mm | [R5 使用说明](mag55-r5/) · [STL](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r5/models/R5_Cover_D55_THREAD48.stl) · [STEP](mag55-r5/models/R5_Cover_D55_THREAD48.step) · [3MF](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r5/print/Mag55-R5-A1-04-PETG.3mf) · [完整包](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r5/Mag55-R5-CAD.zip) |
| **R6** | Ø30 mm 圆形 | Ø46.60 mm 光面定位圈，胶粘 | [R6 使用说明](mag55-r6/) · [STL](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r6/models/R6_Cover_D55_Slip46p6.stl) · [STEP](mag55-r6/models/R6_Cover_D55_Slip46p6.step) · [3MF](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r6/print/Mag55-R6-A1-04-PETG.3mf) · [完整包](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r6/Mag55-R6-CAD.zip) |
| **R7** | 23 × 30 mm 矩形 | 同 R6，短边加宽出线口 | [R7 使用说明](mag55-r7/) · [STL](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r7/models/R7_Cover_D55_Coil23x30.stl) · [STEP](mag55-r7/models/R7_Cover_D55_Coil23x30.step) · [3MF](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r7/print/Mag55-R7-23x30-A1-04-PETG.3mf) · [完整包](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r7/Mag55-R7-CAD.zip) |
| **R8** | 23 × 30 mm 矩形 | 胶粘，定位圈留出光感缺口，内侧增设导线浅槽 | [R8 使用说明](mag55-r8/) · [STL](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r8/models/R8_Cover_D55_Coil23x30_ALS.stl) · [STEP](mag55-r8/models/R8_Cover_D55_Coil23x30_ALS.step) · [3MF](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r8/print/Mag55-R8-ALS-A1-04-PETG.3mf) · [完整包](https://github.com/wangliusen/TeslaDial-175C/raw/refs/heads/main/hardware/mag55-r8/Mag55-R8-CAD.zip) |

- **打印**可用单件 STL，或用 Bambu Studio 打开拓竹 A1 的 3MF 工程。只打印后盖，引磁环单独准备。其他机型请重新切片。
- **改造**可用单件 STEP，或从各版的 `design` 目录运行 CadQuery 脚本。完整包还包括装配 STEP、校核记录及离线 3D 预览。解压后在浏览器中打开对应的 `Mag55-R*-3D.html`，可旋转查看。
- **试装**按移除原电池后的空间设计。线圈含隔磁片按 0.80 mm、接收板含元件按 1.90 mm 估算。装配前请实测组件和焊点高度，先试合，确认线材没有被夹住，USB 盖和按键活动正常。静态模型无法验证实际粘接强度、温升和无线供电表现。

## 内侧结构对比

R8 从 R7 的定位圈上去掉一段，给挂绳孔内侧的芯片、焊点和线束留空。后盖的外形、引磁环和矩形线圈槽沿用 R7。实物如果顶住，先检查胶块和焊点高度。

[![R8 内侧缺口和原出线口方向，右侧对比 R7 与 R8](mag55-r8/Mag55-R8.png)](mag55-r8/)

![R5、R6 和 R7 内侧、螺纹和走线槽对比](Mag55-R5-R6-R7.png)

## 装到圆表上

四款后盖共用相同的弧形外沿和引磁环槽。按模型计算，从屏幕到背面约 14.55 mm，未计中框和后盖之间额外的粘接厚度。下图展示正背面、USB 盖和按键侧的接缝，中框、按键和接口仅作外观示意。

![Mag55 装配后的正背面与两侧接缝](Mag55-Installed.png)

[R7 矩形线圈的分层与走线示意](Mag55-R7-Assembly.png) · [R7 安装步骤](mag55-r7/) · [R8 安装方向与间隙](mag55-r8/#安装方向与间隙)

## 引磁环安装

四款共用同一种外侧台阶。引磁环外径 55 mm、内径 45 mm，靠 Ø44.80 mm 的中心凸台定位。台阶深 1.00 mm，按**金属环与压实后背胶的总厚度**计算。先放入环确认齐平，再居中粘牢。如果金属环本身已有 1.00 mm 厚，加胶后会高出背面。

![引磁环分解与粘合后的背面效果](Mag55-Ring.png)

[返回 TeslaDial 1.75C](../)
