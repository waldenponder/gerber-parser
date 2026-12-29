#include "GerberDocument.h"
#include <aperture/aperture.h>
#include <aperture/macro_aperture.h>
#include <aperture/polygon_aperture.h>
#include <cmath>
#include <engine/engine.h>
#include <fstream>
#include <gerber/gerber_layer.h>
#include <gerber/gerber_primitive.h>
#include <gerber_parser/gerber_parser.h>
#include <stdexcept>

namespace gerber
{
namespace
{
using namespace Clipper2Lib;
using Doc = GerberDocument;
using XY = std::pair<double, double>;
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
    double tolerance;
    XY cursor{}, cached{};
    Paths64 paths;
    Doc::Layer *layer = nullptr;
    int tool = 0;
    std::vector<Doc::Segment> segments;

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
    explicit Recorder(double toleranceMm) : tolerance(toleranceMm) {}

    bool ArcTo(const XY &center, double degrees, const XY *end) override
    {
        const double dx = cursor.first - center.first, dy = cursor.second - center.second;
        const double radius = std::hypot(dx, dy);
        const double sweep = degrees * pi / 180., start = std::atan2(dy, dx);
        if (!(radius > 0 && radius < 1e6 && std::isfinite(sweep)))
            throw std::runtime_error("Invalid arc geometry");
        // Distribute coordinate rounding across the arc instead of introducing
        // a kink at its last chord. Keep the commanded end point exact.
        const double endRadius = end ? std::hypot(end->first - center.first, end->second - center.second) : radius;
        const double step = 2 * std::acos(1 - std::min(0.05, tolerance / std::max(radius, endRadius)));
        const double count = std::max(1., std::ceil(std::abs(sweep) / step));
        if (count > 1000000) throw std::runtime_error("Arc subdivision limit exceeded");
        if (layer && end)
            segments.push_back({Doc::Segment::Kind::Arc, nm(cursor), nm(*end), nm(center),
                                degrees, paths.size() - 1});
        for (int i = 1; i <= int(count); ++i)
        {
            const double angle = start + sweep * i / count;
            const double r = radius + (endRadius - radius) * i / count;
            append(i == int(count) && end ? *end : XY{center.first + r * std::cos(angle),
                                                       center.second + r * std::sin(angle)});
        }
        return true;
    }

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
        if (layer && !paths.empty())
            segments.push_back({Doc::Segment::Kind::Line, nm(cursor), nm(p), Point64{}, 0, paths.size() - 1});
        append(p);
    }
    void append(const XY &p)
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
        // A zero-diameter circular aperture is a centreline-only drawing tool.
        if (shape == Doc::Shape::Circle && a->Width() == 0 && a->SolidCircle())
            return {shape, {}};
        if (shape != Doc::Shape::Macro)
        {
            if (a->Draw(this)) throw std::runtime_error("Invalid aperture geometry");
            Doc::Tool result{shape, Union(paths, FillRule::EvenOdd)};
            const auto size = nm({a->Width(), a->Height() > 0 ? a->Height() : a->Width()});
            result.width = size.x;
            result.height = size.y;
            if (a->HoleWidth() > 0)
            {
                result.roundHole = a->HoleHeight() < 0;
                const auto hole = nm({a->HoleWidth(), result.roundHole ? a->HoleWidth() : a->HoleHeight()});
                result.holeWidth = hole.x;
                result.holeHeight = hole.y;
            }
            if (shape == Doc::Shape::Polygon)
            {
                result.vertices = static_cast<PolygonAperture *>(a)->Vertices();
                result.rotation = a->Rotation();
            }
            return result;
        }

