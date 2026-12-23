# Tanner L-Edit Macro Scripts

## Introduction

Welcome to the Tanner L-Edit Macro Scripts repository! This collection of Macro scripts is designed to enhance the functionality of Tanner L-Edit, providing improved precision and efficiency in your layout design tasks. The scripts included in this project focus on enhancing Object alignment, array operations, Object rotation/mirroring, drawing regular polygons, and creating special structures such as rounded corners.

## Features

### 1. Object Alignment

Achieve more accurate Object alignment with the help of specialized Macro scripts. These scripts are tailored to enhance the precision of your layout design.

### 2. Array Operations

Facilitate the creation of arrays with ease using our Macro scripts. Currently, the supported array types include hexagonal arrays, circular arrays, and unidirectional arrays.

### 3. Object Rotation/Mirroring

Customize Object rotation and mirroring with specified rotation centers and mirror lines. These scripts provide flexibility in transforming your layout elements.

### 4. Regular Polygon Drawing

Effortlessly draw regular polygons, including inscribed regular polygons and polygons with specified side lengths. These scripts simplify the process of incorporating geometric shapes into your design.

### 5. Special Structure Drawing

Create special structures in your layout, including rounded corners. These scripts add versatility to your design capabilities, allowing you to implement unique and intricate features.

## Usage

See the [macro handbook](HANDBOOK.md) for operating steps, parameter defaults, and examples for every command.

1. Clone this repository to your local machine.
2. Copy the desired Macro script from the repository into your Tanner L-Edit environment.
3. Follow the specific instructions provided within each script for seamless integration and utilization.

### Macro source files

| File | Commands |
| --- | --- |
| Ledit_AlignmentMacros.c | Selection alignment |
| Ledit_ArrayMacros.c | Arrays, rotations, and mirrors |
| Ledit_ObjectEditingMacros.c | Editing, scaling, and route placement |
| Ledit_RegularShapeMacros.c | Regular polygons and ellipses |
| Ledit_ShapeCenterMacros.c | Circle placement at the selection center |
| Ledit_ShapeConversionMacros.c | Shape conversion and corner rounding |
| Ledit_ContourMacros.c | Contours and tangent rings |

