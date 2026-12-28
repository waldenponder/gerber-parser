#include "GerberDocument.h"
#include <aperture/aperture.h>
#include <cmath>
#include <engine/engine.h>
#include <fstream>
#include <gerber/gerber_layer.h>
#include <gerber_parser/gerber_parser.h>
#include <stdexcept>

namespace gerber
{
namespace
{
using namespace Clipper2Lib;
using Doc = GerberDocument;
using XY = std::pair<double, double>;
constexpr double tolerance = 0.002; // mm
constexpr double pi = 3.141592653589793;
Point64 nm(XY p)
{
    if (!(std::abs(p.first) < 1e6 && std::abs(p.second) < 1e6))
        throw std::runtime_error("Gerber coordinate outside supported range");
    return {std::llround(p.first * Doc::perMm), std::llround(p.second * Doc::perMm)};
}

XY mid(XY a, XY b)
{
    return {(a.first + b.first) / 2, (a.second + b.second) / 2};
}

// The upstream Engine callbacks supply millimetres, including for inch files.
class Recorder final : public Engine
{
    XY cursor{}, cached{};
    Paths64 paths;
    Doc::Layer *layer = nullptr;
    int tool = 0;

    void flatten(XY a, XY b, XY c, XY d, int depth)
    {
        auto deviation = [](double a, double b, double c) { return std::abs(a - 2 * b + c); };
        if (depth == 16 || std::max({deviation(a.first, b.first, c.first), deviation(a.second, b.second, c.second),
                                     deviation(b.first, c.first, d.first), deviation(b.second, c.second, d.second)}) <=
                               tolerance * 0.9)
        {
            LineTo(d);
            return;
        }
        const auto ab = mid(a, b), bc = mid(b, c), cd = mid(c, d);
        const auto left = mid(ab, bc), right = mid(bc, cd), m = mid(left, right);
        flatten(a, ab, left, m, depth + 1);
        flatten(m, right, cd, d, depth + 1);
    }

  public:
    XY CurrentPos() const override
    {
        return cursor;
    }
    XY CachedPoint() const override
    {
        return cached;
    }
    void CachePoint(const XY &p) override
    {
        cached = p;
    }
    void MoveTo(const XY &p) override
    {
        cursor = p;
        paths.push_back({nm(p)});
    }
    void LineTo(const XY &p) override
    {
        if (paths.empty())
            throw std::runtime_error("Missing path start");
        cursor = p;
        const auto v = nm(p);
        if (paths.back().back() != v)
            paths.back().push_back(v);
    }
    void CubicTo(const XY &b, const XY &c, const XY &d) override
    {
        flatten(cursor, b, c, d, 0);
    }
    void AddRect(double x, double y, double w, double h) override
    {
        MoveTo({x, y});
        LineTo({x + w, y});
        LineTo({x + w, y + h});
        LineTo({x, y + h});
    }
    void AddCircle(double x, double y, double r) override
    {
        if (!(r > 0 && r < 1e6))
            throw std::runtime_error("Invalid aperture radius");
        const int n = 4 * std::max(4, int(std::ceil(pi / (4 * std::acos(1 - std::min(1., tolerance / r))))));
        MoveTo({x + r, y});
        for (int i = 1; i < n; ++i)
        {
            double angle = 2 * pi * i / n;
            LineTo({x + r * std::cos(angle), y + r * std::sin(angle)});
        }
    }
    void DrawAperture(Aperture *a, const XY &p) override
    {
        layer->features.push_back({Doc::Feature::Kind::Flash, a->Code(), nm(p), {}});
    }
    void BeginDrawStroke(Aperture *a) override
    {
        if (!a)
            throw std::runtime_error("Stroke without aperture");
        tool = a->Code();
        paths.clear();
    }
    void EndDrawStroke() override
    {
        layer->features.push_back({Doc::Feature::Kind::Stroke, tool, Point64{}, std::move(paths)});
    }
    void BeginDrawOutline() override
    {
        if (layer)
            paths.clear();
    }
    void EndDrawOutline() override
    {
        if (layer)
            layer->features.push_back({Doc::Feature::Kind::Region, 0, Point64{}, std::move(paths)});
    }
    Doc::Tool capture(Aperture *a)
    {
        Doc::Shape shape;
        switch (a->Type())
        {
        case Aperture::tCircle:
            shape = Doc::Shape::Circle;
            break;
        case Aperture::tRectangle:
            shape = Doc::Shape::Rectangle;
            break;
        case Aperture::tObround:
            shape = Doc::Shape::Obround;
            break;
        case Aperture::tPolygon:
            shape = Doc::Shape::Polygon;
            break;
        default:
            shape = Doc::Shape::Macro;
        }
        if (a->Draw(this)) throw std::runtime_error("Invalid aperture geometry");
        return {shape, Union(paths, shape == Doc::Shape::Macro ? FillRule::NonZero : FillRule::EvenOdd)};
    }
    void capture(GerberLayer *src, Doc::Layer &dst)
    {
        layer = &dst;
        if (src->Draw(this))
            throw std::runtime_error("Unsupported stroke aperture");
    }
};

// Transform aperture coordinates relative to the flash origin. Mirroring
// reverses contour winding, which must be restored for NonZero union.
struct Transform
{
    double c, s;
    bool mx, my;
    explicit Transform(const Doc::Layer &l)
        : c(std::cos(l.rotation * pi / 180.) * l.scale), s(std::sin(l.rotation * pi / 180.) * l.scale),
          mx(l.mirrorX), my(l.mirrorY) {}

