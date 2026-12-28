# Gerber 与 Excellon 二维解析库

本分支保留上游 MIT 许可证与提交历史。构建说明和支持范围见 [README](README.md)。原始 Blend2D 渲染工程的说明保存在 [上游文档](docs/upstream-README_zh.md)。

在 VS x64 开发者终端中准备相邻目录 Clipper2 2.0.1，执行以下命令。

    cmake --preset default
    cmake --build --preset default
    ctest --preset default

也可在配置时使用 -DCLIPPER2_ROOT=路径。通过 add_subdirectory 引入后，链接 Gerber::Parser 和 Gerber::Excellon。文档使用 gerber 命名空间，坐标单位为纳米。
