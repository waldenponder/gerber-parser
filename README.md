# Gerber and Excellon documents

C++17 fork of [hsiang-lee/gerber-parser](https://github.com/hsiang-lee/gerber-parser) based on commit 5545588. The default build provides two static libraries with Clipper2 geometry. No GUI, Blend2D, OCCT or OSG is required. The original rendering examples and [upstream notes](docs/upstream-README.md) are historical and outside this build.

## Build and test

Use a C++17 compiler with floating-point from_chars, CMake 3.20+ and a Clipper2 source checkout. Tested on Windows using MSVC, Ninja and Clipper2 2.0.1. From a developer shell in this repository:

    git clone https://github.com/AngusJohnson/Clipper2.git ../Clipper2
    git -C ../Clipper2 checkout 4be4655694d7e15e76ac6bfe9024fa534eed3428
    cmake --preset default
    cmake --build --preset default
    ctest --preset default

Override CLIPPER2_ROOT if Clipper2 is elsewhere. Consumers can also supply the Clipper2::Clipper2 target.

## Embed with CMake

    add_subdirectory(path/to/gerber-parser gerber-build)
    target_link_libraries(my_app PRIVATE Gerber::Parser Gerber::Excellon)

Set GERBER_BUILD_TESTS=ON to include both regression tests when embedding. Include GerberDocument.h or ExcellonParser.h. Use gerber::GerberDocument::read(path) and gerber::ExcellonParser::read(path) or their parse(text) overloads. Both return owned documents in integer nanometres. Rebuild copper or removed with compose() after edits.

* Gerber supports nested AB blocks, ordered polarity and local LM/LR/LS transforms. A reported parse error rejects the document. D-codes are limited to D10–D2999. X2 metadata is skipped. Complex macro clear operations and negative images have limitations.
* Excellon supports round holes, G85 slots, G00/G01/G02/G03 routes with M15 and M16/M17, I/J offsets and positive A radii. Fixed-point defaults are metric 3:3 or inch 2:4 with leading zero suppression. Verify the format before measuring geometry. Cutter compensation, repeat drilling and depth control are outside this 2D model.

Retain the [MIT license](LICENSE) when redistributing the parser. Clipper2 has its own [license](https://github.com/AngusJohnson/Clipper2/blob/main/LICENSE).
