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
    };
    std::filesystem::path source;
    bool inches = false;
    int integerDigits = 0, decimalDigits = 0;
    bool leadingZerosPresent = false;
    std::map<int, int64_t> tools; // diameter in nm
    std::vector<Cut> cuts;        // ordered, absolute nm, no rapid moves
    Clipper2Lib::Paths64 removed;
    void compose(double toleranceMm = 0.002);
};
} // namespace gerber
