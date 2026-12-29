#include "GerberDocument.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>

namespace gerber
{
namespace
{
using namespace Clipper2Lib;
using Key = std::pair<int64_t, int64_t>;
constexpr int64_t limit = 1'000'000'000'000; // same range as Gerber coordinates

void checkPoint(const Point64 &p)
{
    if (p.x <= -limit || p.x >= limit || p.y <= -limit || p.y >= limit)
        throw std::runtime_error("Board outline coordinate out of range");
}

struct Edge
{
    Point64 a, b;
    int64_t left() const { return std::min(a.x, b.x); }
    int64_t right() const { return std::max(a.x, b.x); }
    int64_t top() const { return std::min(a.y, b.y); }
    int64_t bottom() const { return std::max(a.y, b.y); }
};

// Do not let a polygon union silently repair crossed, touching or retraced outlines.
void validate(const Paths64 &rings)
{
    std::set<Key> vertices;
    std::vector<Edge> edges;
    for (const auto &ring : rings)
    {
        if (ring.size() < 3) throw std::runtime_error("Degenerate board contour");
        for (const auto &p : ring) checkPoint(p);
        for (size_t i = 0; i < ring.size(); ++i)
        {
            const auto &a = ring[i], &b = ring[(i + 1) % ring.size()], &c = ring[(i + 2) % ring.size()];
            if (!vertices.emplace(b.x, b.y).second)
                throw std::runtime_error("Repeated or shared board contour vertex");
            if (CrossProductSign(a, b, c) == 0 &&
                (b.x < std::min(a.x, c.x) || b.x > std::max(a.x, c.x) ||
                 b.y < std::min(a.y, c.y) || b.y > std::max(a.y, c.y)))
                throw std::runtime_error("Retraced board outline");
            edges.push_back({a, b});
        }
    }

    std::sort(edges.begin(), edges.end(), [](const Edge &a, const Edge &b) { return a.left() < b.left(); });
    for (auto it = edges.begin(); it != edges.end(); ++it)
    {
        const auto &a = *it;
        for (auto jt = it + 1; jt != edges.end() && jt->left() <= a.right(); ++jt)
        {
            const auto &b = *jt;
            if (b.top() > a.bottom() || b.bottom() < a.top()) continue;
            // Vertices are unique, so only consecutive edges can share one.
            if (a.b == b.a || a.a == b.b) continue;
            if (CrossProductSign(a.a, a.b, b.a) * CrossProductSign(a.a, a.b, b.b) <= 0 &&
                CrossProductSign(b.a, b.b, a.a) * CrossProductSign(b.a, b.b, a.b) <= 0)
                throw std::runtime_error("Crossing or touching board contours");
        }
    }
}

// Endpoint 2*i starts stroke i and 2*i+1 ends it. Pair exact matches first.
// Only unmatched endpoints may be snapped, and only if the match is unique both ways.
Paths64 stitch(Paths64 &strokes, int64_t tolerance)
{
    std::map<Key, std::vector<size_t>> ends;
    for (size_t i = 0; i < strokes.size(); ++i)
    {
        const auto &p = strokes[i];
        ends[{p.front().x, p.front().y}].push_back(2 * i);
        ends[{p.back().x, p.back().y}].push_back(2 * i + 1);
    }
    std::vector<size_t> mate(strokes.size() * 2);
    for (const auto &[key, ids] : ends)
    {
        if (ids.size() > 2) throw std::runtime_error("Branched board outline");
        if (ids.size() == 2)
        {
            mate[ids[0]] = ids[1];
            mate[ids[1]] = ids[0];
            continue;
        }
        const auto [x, y] = key;
        std::optional<size_t> candidate;
        if (tolerance > 0)
        {
            auto it = ends.lower_bound({x - tolerance, -limit});
            for (; it != ends.end() && it->first.first <= x + tolerance; ++it)
            {
                if (it->first == key || it->second.size() != 1) continue;
                const auto dx = x - it->first.first, dy = y - it->first.second;
                if (std::hypot(dx, dy) > tolerance) continue;
                if (candidate) throw std::runtime_error("Ambiguous board outline join");
                candidate = it->second.front();
            }
        }
        if (!candidate)
            throw std::runtime_error("Open board outline at (" + std::to_string(x) + ", " +
                                     std::to_string(y) + ") nm");
        mate[ids.front()] = *candidate;
    }

    Paths64 result;
    for (size_t i = 0; i < strokes.size(); ++i)
    {
        if (strokes[i].empty()) continue;
        Path64 ring;
        size_t entry = 2 * i;
        do
        {
            auto &stroke = strokes[entry / 2];
            if (stroke.empty()) throw std::runtime_error("Invalid board outline join");
            if (entry % 2) std::reverse(stroke.begin(), stroke.end());
            // Omit the terminal point in favour of the start point of the next stroke.
            ring.insert(ring.end(), stroke.begin(), stroke.end() - 1);
            stroke.clear();
            entry = mate[entry ^ 1];
        } while (entry != 2 * i);
        result.push_back(std::move(ring));
    }
    return result;
}
} // namespace

GerberDocument::Paths GerberDocument::normalizeBoundary(const Paths &boundary)
{
    if (boundary.empty()) throw std::runtime_error("Empty board boundary");
    auto rings = boundary;
    StripDuplicates(rings, true);
    validate(rings);
    auto normalized = Union(rings, FillRule::EvenOdd);
    if (normalized.size() != rings.size()) throw std::runtime_error("Collapsed board contour");
    return normalized;
}

GerberDocument::Paths GerberDocument::boardOutline(int64_t joinToleranceNm) const
{
    if (negative) throw std::runtime_error("A board profile must be a positive image");
    if (joinToleranceNm < 0 || joinToleranceNm >= limit)
        throw std::invalid_argument("Invalid outline join tolerance");
    Paths strokes, rings;
    size_t vertices = 0;
    for (const auto &layer : layers)
    {
        if (layer.features.empty()) continue;
        if (layer.clear) throw std::runtime_error("Use nested contours for board cutouts, not clear exposures");
        if (layer.columns < 1 || layer.rows < 1 || int64_t(layer.columns) * layer.rows > 100000)
            throw std::runtime_error("Invalid board step-and-repeat");
        checkPoint(layer.pitch);
        for (const auto &f : layer.features)
        {
            if (f.kind == Feature::Kind::Flash)
                throw std::runtime_error("Board profile cannot contain flashes or aperture blocks");
            if (f.paths.empty()) throw std::runtime_error("Empty board profile feature");
            for (const auto &path : f.paths)
            {
                if (path.size() < 2) throw std::runtime_error("Empty board stroke");
                if (f.kind == Feature::Kind::Region && path.front() != path.back())
                    throw std::runtime_error("Unclosed board region");
                for (const auto &p : path) checkPoint(p);
                for (int i = 0; i < layer.columns; ++i)
                    for (int j = 0; j < layer.rows; ++j)
                    {
                        vertices += path.size();
                        if (vertices > 10000000) throw std::runtime_error("Board outline expansion limit exceeded");
                        auto points = TranslatePath(path, i * layer.pitch.x, j * layer.pitch.y);
                        for (const auto &p : points) checkPoint(p);
                        if (points.front() == points.back()) rings.push_back(std::move(points));
                        else strokes.push_back(std::move(points));
                    }
            }
        }
    }
    for (auto &ring : stitch(strokes, joinToleranceNm)) rings.push_back(std::move(ring));
    return normalizeBoundary(rings);
}
} // namespace gerber
