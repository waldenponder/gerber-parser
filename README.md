# Gerber and Excellon documents

C++17 fork of [hsiang-lee/gerber-parser](https://github.com/hsiang-lee/gerber-parser) based on commit 5545588. This fork provides Gerber and Excellon static libraries with Clipper2 geometry and a batch reader. Rendering belongs to the consuming application. The [upstream notes](docs/upstream-README.md) describe the original project.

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

Set GERBER_BUILD_TESTS=ON to include the regression suite when embedding. Include GerberDocument.h or ExcellonParser.h. Use gerber::GerberDocument::read(path) and gerber::ExcellonParser::read(path) or their parse(text) overloads. Both return owned documents in integer nanometres. Rebuild copper or removed with compose() after edits.

* Gerber supports nested AB blocks, ordered polarity and local LM/LR/LS transforms. A reported parse error rejects the document. D-codes are limited to D10–D2999. Macro exposure is composed locally in primitive order. Supply closed board rings in ParseOptions::boardBoundary for IPNEG, or load with autoCompose=false and call compose(boundary) later. Positive images are clipped if a boundary is given. boardOutline() extracts closed centre lines and regions from a separate profile file.
* Excellon supports round holes, G85 slots, G00/G01/G02/G03 routes with M15 and M16/M17, I/J offsets and positive A radii. Fixed-point defaults are metric 3:3 or inch 2:4 with leading zero suppression. Verify the format before measuring geometry. R repeats, external tools, plating/layer metadata and G40/G41/G42 route compensation are supported. This 2D model does not simulate depth, automatic controller lead-ins or machine-specific compensation registers.

To read a mixture of Gerber and drill files, link Gerber::Batch and include BatchParser.h. BatchParser::read and readAsync accept an ordered list of BatchInput values. Set DrillParseOptions explicitly for drill files. A failed file does not discard successful siblings. Cancellation stops new work and waits for in-flight files.

## Document API

Both parsers accept an optional second argument. Eager composition remains the default. Pass gerber::ParseOptions (Gerber) or gerber::DrillParseOptions (Excellon) with autoCompose set to false to inspect the parsed data before running the full Boolean composition. The composed flag distinguishes deferred input from a computed empty image. Call compose() after editing paths, positions, tool footprints or cuts. Direct edits do not automatically invalidate this flag.

For headerless drills, set DrillParseOptions::inches, format (integer and fractional digits), leadingZerosPresent and externalTools (diameters in nm). ExcellonParser::readToolTable reads an Excellon-style tool list. Conflicts with explicit file declarations are rejected. A G41/G42 route uses half the tool diameter as the geometric offset unless compensationRadii supplies an override in nm. Programmed coordinates are preserved in cuts.

Gerber defaults to ParseMode::Strict. ParseMode::Compatible allows unsupported legacy image operations (including non-identity OF/SF/MI/IR) to be skipped with line-numbered warnings. Check document.warnings before using measurements. Both modes support incremental FS and G91 coordinates. The default curve tessellation tolerance is 0.002 mm. Input arcs with a start/end radius difference above 0.005 mm are rejected.

GerberDocument exposes fileAttributes (TF), tools.at(dCode).attributes (TA), feature.attributes (TO) and apertureAttributes(feature) (including region TA). Keys retain the leading dot where present. Values are lists of UTF-8 fields. TD changes subsequent assignments. The reader also accepts G04 #@! attributes. It preserves arbitrary attributes without validating every standard value or converting metadata to layer operations. Source segments, line numbers and IDs describe the unexpanded input. See [tests and usage](docs/Gerber-TODO.md).

Retain the [MIT license](LICENSE) when redistributing the parser. Clipper2 has its own [license](https://github.com/AngusJohnson/Clipper2/blob/main/LICENSE).