**Experimental AH quarter** — Load `Ledit_ContourMacros.c` with its headers and run `Build_AH_Quarter`. This pure UPI command creates new cells in the current design. See [inputs, output cells and limitations](HANDBOOK.md#build_ah_quarter).

Update the script paths in L-Edit's UPI Macro Files settings after renaming. The regular boundary and alignment commands now open a mode picker. For corner rounding, load Ledit_ShapeConversionMacros.c from the current checkout. The updated dialog reads **Round corners - select result, report crescent radius (10 nm)**.

### Undoing a macro

Run **Undo_Last_Macro** from the macro list to reverse the most recent editing macro in the current Cell. Run it again to undo earlier macro edits in reverse order. Each step removes the geometry that run created and restores objects the run changed or deleted. Cancelled commands, selection-only commands, and runs with no changes leave the history intact. This command is separate from native Ctrl+Z.

Undo checks affected geometry, properties, and layers before applying changes. If an undo target was edited or removed in the meantime, the command stops and reports the conflict. Original objects needed for restoration are copied into a hidden `LeditUndo_*` backup Cell in the design. Each backup is kept until its step is successfully undone. An empty helper layer can remain after undoing a boundary. Objects that cannot be backed up are skipped before the macro edits or deletes them.

### Boundary, alignment, and circle placement commands

- **Draw_Regular_Boundary** offers circular and rounded hexagonal contours for edge circles from a regular array. Set **Draw helper circles (0 or 1)** to **1** to draw construction circles on a separate layer. Use **Select_Boundary_Circles** to select edge circles from a honeycomb layout.
- **Draw_Arbitrary_Circle_Boundary** grows each selected circle by the specified distance from its edge. It adds a concave arc tangent to two grown circles when the requested smoothing radius fits. An exposed arc can also join two disks backed by a chain of overlapping grown disks. Gaps that cannot be bridged remain open for manual editing. The original circles are kept.
- **Align_Selection** offers left, right, bottom, top, and center alignment.
- **Route_Circle** offers inside tangency, centers on the boundary, and outside tangency. Spacing is measured along the route followed by the centers. Positions that cannot fit on the requested side are skipped.

### Conversion and rounding macros

Load the desired .c scripts in L-Edit's UPI Macro Files settings. Keep ldata.h and the Ledit_*.h helper headers beside the scripts.

- **Round_Selected_Corners** converts selected rectangles, polygons, circles, wires, circular sectors, and annular sectors into rounded polygons on the chosen output layer. The sources are kept. The output is checked on the design grid for at least 10 nm between consecutive points, including the closing edge. Re-running the macro with a different radius recalculates fillets from the source contour stored with new results. For older results it can recover sampled circular fillets that still have straight tangent edges. Nearby corners can be merged. For circular crescents and corners on sampled curves, the macro fits a circle tangent to both sides of the corner and reports the smallest radius used on those corners. The new polygons are selected after the macro runs. Shapes with holes or contours that cannot be rounded at this spacing are reported and skipped.
- **Approximate_Circle** offers equal-area, inscribed, and enclosing circles. The original shapes are kept. The legacy menu also exposes the Sample alias.
- **Conversion_To_Rounded_Hexagon** displays the automatic radius in the dialog title. Enter -1 to use each source circle's radius divided by 3.7, or enter a corner radius in micrometres.
- Commands that create results for individual objects offer **Use each object's source layer** in addition to an explicit output layer. Arrays inside a boundary use the repeated circle's layer in this mode. Unwritable source layers are skipped and reported. Drawing without a source and generating one shared contour or center still use an explicit layer. The current layer remains the default when writable.

## Contributions

Contributions to this project are welcome! If you have ideas for additional features, improvements, or bug fixes, please feel free to submit a pull request.

## Disclaimer

Please note that these Macro scripts are currently in development, and additional features may be added over time. Always ensure compatibility with your specific version of Tanner L-Edit before integrating the scripts into your workflow.

Thank you for choosing our Tanner L-Edit Macro Scripts. We hope they enhance your layout design experience! If you have any questions or issues, feel free to open an [issue](https://github.com/muyeyifeng/Ledit_Marco/issues) on GitHub. Happy designing!




# Tanner L-Edit Macro Scripts（Tanner L-Edit Marco脚本）

## 简介

欢迎来到Tanner L-Edit Marco脚本仓库！这个Marco脚本的集合旨在增强Tanner L-Edit的功能，提供更精确和高效的布局设计任务。本项目包含的脚本主要用于优化对象对齐、阵列操作、对象旋转/镜像、绘制正多边形以及创建特殊结构（如圆角）等功能。

## 特性

### 1. 对象对齐

通过专用的Marco脚本实现更精准的对象对齐，提高布局设计的精度。

### 2. 阵列操作

使用我们的Marco脚本轻松创建阵列。目前支持的阵列类型包括蜂窝状阵列、环形阵列和单向阵列。

### 3. 对象旋转/镜像

使用指定的旋转中心和镜像线自定义对象的旋转和镜像效果。这些脚本为您的布局元素转换提供了灵活性。

### 4. 正多边形绘制

轻松绘制正多边形，包括内切正多边形和指定边长的正多边形。这些脚本简化了将几何形状纳入设计的过程。

### 5. 特殊结构绘制

创建布局中的特殊结构，包括圆角等。这些脚本为您的设计提供了多样性，使您能够实现独特而复杂的特征。

## 使用方法

每个宏的操作步骤、参数默认值、适用情景和示例见[宏操作手册](HANDBOOK.md)。

1. 将此仓库克隆到您的本地机器。
2. 从仓库中复制所需的Marco脚本到您的Tanner L-Edit环境中。
3. 按照每个脚本提供的具体说明，轻松集成和使用。

### 撤销宏操作

在宏列表运行 **Undo_Last_Macro**，可撤销当前 Cell 中最近一次宏编辑。重复运行可以按倒序逐次撤销。每次撤销会删除对应宏创建的图形，并恢复被修改或删除的对象。取消、只改选区或实际没有改动的宏会保留现有撤销记录。此命令独立于原生 Ctrl+Z。

撤销前会检查相关对象的几何、属性和图层。如果之后手工修改或删除了相关对象，宏会提示冲突并停止。需要恢复的原对象保存在设计内隐藏的 `LeditUndo_*` 备份 Cell 中，对应步骤撤销成功后会清理。撤销边界后可能留有空辅助图层。无法备份的对象会在修改或删除前跳过。

### 边界、对齐与沿路径布圆

- **Draw_Regular_Boundary** 可选择圆形或圆角六边形边界，沿用规则蜂窝排布的边缘圆作为基准。将 **Draw helper circles (0 or 1)** 设为 **1** 可在独立图层绘制辅助圆，默认 **0**。仍可用 **Select_Boundary_Circles** 选择边缘圆。
- **Draw_Arbitrary_Circle_Boundary** 按指定距离扩张各选中圆，再用指定半径的圆弧对可行的凹角做相切过渡。若缺口内侧已有相互重叠的扩张圆形成支撑，可只补外侧圆弧。无法闭合的缺口保留供手工处理，原圆保留。
- **Align_Selection** 可选择左对齐、右对齐、底部对齐、顶部对齐或居中对齐。
- **Route_Circle** 可选择内侧相切、圆心在边界上或外侧相切。间距按圆心经过的路径测量，无法在指定侧放下完整圆的位置会跳过。

### 合并菜单与 Cell 工具

默认 25 个入口。使用 `Scale_Selection` 按各自源层缩放或指定统一图层，`Inspect_Layout` 定位最小图形和微小折角，`Cell_Hierarchy` 查询父 Cell 或预览层级编号。实例可参与对齐、缩放、直线阵列和径向复制，单个实例还可旋转和镜像。蜂窝与同心环填充可选择种子圆和 Instance，按嵌套实例中实际的多边形和矩形轮廓筛选圆心，保留原 Cell 层级。详见[操作手册](HANDBOOK.md)。两个菜单均采用新名称，原快捷键请重新绑定。使用 39 项独立入口时，可在 `Ledit_MacroUndo.h` 将 `LEDIT_LEGACY_MENU` 设为 1。

### 图形转换与圆角宏

在 L-Edit 的 UPI Macro Files 设置中更新宏文件路径。圆角功能使用当前工作目录中的 Ledit_ShapeConversionMacros.c。请将 ldata.h 和 Ledit_*.h 辅助头文件与脚本放在同一目录。新版圆角窗口标题为 **Round corners - select result, report crescent radius (10 nm)**。

- **Export_Polygon_Points** 将选中多边形的原始点、曲边、坐标单位和圆角计算轮廓显示在 L-Edit 文本窗口中，可复制或另存为 TXT。也可选择导出到 `%TEMP%`，并附上失败时的圆角半径。
- **Round_Selected_Corners** 支持处理矩形、多边形、圆、线宽路径（Wire）、扇形和环形扇区。它保留原图形，并在目标图层新建多边形。输出会按设计坐标网格检查，闭合边在内的相邻顶点间距至少为 10 nm。新结果会保存圆角前的轮廓，再运行时可按不同半径重新计算。旧结果若保留了圆弧两侧的直线切边，宏会尝试恢复尖角。宏按输入半径检查内切圆能否沿外轮廓滚动，发现残留凸角时会尝试跨过短边重新寻找切点。检查允许网格取整及圆弧离散误差，将同一段圆弧上的连续接触视作一次接触。无法满足请求半径时会跳过该图形。执行后会选中新生成的多边形。整圆环等带孔形状，以及无法满足点距和圆滑度的轮廓，会跳过并提示。
- **Approximate_Circle** 可选择等面积圆、内切圆或外切圆，保留原图形。兼容菜单中保留旧的 Sample 别名。
- **Conversion_To_Rounded_Hexagon** 在标题中显示自动圆角半径。输入 -1 时按每个圆的半径除以 3.7 计算，也可以输入明确的圆角半径（微米）。
- 逐个对象生成结果的宏可选择 **Use each object's source layer**，也可指定一个统一的输出层。图形内阵列使用被复制圆的图层。源图层不可写时会跳过该对象并提示。直接绘图或根据多个对象生成共享边界、中心时使用指定图层。当前图层可写时仍默认选中。

## 贡献

欢迎对这个项目进行贡献！如果您有关于额外功能、改进或错误修复的想法，请随时提交拉取请求。

## 免责声明

请注意，这些Marco脚本目前仍在开发中，随着时间的推移可能会添加更多功能。在将脚本集成到工作流程之前，请始终确保其与您的具体版本的Tanner L-Edit兼容。

感谢选择我们的Tanner L-Edit Marco脚本。希望它们能够提升您的布局设计体验！如果有任何问题或疑虑，请随时在GitHub上提出 [issue](https://github.com/muyeyifeng/Ledit_Marco/issues)。祝设计愉快！
