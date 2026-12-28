#pragma once

#include <clipper2/clipper.h>
#include <filesystem>
#include <map>
#include <string_view>

namespace gerber
{
struct GerberDocument
{
    // All positions and lengths are integer nanometres. No parser-owned pointers.
    static constexpr double perMm = 1'000'000;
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
        Paths paths;      // stroke centre lines or region contours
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
    bool inches = false;
    std::map<int, Tool> tools;
    std::vector<Layer> layers; // exposure order, before step-and-repeat expansion
    std::map<int, std::vector<Layer>> blocks; // ordered exposures by D-code
    Paths copper;              // final filled contours, including holes

    static GerberDocument read(const std::filesystem::path &file);
    static GerberDocument parse(std::string_view text);
    void compose();
};
} // namespace gerber
