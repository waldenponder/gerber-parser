# Gerber 解析库开发清单

按顺序实现。每项以独立 CTest 用例验收，保留原有 Gerber 和 Excellon 回归测试。

- [x] 1. 宏光圈按曝光顺序进行局部加减。验证圆环、重叠、孤立清除、重新曝光及底图保护。
- [x] 2. 支持增量坐标，显式处理旧指令。验证 FS、G90/G91、缺省轴、严格模式及兼容模式诊断。
- [x] 3. 校验圆弧和离散精度。验证 G74、G75、整圆、退化和半径误差。
- [x] 4. 建立真实文件几何回归。验证样本面积、轮廓、孔洞、包围盒及独立参考图形的异或面积。
- [x] 5. 将解析与布尔合成解耦。验证内存、文件入口、延迟合成、重复合成和原有接口兼容性。
- [x] 6. 保留原始几何、光圈参数和 Feature ID。验证原始线弧、单位、来源、包围盒与标识稳定性。
- [x] 7. 保存 Gerber X2 属性。验证 TF、TA、TO、TD 的作用域、继承、删除、编码和异常输入。
- [x] 8. 扩展 Excellon 兼容性。覆盖 R 重复钻孔、外部刀具表与坐标格式、PTH/NPTH、层对、厂商写法及刀具半径补偿，验证位置、尺寸、异常输入和延迟合成。
- [x] 9. 支持整体负片和板框。验证外部板框、内槽、独立岛、从轮廓提取板框、极性顺序、边界缺失及重算。
- [x] 10. 并行读取和几何性能优化。验证并发结果和顺序、错误定位、进度与取消，比较拼板及重复几何优化前后结果和耗时。

## 自动化验收

| 序号 | CTest 名称 | 主要断言 |
| --- | --- | --- |
| 1 | `Gerber.Macro` | 外径 4 mm、内径 2 mm 的圆环面积约 9.425 mm²，含两条轮廓。4 号轮廓的曝光可以由变量指定。 |
| 2 | `Gerber.Coordinates` | 绝对与增量模式切换后保持缺省轴，旧变换按模式报错或带行号警告。 |
| 3 | `Gerber.Arcs` | G74 同点不画圆，G75 同点画整圆。检查弦误差、顺逆方向、端点与半径过渡。 |
| 4 | `Gerber.Geometry.*` | 23 个文件逐一比较轮廓数、负向孔洞数、面积及四个边界值。 |
| 5 | `Gerber.Deferred` | 文件和内存两种入口，区分未合成与合成空图，编辑后重新合成，延迟模式拒绝非法 SR。 |
| 6 | `Gerber.Features` | 保留线弧、角度、尺寸、原始宏表达式、源行号及文档内唯一 ID，检查含 AB 旋转的边界。 |
| 7 | `Gerber.X2` | 文件、光圈、区域与对象属性，含 TD、注释写法、转义、多字段、跨网络连续走线及非法输入。 |
| 8 | `Excellon.Compatibility`、`Excellon.Compensation` | 外部刀具、格式冲突、追加孔数、镀孔与层对、直线与圆弧补偿、内外角及重算。 |
| 9 | `Gerber.Negative` | 整体负片差集、板内裁切、开槽、多岛、乱序线段、端点容差、零宽轮廓及非法边界。 |
| 10 | `Gerber.Batch`、`Gerber.Composition` | 混合批量读取、顺序、故障隔离、取消、回调异常。拼板对照手工展开，局部布尔运算对照全图异或。 |

在 VS x64 开发者终端从仓库根目录运行。默认测试包含全部文件。可单独选择几何组或快速组。

```powershell
cmake --preset default
cmake --build --preset default
ctest --preset default -j 3
ctest --preset default -L geometry
ctest --preset default -LE geometry
```

[geometry.cmake](../tests/TestGerberParser/geometry.cmake) 保存 Clipper2 2.0.1、默认精度下的回归快照。这些快照用来发现后续行为变化。另有四个文件使用独立构造的高精度圆形参考做布尔异或，分别为 `2301115633lg.dat`、`blend2d_unit_inches.gbr`、`blend2d_unit_positive.gbr` 和 `blend2d_unit_steprepeat.gbr`。其余文件没有独立 CAM 参考。调整基准前先确认差异来源，尤其是孔洞数变化。

## 查看器接入

```cpp
#include "GerberDocument.h"

gerber::ParseOptions options;
options.autoCompose = false;
options.toleranceMm = 0.002;
auto doc = gerber::GerberDocument::read("board.gtl", options);
for (const auto &layer : doc.layers)
    for (const auto &feature : layer.features)
    {
        auto box = doc.featureBounds(layer, feature);
        const auto &aperture = doc.apertureAttributes(feature);
        auto net = feature.attributes.find(".N");
        // Use box, aperture, net and feature.segments for selection and inspection.
    }
doc.compose();
```

