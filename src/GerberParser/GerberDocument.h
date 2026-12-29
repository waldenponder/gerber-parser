#pragma once

#include <clipper2/clipper.h>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>
#include <string_view>

namespace gerber
{
enum class ParseMode { Strict, Compatible };

struct ParseOptions
{
    ParseMode mode = ParseMode::Strict;
    bool autoCompose = true;
    double toleranceMm = 0.002; // curve tessellation, independent of input validation
    Clipper2Lib::Paths64 boardBoundary; // optional closed rings, nm, even-odd
};

struct GerberDocument
{
    // All positions and lengths are integer nanometres. No parser-owned pointers.
    static constexpr double perMm = 1'000'000;
    using Attributes = std::map<std::string, std::vector<std::string>>;
    using Point = Clipper2Lib::Point64;
    using Paths = Clipper2Lib::Paths64;
    enum class Shape
    {
        Circle,
        Rectangle,
        Obround,
        Polygon,
        Macro,
        Block
    };
    struct Tool
    {
        Shape shape;
        Paths footprint; // relative to the flash point, holes have negative winding
        int64_t width = 0, height = 0; // circle/polygon diameter in both fields
        int64_t holeWidth = 0, holeHeight = 0;
        bool roundHole = false;
        int vertices = 0;
        double rotation = 0;
        std::string macroName;
        Attributes attributes; // TA snapshot at AD/AB
        std::vector<double> modifiers; // raw macro arguments in source units
    };
    struct Segment
    {
        enum class Kind { Line, Arc };
        Kind kind;
        Point start, end, center;
        double sweepDegrees = 0; // positive CCW, negative CW
        size_t contour = 0; // index in Feature::paths
    };
    struct Feature
    {
        enum class Kind
        {
            Flash,
            Stroke,
            Region
        };
        Kind kind;
        int dCode = 0;
        Point position{}; // flash position
        Paths paths;      // editable stroke centre lines or region contours
        uint64_t id = 0;  // unique in source order, before block/SR expansion
        unsigned line = 0;
        Attributes attributes;       // TO snapshot
        Attributes regionAttributes; // TA on G36 (regions have no D-code)
        std::vector<Segment> segments; // original geometry at import, independent of edits
    };
    struct Layer
    {
        std::string name;
        bool clear;
        int columns, rows;
        Point pitch;
        std::vector<Feature> features;
        bool mirrorX = false, mirrorY = false;
        double rotation = 0, scale = 1; // aperture only, CCW degrees
    };
    std::filesystem::path source;
    double toleranceMm = 0.002;
    bool inches = false;
    std::vector<std::string> warnings;
    Attributes fileAttributes; // TF
    const Attributes &apertureAttributes(const Feature &feature) const
    {
        return feature.kind == Feature::Kind::Region ? feature.regionAttributes : tools.at(feature.dCode).attributes;
    }
    std::map<std::string, std::string> macros; // original AM bodies including expressions
    std::map<int, Tool> tools;
    std::vector<Layer> layers; // exposure order, before step-and-repeat expansion
    std::map<int, std::vector<Layer>> blocks; // ordered exposures by D-code
    bool negative = false; // IPNEG, distinct from X2 file metadata
    Paths boardBoundary;
    bool composed = false; // has compose() run, including on a blank image?
    Paths copper;              // final filled contours, including holes

    static GerberDocument read(const std::filesystem::path &file, ParseOptions options = {});
    static GerberDocument parse(std::string_view text, ParseOptions options = {});
    // Conservative bounds in layer coordinates, including aperture, before SR.
    std::optional<Clipper2Lib::Rect64> featureBounds(const Layer &layer, const Feature &feature) const;
    static Paths normalizeBoundary(const Paths &boundary);
    Paths boardOutline(int64_t joinToleranceNm = 0) const;
    void compose();
    void compose(const Paths &boundary);
};
} // namespace gerber
