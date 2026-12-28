#include "DrillDocument.h"
#include <cmath>
#include <stdexcept>

namespace gerber
{
using namespace Clipper2Lib;
void DrillDocument::compose(double toleranceMm)
{
    constexpr double pi = 3.141592653589793;
    const double tol = toleranceMm * perMm;
    if (!(tol >= 1 && tol <= perMm))
        throw std::invalid_argument("Invalid drill tolerance");
    Paths64 ink;
    for (const auto &cut : cuts)
    {
        const double r = tools.at(cut.tool) / 2.;
        Path64 path{cut.start};
        if (cut.kind == Kind::Clockwise || cut.kind == Kind::Counterclockwise)
        {
            auto a = cut.start - cut.center, b = cut.end - cut.center;
            double radius = std::hypot(a.x, a.y);
            double angle = std::atan2(a.y, a.x);
            double sweep = std::atan2(b.y, b.x) - angle;
            if (cut.kind == Kind::Clockwise && sweep >= 0)
                sweep -= 2 * pi;
            if (cut.kind == Kind::Counterclockwise && sweep <= 0)
                sweep += 2 * pi;
            double count = std::ceil(std::abs(sweep) / (2 * std::acos(1 - std::min(0.1, tol / radius))));
            if (!(count <= 1000000))
                throw std::runtime_error("Drill arc exceeds subdivision limit");
            for (int i = 1; i < count; ++i)
            {
                double t = angle + sweep * i / count;
                path.emplace_back(cut.center.x + std::llround(radius * std::cos(t)),
                                  cut.center.y + std::llround(radius * std::sin(t)));
            }
        }
        if (cut.kind != Kind::Hole)
            path.push_back(cut.end);
        if (path.size() == 1)
        {
            int n = 4 * std::max(4, int(std::ceil(pi / (4 * std::acos(1 - std::min(0.1, tol / r))))));
            ink.push_back(Ellipse(cut.start, r, r, n));
        }
        else
        {
            auto swept = InflatePaths(Paths64{path}, r, JoinType::Round, EndType::Round, 2., std::min(tol, r * 0.05));
            if (swept.empty())
                throw std::runtime_error("Empty drill sweep at line " + std::to_string(cut.line));
            for (auto &p : swept)
                ink.push_back(std::move(p));
        }
    }
    removed = Union(ink, FillRule::NonZero);
}
} // namespace gerber