- `autoCompose` 默认为 `true`。关闭后仍会生成光圈轮廓、图元和离散路径，跳过整板布尔合成。`composed` 表示是否已执行合成，直接修改成员不会自动清除此标志。
- `segments`、光圈尺寸与宏参数保留导入时的信息。合成读取 `paths`、`position`、`footprint` 和图层变换。编辑后调用 `compose()`。坐标与尺寸为纳米，原始宏参数保持源文件数值。
- 每个 ID 标识展开前的源图元，重算不改变 ID。多个拼板副本或块实例需要由调用方结合实例路径区分。`featureBounds` 按当前离散几何在本层坐标下计算，未展开 SR，块光圈可能返回较宽的保守边界。
- 默认 `ParseMode::Strict` 拒绝不支持的旧图像变换。显式选择 `ParseMode::Compatible` 会跳过相关变换并记录警告。未知指令及非法圆弧仍会失败。IPNEG 可先延迟读取，合成时必须提供板框。弧起终半径差上限为本库选取的 0.005 mm，独立于离散容差。
- X2 按 [Ucamco Gerber 规范](https://www.ucamco.com/en/gerber/downloads) 的属性作用域保存字段。文件属性见 `fileAttributes`，对象属性见 `feature.attributes`，区域及普通图元统一通过 `apertureAttributes(feature)` 读取光圈属性。保留自定义字段，不对每个标准属性执行专用语义校验。`.FilePolarity` 仅作为元数据保存。

## 第 8 项 · Excellon 兼容性

```cpp
#include "ExcellonParser.h"

gerber::DrillParseOptions drill;
drill.inches = false;
drill.format = {2, 4};
drill.leadingZerosPresent = true;
drill.externalTools = gerber::ExcellonParser::readToolTable("legacy.tools");
auto holes = gerber::ExcellonParser::read("legacy.drl", drill);
```

- 显式配置用于补充文件缺失的参数。文件和配置冲突时会报错。外部刀具表使用 Excellon 单位声明和 T/C 行，返回纳米直径。LZ 表示保留前导零。
- R 的次数表示在上一个孔之外追加的孔数，X/Y 是各孔的相对间距。原始钻孔和重复孔都保存在 `cuts`。
- `plating` 和 `toolPlating` 表示文件与刀具的镀孔类型，`startLayer` 和 `endLayer` 保留起止层顺序。无可靠声明时用 Unknown 或 0。示例覆盖 KiCad 风格的 FORMAT、TF/TA/TD 注释、TYPE 和 LAYER_PAIR。
- G41/G42 沿运动方向向左或向右偏置，G40 关闭。请在 G00 定位后、M15 之前单行设置。默认偏置取刀具半径，`compensationRadii[刀号]` 可用纳米值覆盖。原始路径保留在 `cuts`，`removed` 是二维扫掠结果。补偿导致圆弧塌缩、反向折返或内角无法相接时会报错。不模拟控制器寄存器、自动引入引出和切削深度。
- [四份测试输入](../tests/test_data/excellon) 为本次编写的样本，不能代表所有厂商输出。

## 第 9 项 · 板框与负片

```cpp
gerber::ParseOptions lazy;
lazy.autoCompose = false;
auto outline = gerber::GerberDocument::read("profile.gbr", lazy);
auto layer = gerber::GerberDocument::read("plane.gbr", lazy);
layer.compose(outline.boardOutline());
```

也可在读取前将纳米轮廓传给 `ParseOptions::boardBoundary`。板框采用奇偶规则处理嵌套内槽和独立岛。外部多边形可省略末尾重复起点。正片与板框求交，IPNEG 在完成局部曝光后从板框中减掉图形。无参数重算复用已设置的边界。

`boardOutline()` 从专用正片轮廓层的中心线或闭合区域提取板框，支持反向拼接、离散圆弧、零宽线和 SR。不会把焊盘闪光、块闪光或清除层猜成板框。默认严格闭合，允许显式传入纳米容差，只有唯一匹配的悬空端点可以连接。例子中 `2301115633.rout` 的间隙约 955 nm，传入 900 会失败，传入 1000 可提取 91 条轮廓。

## 第 10 项 · 批量解析与性能

链接 `Gerber::Batch`，按文件内容明确指定读取器。仓库中部分 .dat 和 .rout 实际是 Gerber。

```cpp
#include "BatchParser.h"

gerber::BatchOptions opts;
opts.maxWorkers = 3;
opts.cancel = std::make_shared<std::atomic_bool>(false);
opts.progress = [](std::size_t done, std::size_t total) { /* post to UI */ };
auto task = gerber::BatchParser::readAsync({
    {"top.gtl", gerber::ParseOptions{}},
    {"holes.drl", gerber::DrillParseOptions{}}
}, opts);
auto files = task.get();
```

同步入口为 `BatchParser::read`。按输入顺序检查每个结果的 `status`、`error` 和 `document`。默认并发数最多为 8。进度回调在工作线程串行执行。调用 `opts.cancel->store(true)` 后不再领取新文件，已开始的文件继续完成。回调抛出的异常在工作线程结束后传播。异步任务结束前应保持回调捕获对象有效。

SR 仅在一次合成中复用局部几何。块光圈逐次重放，保留清除顺序。后续曝光通过包围盒索引筛出潜在相交轮廓，避免对远处轮廓反复执行布尔运算。

### 本机验证

VS 2026 x64、Clipper2 2.0.1，Release 和 Debug 均通过 36 项测试。下表为 Release 串行运行三轮的 `compose()` 中位耗时，不包括读取。优化前使用第 7 项完成后的版本。原有 23 个文件几何基准未调整。

| 文件 | 优化前 | 优化后 | 耗时下降 |
| --- | ---: | ---: | ---: |
| 2301113987-c-gtl | 3.146 s | 2.589 s | 17.7% |
| 2301115633-lg-gtl | 5.434 s | 3.320 s | 38.9% |
| P20230731.gtl | 4.106 s | 1.786 s | 56.5% |

另一次运行包含三个文件的读取和合成，串行 8.15 s，三路批量 3.48 s。两者输出路径逐点一致。耗时受机器和负载影响，基准程序只对几何一致性作断言。以下命令使用默认构建目录。

```powershell
cmake --build --preset default --target GerberBenchmark
.\build\GerberBenchmark.exe
```
