#pragma once
#include <clipper2/clipper.h>
#include <filesystem>
#include <map>

namespace gerber
{
struct DrillDocument
{
    using Point = Clipper2Lib::Point64;
    static constexpr double perMm = 1'000'000;
    enum class Compensation { Off, Left, Right };
    enum class Plating { Unknown, Plated, NonPlated };
    enum class Kind
    {
        Hole,
        Slot,
        Line,
        Clockwise,
        Counterclockwise
    };
    struct Cut
    {
        Kind kind;
        int tool;
        Point start, end, center;
        size_t line;
        Compensation compensation = Compensation::Off;
        bool startsRoute = false;
    };
    std::filesystem::path source;
    bool inches = false;
    int integerDigits = 0, decimalDigits = 0;
    bool leadingZerosPresent = false;
    std::map<int, int64_t> tools; // diameter in nm
    std::map<int, int64_t> compensationRadii; // optional G41/G42 offsets in nm, by tool
    std::vector<Cut> cuts;        // ordered, absolute nm, no rapid moves
    Plating plating = Plating::Unknown; // file level, never inferred from a filename
    std::map<int, Plating> toolPlating; // resolved by tool, including mixed files
    int startLayer = 0, endLayer = 0; // inclusive, zero when not specified
    bool composed = false;
    Clipper2Lib::Paths64 removed;
    void compose(double toleranceMm = 0.002);
};
} // namespace gerber
