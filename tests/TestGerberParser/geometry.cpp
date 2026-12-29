#include "GerberDocument.h"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace Clipper2Lib;

namespace
{
// Construct independent, finely sampled reference circles from the drawing dimensions.
Paths64 reference(const std::string &name)
{
    Paths64 paths;
    auto circle = [&](double x, double y, double radius) {
        Path64 p;
        for (int i = 0; i < 1024; ++i)
        {
            double a = 6.283185307179586 * i / 1024;
            p.emplace_back(std::llround((x + radius * std::cos(a)) * 1e6),
                           std::llround((y + radius * std::sin(a)) * 1e6));
        }
        paths.push_back(std::move(p));
    };
    if (name == "2301115633lg.dat")
        for (double x : {-59.35, 59.10, 177.55})
            for (double y : {-45.75, 45.75}) circle(x, y, .75);
    if (name == "blend2d_unit_positive.gbr") circle(1, 1, .2);
    if (name == "blend2d_unit_inches.gbr") circle(25.4, 25.4, 5.08);
    if (name == "blend2d_unit_steprepeat.gbr")
        for (int x : {1, 2})
            for (int y : {1, 2}) circle(x, y, .2);
    return paths;
}
} // namespace

int main(int argc, char **argv)
try
{
    if (argc != 9) throw std::runtime_error("Expected path, contours, holes, area and bounds");
    auto d = gerber::GerberDocument::read(argv[1]);
    const auto &paths = d.copper;
    auto holes = std::count_if(paths.begin(), paths.end(), [](const Path64 &p) { return !IsPositive(p); });
    auto box = paths.empty() ? Rect64(0, 0, 0, 0) : GetBounds(paths);
    const double area = Area(paths) / 1e12;
    const double expected = std::stod(argv[4]);
    std::cout << d.source.filename() << " contours " << paths.size() << " holes " << holes
              << " area " << area << " mm^2 bounds " << box.left << " " << box.top << " "
              << box.right << " " << box.bottom << "\n";
    if (paths.size() != std::stoull(argv[2]) || holes != std::stoll(argv[3]) ||
        std::abs(area - expected) > std::max(1e-7, expected * 1e-7))
        throw std::runtime_error("Topology or area changed");
    int index = 5;
    for (auto v : {box.left, box.top, box.right, box.bottom})
        if (std::abs(v - std::stoll(argv[index++])) > 2) throw std::runtime_error("Bounds changed");

    const auto ref = reference(d.source.filename().string());
    if (!ref.empty())
    {
        const double delta = Area(Xor(paths, ref, FillRule::NonZero));
        // A 2 um boundary strip around the analytical circles bounds the area error.
        double budget = 0;
        for (const auto &p : ref) budget += Length(p, true) * 2002;
        if (std::abs(delta) > budget) throw std::runtime_error("Reference XOR exceeds tolerance");
    }
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << e.what() << '\n';
    return 1;
}
