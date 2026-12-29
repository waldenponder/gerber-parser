# Gerber 与 Excellon 二维解析库

本分支保留上游 MIT 许可证与提交历史。构建说明和支持范围见 [README](README.md)。本库只输出几何数据，显示和出图由调用方负责。原始工程说明见 [上游文档](docs/upstream-README_zh.md)。

在 VS x64 开发者终端中准备相邻目录 Clipper2 2.0.1，执行以下命令。

    cmake --preset default
    cmake --build --preset default
    ctest --preset default

也可在配置时使用 -DCLIPPER2_ROOT=路径。通过 add_subdirectory 引入后，链接 Gerber::Parser 和 Gerber::Excellon。文档使用 gerber 命名空间，坐标单位为纳米。

## 解析和测试

十项实现和对应测试见 [Gerber-TODO.md](docs/Gerber-TODO.md)。默认仍然自动合成。查看器可以在读取时设置 `gerber::ParseOptions::autoCompose` 为 `false`，直接使用图元和 X2 属性，按需调用 `compose()`。Excellon 提供同样的 `gerber::DrillParseOptions`。

板框文件可通过 `boardOutline()` 提取闭合轮廓。将结果传给 `compose(boundary)`，正片裁切到板内，IPNEG 负片从板框中扣除曝光图形。批量导入可链接 `Gerber::Batch`，混合读取 Gerber 和 Excellon，调用方法见开发清单第 8～10 项。

默认严格模式拒绝无法应用的旧式图像变换。兼容模式会在 `warnings` 中记录跳过的指令和行号，测量前应检查这些警告。