    void apply(Paths64 &paths, Point64 offset) const
    {
        for (auto &path : paths)
        {
            for (auto &p : path)
            {
                double x = mx ? -p.x : p.x, y = my ? -p.y : p.y;
                p = nm({(c*x - s*y + offset.x) / Doc::perMm, (s*x + c*y + offset.y) / Doc::perMm});
            }
            if (mx != my)
                std::reverse(path.begin(), path.end());
        }
    }
};

Paths64 expand(const Doc &doc, const Doc::Feature &f, const Doc::Layer &layer)
{
    using Kind = Doc::Feature::Kind;
    if (f.kind == Kind::Region)
        return Union(f.paths, FillRule::EvenOdd);
    const auto &tool = doc.tools.at(f.dCode);
    if (f.kind == Kind::Flash)
    {
        auto paths = tool.footprint;
        Transform(layer).apply(paths, f.position);
        return paths;
    }
    if (tool.shape == Doc::Shape::Circle)
    {
        const double radius = GetBounds(tool.footprint).Width() * layer.scale / 2.;
        if (!(radius > 0 && radius < 1e12))
            throw std::runtime_error("Invalid stroke radius");
        return InflatePaths(f.paths, radius, JoinType::Round, EndType::Round, 2.0, tolerance * Doc::perMm);
    }
    if (tool.shape != Doc::Shape::Rectangle || tool.footprint.size() != 1)
        throw std::runtime_error("Unsupported stroke aperture");
    auto rect = tool.footprint;
    Transform(layer).apply(rect, Point64{});
    Paths64 result;
    for (const auto &path : f.paths)
    {
        if (path.empty()) continue;
        // MinkowskiSum sweeps the boundary. Fill the initial footprint too.
        result.push_back(TranslatePath(rect.front(), path.front().x, path.front().y));
        if (path.size() > 1)
            for (auto &p : MinkowskiSum(rect.front(), path, false)) result.push_back(std::move(p));
    }
    return result;
}

class Composer
{
    const Doc &doc;
    Paths64 result, ink;
    bool clearing = false;
    struct Placement { Transform transform; Point64 origin; };
    std::vector<Placement> stack;
    size_t visits = 0;

    void flush()
    {
        if (ink.empty()) return;
        result = clearing ? Difference(result, ink, FillRule::NonZero) : Union(result, ink, FillRule::NonZero);
        ink.clear();
    }

    void render(const std::vector<Doc::Layer> &layers, bool invert)
    {
        if (stack.size() > 64) throw std::runtime_error("Block nesting limit exceeded");
        for (const auto &l : layers)
        {
            if (l.columns < 1 || l.rows < 1 || int64_t(l.columns) * l.rows > 100000)
                throw std::runtime_error("Unsupported step-and-repeat count");
            const bool clear = l.clear != invert;
            for (int i = 0; i < l.columns; ++i)
                for (int j = 0; j < l.rows; ++j)
                    for (const auto &f : l.features)
                    {
                        if (++visits > 10000000) throw std::runtime_error("Gerber expansion limit exceeded");
                        const Point64 delta(i * l.pitch.x, j * l.pitch.y);
                        if (f.kind == Doc::Feature::Kind::Flash && doc.tools.at(f.dCode).shape == Doc::Shape::Block)
                        {
                            stack.push_back({Transform(l), f.position + delta});
                            render(doc.blocks.at(f.dCode), clear);
                            stack.pop_back();
                            continue;
                        }
                        if (clear != clearing) flush();
                        clearing = clear;
                        auto paths = expand(doc, f, l);
                        if (i || j) paths = TranslatePaths(paths, delta.x, delta.y);
                        for (auto it = stack.rbegin(); it != stack.rend(); ++it)
                            it->transform.apply(paths, it->origin);
                        for (auto &p : paths) ink.push_back(std::move(p));
                    }
        }
    }

  public:
    explicit Composer(const Doc &document) : doc(document) {}
    Paths64 run()
    {
        render(doc.layers, false);
        flush();
        return std::move(result);
    }
};
} // namespace

void GerberDocument::compose()
{
    copper = Composer(*this).run();
}

GerberDocument GerberDocument::parse(std::string_view text)
{
    std::vector<char> bytes(text.begin(), text.end());
    GerberParser parser(bytes);
    auto board = parser.GetGerber();
    if (!board)
        throw std::runtime_error("Invalid or unsupported Gerber command near line " + std::to_string(parser.ErrorLine()));
    if (board->GetLayers().empty())
        throw std::runtime_error("Invalid or unsupported Gerber data");
    if (board->IsNegative())
        throw std::runtime_error("Negative image requires a board boundary");
    GerberDocument doc;
    doc.inches = board->Unit() == UnitType::guInches;
    for (auto *a : board->GetApertureList())
        if (a && a->Type() == Aperture::tBlock)
            doc.tools.emplace(a->Code(), Tool{Shape::Block, {}});
        else if (a)
            doc.tools.emplace(a->Code(), Recorder{}.capture(a));
    for (auto *src : board->GetLayers())
    {
        auto &layers = src->block ? doc.blocks[src->block] : doc.layers;
        layers.push_back(
            {src->GetName(), src->IsNegative(), src->count_x_, src->count_y_, nm({src->step_x_, src->step_y_}), {},
             src->mirror_x, src->mirror_y, src->rotation, src->scale});
        Recorder{}.capture(src, layers.back());
    }
    doc.compose();
    return doc;
}

GerberDocument GerberDocument::read(const std::filesystem::path &file)
{
    std::ifstream in(file, std::ios::binary);
    if (!in)
        throw std::runtime_error("Cannot open " + file.u8string());
    std::string data{std::istreambuf_iterator<char>(in), {}};
    if (in.bad()) throw std::runtime_error("Cannot read " + file.u8string());
    auto doc = parse(data);
    doc.source = file;
    return doc;
}
} // namespace gerber
