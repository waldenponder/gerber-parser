#include "DrillDocument.h"
#include <cmath>
#include <stdexcept>

namespace gerber
{
using namespace Clipper2Lib;
namespace
{
using Cut = DrillDocument::Cut;
using Kind = DrillDocument::Kind;
using Side = DrillDocument::Compensation;
constexpr double pi = 3.141592653589793;

[[noreturn]] void fail(const Cut &cut, const char *reason)
{
    throw std::runtime_error("Excellon line " + std::to_string(cut.line) + ": " + reason);
}

void arc(Path64 &path, Point64 center, double radius, double angle, double sweep, Point64 end,
         double tolerance, const Cut &cut)
{
    const double step = 2 * std::acos(1 - std::min(.05, tolerance / radius));
    const double count = std::ceil(std::abs(sweep) / step);
    if (!(count <= 1000000)) fail(cut, "Arc exceeds subdivision limit");
    for (int i = 1; i < count; ++i)
    {
        const double t = angle + sweep * i / count;
        path.emplace_back(center.x + std::llround(radius * std::cos(t)),
                          center.y + std::llround(radius * std::sin(t)));
    }
    path.push_back(end);
}

// Shift each programmed move to the cutter centre. Keep the original Cut
// unchanged so removing compensation or changing tools only requires compose().
Path64 centreLine(const Cut &cut, double offset, double tolerance)
{
    if (cut.kind == Kind::Hole) return {cut.start};
    if (cut.kind == Kind::Line || cut.kind == Kind::Slot)
    {
        const auto d = cut.end - cut.start;
        const double len = std::hypot(d.x, d.y);
        if (len == 0) fail(cut, "Zero length line");
        Point64 shift(std::llround(-d.y * offset / len), std::llround(d.x * offset / len));
        return {cut.start + shift, cut.end + shift};
    }
    const auto a = cut.start - cut.center, b = cut.end - cut.center;
    const bool cw = cut.kind == Kind::Clockwise;
    const double delta = cw ? offset : -offset;
    const double r0 = std::hypot(a.x, a.y), r1 = std::hypot(b.x, b.y);
    if (std::min(r0, r1) + delta < 1 || r0 == 0 || r1 == 0)
        fail(cut, "Cutter compensation collapses arc");
    auto shifted = [&](Point64 p, double r) {
        return cut.center + p + Point64(std::llround(p.x * delta / r), std::llround(p.y * delta / r));
    };
    const double angle = std::atan2(a.y, a.x);
    double sweep = std::atan2(b.y, b.x) - angle;
    if (cw && sweep >= 0) sweep -= 2 * pi;
    if (!cw && sweep <= 0) sweep += 2 * pi;
    Path64 path{shifted(a, r0)};
    arc(path, cut.center, r0 + delta, angle, sweep, shifted(b, r1), tolerance, cut);
    return path;
}

// On the inside of a turn, intersect the two offset paths and remove the
// overrun. On the outside the cutter rolls around the programmed vertex.
void join(Path64 &prev, Path64 &next, const Cut &cut, double offset, double tolerance)
{
    const auto a = prev.back() - cut.start, b = next.front() - cut.start;
    if (std::hypot(a.x - b.x, a.y - b.y) <= 2)
    {
        next.front() = prev.back();
        return;
    }
    const double cross = double(a.x) * b.y - double(a.y) * b.x;
    const double dot = double(a.x) * b.x + double(a.y) * b.y;
    const double turn = std::atan2(cross, dot);
    if (std::abs(turn) >= pi - 1e-8) fail(cut, "Ambiguous reversal during compensation");
    if (turn * offset < 0)
    {
        arc(prev, cut.start, std::abs(offset), std::atan2(a.y, a.x), turn, next.front(), tolerance, cut);
        return;
    }
    size_t attempts = 0;
    for (size_t i = prev.size() - 1; i > 0; --i)
        for (size_t j = 1; j < next.size(); ++j)
        {
            if (++attempts > 1000000) fail(cut, "Compensated join too complex");
            Point64 p;
            if (!SegmentsIntersect(prev[i-1], prev[i], next[j-1], next[j], true) ||
                !GetLineIntersectPt(prev[i-1], prev[i], next[j-1], next[j], p)) continue;
            prev.resize(i);
            prev.push_back(p);
            next.erase(next.begin(), next.begin() + (j - 1));
            next.front() = p;
            if ((prev.size() == 2 && prev.front() == p) || (next.size() == 2 && next.back() == p))
                fail(cut, "Cutter compensation consumes segment");
            return;
        }
    fail(cut, "Cannot join compensated moves");
}
} // namespace

void DrillDocument::compose(double toleranceMm)
{
    composed = false;
    const double tol = toleranceMm * perMm;
    if (!(tol >= 1 && tol <= perMm))
        throw std::invalid_argument("Invalid drill tolerance");
    Paths64 ink;
    for (size_t i = 0; i < cuts.size();)
    {
        const auto &cut = cuts[i];
        const double r = tools.at(cut.tool) / 2.;
        if (!(r >= 1 && r < 5e9)) fail(cut, "Invalid tool diameter");
        ++i;
        if (cut.kind == Kind::Hole)
        {
            int n = 4 * std::max(4, int(std::ceil(pi / (4 * std::acos(1 - std::min(0.1, tol / r))))));
            ink.push_back(Ellipse(cut.start, r, r, n));
            continue;
        }

        double offset = 0;
        if (cut.compensation != Side::Off)
        {
            const auto custom = compensationRadii.find(cut.tool);
            offset = custom == compensationRadii.end() ? r : double(custom->second);
            if (!(offset >= 0 && offset < 1e10)) fail(cut, "Invalid compensation radius");
            if (cut.compensation == Side::Right) offset = -offset;
        }
        Paths64 moves{centreLine(cut, offset, tol)};
        if (offset != 0)
        {
            while (i < cuts.size() && !cuts[i].startsRoute && cuts[i].tool == cut.tool &&
                   cuts[i].compensation == cut.compensation && cuts[i].start == cuts[i-1].end)
            {
                auto next = centreLine(cuts[i], offset, tol);
                join(moves.back(), next, cuts[i], offset, tol);
                moves.push_back(std::move(next));
                ++i;
            }
            if (moves.size() > 1 && cuts[i-1].end == cut.start)
                join(moves.back(), moves.front(), cut, offset, tol);
        }
        Path64 path = std::move(moves.front());
        for (size_t j = 1; j < moves.size(); ++j)
            path.insert(path.end(), moves[j].begin() + 1, moves[j].end());
        auto swept = InflatePaths(Paths64{std::move(path)}, r, JoinType::Round, EndType::Round, 2., std::min(tol, r * .05));
        if (swept.empty()) fail(cut, "Empty drill sweep");
        for (auto &p : swept) ink.push_back(std::move(p));
    }
    removed = Union(ink, FillRule::NonZero);
    composed = true;
}
} // namespace gerber