        // A clear primitive only removes earlier ink in this aperture.
        // Batch consecutive primitives of equal polarity, normalizing winding first.
        Paths64 footprint, batch;
        bool dark = true;
        auto flush = [&] {
            if (batch.empty()) return;
            footprint = dark ? Union(footprint, batch, FillRule::NonZero)
                             : Difference(footprint, batch, FillRule::NonZero);
            batch.clear();
        };
        for (auto *primitive : a->MacroPrimitives())
        {
            if (dark != primitive->Exposed()) flush();
            dark = primitive->Exposed();
            paths.clear();
            if (primitive->Draw(*this)) throw std::runtime_error("Invalid macro primitive");
            for (auto &p : Union(paths, FillRule::EvenOdd)) batch.push_back(std::move(p));
        }
        flush();
        auto *macro = static_cast<MacroAperture *>(a);
        Doc::Tool result{shape, std::move(footprint)};
        result.macroName = macro->name;
        result.modifiers = macro->arguments;
        return result;
    }
    void capture(GerberLayer *src, Doc::Layer &dst, uint64_t &nextId)
    {
        layer = &dst;
        for (auto *primitive : src->Primitives())
        {
            segments.clear();
            if (primitive->Draw(*this))
                throw std::runtime_error("Unsupported stroke aperture at line " + std::to_string(primitive->sourceLine));
            auto &f = dst.features.back();
            f.id = nextId++;
            f.line = primitive->sourceLine;
            if (primitive->objectAttributes) f.attributes = *primitive->objectAttributes;
            if (primitive->regionAttributes) f.regionAttributes = *primitive->regionAttributes;
            f.segments = std::move(segments);
        }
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

double strokeRadius(const Doc::Tool &tool, const Doc::Layer &layer)
{
    const double radius = GetBounds(tool.footprint).Width() * layer.scale / 2.;
    if (!(radius > 0 && radius < 1e12)) throw std::runtime_error("Invalid stroke radius");
    return radius;
}

Paths64 expand(const Doc &doc, const Doc::Feature &f, const Doc::Layer &layer)
{
    using Kind = Doc::Feature::Kind;
    if (f.kind == Kind::Region)
        return Union(f.paths, FillRule::EvenOdd);
    const auto &tool = doc.tools.at(f.dCode);
    if (f.kind == Kind::Flash)
    {
        if (!layer.mirrorX && !layer.mirrorY && layer.rotation == 0 && layer.scale == 1)
        {
            // The common case needs only integer translation, no rotation or rounding.
            const auto box = GetBounds(tool.footprint);
            constexpr int64_t limit = 1000000000000LL;
            if (!tool.footprint.empty() &&
                (box.left <= -limit - f.position.x || box.top <= -limit - f.position.y ||
                 box.right >= limit - f.position.x || box.bottom >= limit - f.position.y))
                throw std::runtime_error("Gerber coordinate outside supported range");
            return TranslatePaths(tool.footprint, f.position.x, f.position.y);
        }
        auto paths = tool.footprint;
        Transform(layer).apply(paths, f.position);
        return paths;
    }
    if (tool.shape == Doc::Shape::Circle)
    {
        if (tool.width == 0 && tool.footprint.empty()) return {};
        const double radius = strokeRadius(tool, layer);
        return InflatePaths(f.paths, radius, JoinType::Round, EndType::Round, 2.0, std::min(doc.toleranceMm * Doc::perMm, radius * .05));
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

// A late clear or flash often covers only a tiny part of an already
// composed panel. Keep contours disjoint from all new ink out of Clipper.
// Containing contours participate too, including holes (test entire boxes).
class InkIndex
{
    struct Node
    {
        Rect64 box;
        size_t begin, end, left = 0, right = 0;
    };
    std::vector<Rect64> boxes;
    std::vector<Node> nodes;

    static bool overlaps(const Rect64 &a, const Rect64 &b)
    {
        return a.left <= b.right && a.right >= b.left && a.top <= b.bottom && a.bottom >= b.top;
    }
    size_t build(size_t begin, size_t end)
    {
        Rect64 box = boxes[begin];
        for (size_t i = begin + 1; i < end; ++i)
        {
            box.left = std::min(box.left, boxes[i].left);
            box.right = std::max(box.right, boxes[i].right);
            box.top = std::min(box.top, boxes[i].top);
            box.bottom = std::max(box.bottom, boxes[i].bottom);
        }
        const auto index = nodes.size();
        nodes.push_back({box, begin, end});
        if (end - begin > 8)
        {
            const auto mid = begin + (end - begin) / 2;
            bool x = box.Width() >= box.Height();
            std::nth_element(boxes.begin() + begin, boxes.begin() + mid, boxes.begin() + end,
                [x](const Rect64 &a, const Rect64 &b) {
                    return x ? a.left + a.right < b.left + b.right : a.top + a.bottom < b.top + b.bottom;
                });
            const auto left = build(begin, mid);
            const auto right = build(mid, end);
            nodes[index].left = left;
            nodes[index].right = right;
        }
        return index;
    }
  public:
    explicit InkIndex(const Paths64 &ink)
    {
        boxes.reserve(ink.size());
        for (const auto &p : ink) if (!p.empty()) boxes.push_back(GetBounds(p));
        if (!boxes.empty()) build(0, boxes.size());
    }
    bool intersects(const Rect64 &box, size_t index = 0) const
    {
        if (nodes.empty()) return false;
        const auto &n = nodes[index];
        if (!overlaps(n.box, box)) return false;
        if (n.left) return intersects(box, n.left) || intersects(box, n.right);
        for (auto i = n.begin; i < n.end; ++i)
            if (overlaps(box, boxes[i])) return true;
        return false;
    }
};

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
        Paths64 unchanged;
        if (result.size() >= 64)
        {
            InkIndex bounds(ink);
            Paths64 affected;
            for (auto &p : result)
                (bounds.intersects(GetBounds(p)) ? affected : unchanged).push_back(std::move(p));
            result = std::move(affected);
        }
        if (!clearing || !result.empty())
            result = clearing ? Difference(result, ink, FillRule::NonZero) : Union(result, ink, FillRule::NonZero);
        for (auto &p : unchanged) result.push_back(std::move(p));
        ink.clear();
    }

    void emit(Paths64 paths)
    {
        for (auto it = stack.rbegin(); it != stack.rend(); ++it)
            it->transform.apply(paths, it->origin);
        for (auto &p : paths) ink.push_back(std::move(p));
    }

    void render(const std::vector<Doc::Layer> &layers, bool invert)
    {
        if (stack.size() > 64) throw std::runtime_error("Block nesting limit exceeded");
        for (const auto &l : layers)
        {
            if (l.columns < 1 || l.rows < 1 || int64_t(l.columns) * l.rows > 100000)
                throw std::runtime_error("Unsupported step-and-repeat count");
            const bool clear = l.clear != invert;
            const size_t copies = size_t(l.columns) * l.rows;
            if (l.features.size() > (10000000 - visits) / copies)
                throw std::runtime_error("Gerber expansion limit exceeded");
            // Reuse the local geometry of SR instances within this composition.
            // Blocks must replay every exposure, including clears against prior layers.
            std::vector<Paths64> unit;
            if (copies > 1) unit.reserve(l.features.size());
            for (int i = 0; i < l.columns; ++i)
                for (int j = 0; j < l.rows; ++j)
                {
                    size_t local = 0;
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
                        if (copies == 1)
                            emit(expand(doc, f, l));
                        else
                        {
                            if (!i && !j) unit.push_back(expand(doc, f, l));
                            emit(TranslatePaths(unit[local++], delta.x, delta.y));
                        }
                    }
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

std::optional<Rect64> GerberDocument::featureBounds(const Layer &layer, const Feature &feature) const
{
    // Transform the four corners of a block's local bounds, avoiding Boolean operations.
    std::map<int, std::optional<Rect64>> cache;
    auto visit = [&](auto &self, const Layer &l, const Feature &f, int depth) -> std::optional<Rect64> {
        if (depth > 64) throw std::runtime_error("Block nesting limit exceeded");
        if (f.kind != Feature::Kind::Flash && f.paths.empty()) return {};
        if (f.kind == Feature::Kind::Region) return GetBounds(f.paths);
        const auto &tool = tools.at(f.dCode);
        Paths shape;
        if (tool.shape == Shape::Block)
        {
            if (!cache.count(f.dCode))
            {
                std::optional<Rect64> box;
                for (const auto &child : blocks.at(f.dCode))
                    for (const auto &item : child.features)
                        if (auto b = self(self, child, item, depth + 1))
                        {
                            if (!box) box = b;
                            box->left = std::min(box->left, b->left);
                            box->top = std::min(box->top, b->top);
                            box->right = std::max(box->right, b->right);
                            box->bottom = std::max(box->bottom, b->bottom);
                        }
                cache[f.dCode] = box;
            }
            const auto &b = cache.at(f.dCode);
            if (!b) return {};
            shape.push_back(b->AsPath());
        }
        else shape = tool.footprint;
        if (shape.empty())
        {
            if (tool.shape == Shape::Circle && !tool.width && f.kind == Feature::Kind::Stroke)
                return GetBounds(f.paths);
            return {};
        }
        if (f.kind == Feature::Kind::Flash)
        {
            Transform(l).apply(shape, f.position);
            return GetBounds(shape);
        }
        auto box = GetBounds(f.paths);
        if (tool.shape == Shape::Circle)
        {
            auto r = int64_t(std::ceil(strokeRadius(tool, l)));
            return Rect64(box.left - r, box.top - r, box.right + r, box.bottom + r);
        }
        Transform(l).apply(shape, Point64{});
        const auto b = GetBounds(shape);
        return Rect64(box.left + b.left, box.top + b.top, box.right + b.right, box.bottom + b.bottom);
    };
    return visit(visit, layer, feature, 0);
}

void GerberDocument::compose()
{
    composed = false;
    if (boardBoundary.empty())
    {
        if (negative) throw std::runtime_error("Negative image requires a board boundary");
        copper = Composer(*this).run();
        composed = true;
        return;
    }
    compose(boardBoundary);
}

void GerberDocument::compose(const Paths &boundary)
{
    composed = false;
    auto board = normalizeBoundary(boundary);
    auto image = Composer(*this).run();
    // Apply global polarity only after LP and block exposure ordering is resolved.
    copper = negative ? Difference(board, image, FillRule::NonZero)
                      : Intersect(board, image, FillRule::NonZero);
    boardBoundary = std::move(board);
    composed = true;
}

GerberDocument GerberDocument::parse(std::string_view text, ParseOptions options)
{
    if (!(options.toleranceMm >= 1e-6 && options.toleranceMm <= 1))
        throw std::invalid_argument("Invalid Gerber tolerance");
    std::vector<char> bytes(text.begin(), text.end());
    GerberParser parser(bytes);
    auto board = parser.GetGerber();
    if (!board)
        throw std::runtime_error("Invalid or unsupported Gerber command near line " + std::to_string(parser.ErrorLine()));
    if (board->GetLayers().empty() && !board->IsNegative())
        throw std::runtime_error("Invalid or unsupported Gerber data");
    GerberDocument doc;
    doc.negative = board->IsNegative();
    doc.boardBoundary = std::move(options.boardBoundary);
    if (!options.autoCompose && !doc.boardBoundary.empty())
        doc.boardBoundary = normalizeBoundary(doc.boardBoundary);
    doc.toleranceMm = options.toleranceMm;
    if (!board->warnings.empty() && options.mode == ParseMode::Strict)
        throw std::runtime_error(board->warnings.front());
    doc.warnings = std::move(board->warnings);
    doc.inches = board->Unit() == UnitType::guInches;
    for (auto *a : board->GetApertureList())
        if (a && a->Type() == Aperture::tBlock)
            doc.tools.emplace(a->Code(), Tool{Shape::Block, {}});
        else if (a)
            doc.tools.emplace(a->Code(), Recorder{doc.toleranceMm}.capture(a));
    doc.fileAttributes = std::move(board->fileAttributes);
    for (const auto &[code, attrs] : board->toolAttributes)
        if (attrs) doc.tools.at(code).attributes = *attrs;
    doc.macros = std::move(board->macros);
    uint64_t nextId = 1;
    for (auto *src : board->GetLayers())
    {
        auto &layers = src->block ? doc.blocks[src->block] : doc.layers;
        layers.push_back(
            {src->GetName(), src->IsNegative(), src->count_x_, src->count_y_, nm({src->step_x_, src->step_y_}), {},
             src->mirror_x, src->mirror_y, src->rotation, src->scale});
        Recorder{doc.toleranceMm}.capture(src, layers.back(), nextId);
    }
    if (options.autoCompose) doc.compose();
    return doc;
}

GerberDocument GerberDocument::read(const std::filesystem::path &file, ParseOptions options)
{
    std::ifstream in(file, std::ios::binary);
    if (!in)
        throw std::runtime_error("Cannot open " + file.u8string());
    std::string data{std::istreambuf_iterator<char>(in), {}};
    if (in.bad()) throw std::runtime_error("Cannot read " + file.u8string());
    auto doc = parse(data, options);
    doc.source = file;
    return doc;
}
} // namespace gerber
