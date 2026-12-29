#include "ExcellonParser.h"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <cctype>
#include <set>

namespace gerber
{
namespace
{
using Doc = DrillDocument;
using Point = Doc::Point;
using Kind = Doc::Kind;
using Plating = Doc::Plating;
using View = std::string_view;
void require(bool ok, const char *reason)
{
    if (!ok)
        throw std::runtime_error(reason);
}
bool take(View &s, View prefix)
{
    if (s.substr(0, prefix.size()) != prefix)
        return false;
    s.remove_prefix(prefix.size());
    return true;
}
int integer(View &s)
{
    int n = 0;
    auto res = std::from_chars(s.data(), s.data() + s.size(), n);
    require(res.ec == std::errc{} && n >= 0, "Expected unsigned integer");
    s.remove_prefix(res.ptr - s.data());
    return n;
}
View number(View &s)
{
    size_t n = 0;
    if (!s.empty() && (s.front() == '-' || s.front() == '+'))
        ++n;
    bool dot = false, digit = false;
    while (n < s.size())
    {
        if (s[n] == '.' && !dot)
            dot = true;
        else if (s[n] >= '0' && s[n] <= '9')
            digit = true;
        else
            break;
        ++n;
    }
    require(digit, "Expected number");
    auto out = s.substr(0, n);
    s.remove_prefix(n);
    return out;
}
double decimal(View s)
{
    take(s, "+");
    double v = 0;
    auto res = std::from_chars(s.data(), s.data() + s.size(), v, std::chars_format::fixed);
    require(res.ec == std::errc{} && res.ptr == s.data() + s.size() && std::isfinite(v), "Invalid decimal");
    return v;
}

struct Reader
{
    Doc doc;
    size_t line = 0;
    // LZ retains leading zeros, so omitted digits belong on the right.
    bool units = false, header = false, ended = false, down = false, incremental = false;
    bool fixedFormat = false, fixedSuppression = false, hasFileFunction = false;
    bool tableOnly = false;
    Plating currentPlating = Plating::Unknown;
    std::set<int> definedHere;
    int tool = 0, mode = 5;
    Doc::Compensation compensation = Doc::Compensation::Off;
    bool startsRoute = false;
    Point pos{0, 0};
    void configure(const DrillParseOptions &options)
    {
        if (options.inches) setUnits(*options.inches, {});
        if (options.format) format(options.format->first, options.format->second);
        if (options.leadingZerosPresent) suppression(*options.leadingZerosPresent);
        for (const auto &[id, diameter] : options.externalTools)
        {
            require(id > 0 && diameter >= 2 && diameter < 10000000000LL, "Invalid external tool");
            doc.tools.emplace(id, diameter);
        }
    }
    double factor() const
    {
        return doc.inches ? 25400000. : Doc::perMm;
    }
    void format(int a, int b)
    {
        require(a >= 1 && a <= 7 && b >= 0 && b <= 8, "Invalid coordinate format");
        require((!fixedFormat && doc.cuts.empty()) || (doc.integerDigits == a && doc.decimalDigits == b),
                "Conflicting drill formats");
        fixedFormat = true;
        doc.integerDigits = a;
        doc.decimalDigits = b;
    }
    void suppression(bool leadingPresent)
    {
        require((!fixedSuppression && doc.cuts.empty()) || doc.leadingZerosPresent == leadingPresent,
                "Conflicting zero suppression");
        fixedSuppression = true;
        doc.leadingZerosPresent = leadingPresent;
    }
    void setUnits(bool inch, View s)
    {
        require(!units || doc.inches == inch, "Unit change within drill file");
        units = true;
        doc.inches = inch;
        if (!fixedFormat)
        {
            doc.integerDigits = inch ? 2 : 3;
            doc.decimalDigits = inch ? 4 : 3;
        }
        while (!s.empty())
        {
            require(take(s, ","), "Invalid unit declaration");
            auto field = s.substr(0, s.find(','));
            s.remove_prefix(field.size());
            if (field == "LZ") suppression(true);
            else if (field == "TZ") suppression(false);
            else
            {
                auto dot = field.find('.');
                require(dot != View::npos && field.find_first_not_of("0.") == View::npos && field.rfind('.') == dot,
                        "Invalid unit format");
                format(int(dot), int(field.size() - dot - 1));
            }
        }
    }
    int64_t coordinate(View &s) const
    {
        require(units, "Missing drill units");
        auto raw = number(s);
        double value = decimal(raw);
        if (raw.find('.') == View::npos)
        {
            int digits = int(raw.size()) - (raw.front() == '-' || raw.front() == '+');
            require(digits <= doc.integerDigits + doc.decimalDigits, "Coordinate exceeds declared format");
            value *= std::pow(10., doc.leadingZerosPresent ? doc.integerDigits - digits : -doc.decimalDigits);
        }
        require(std::abs(value) * factor() < 1e12, "Coordinate out of range");
        return std::llround(value * factor());
    }
    void setToolPlating(int id)
    {
        if (currentPlating == Plating::Unknown) return;
        require(doc.plating == Plating::Unknown || doc.plating == currentPlating, "Plating conflicts with file");
        auto entry = doc.toolPlating.emplace(id, currentPlating);
        require(entry.second || entry.first->second == currentPlating, "Conflicting tool plating");
    }
    void select(View s)
    {
        require(!down, "Tool change while cutting");
        int t = integer(s);
        if (s.empty())
        {
            require(!tableOnly, "Missing diameter in external tool table");
            if (header)
            {
                if (t != 0) setToolPlating(t);
                return;
            }
            require(t == 0 || doc.tools.count(t), "Undefined drill tool");
            tool = t;
            return;
        }
        bool defined = false;
        while (!s.empty())
        {
            char key = s.front();
            s.remove_prefix(1);
            double value = decimal(number(s));
            if (key == 'C')
            {
                require(units && t > 0 && value * factor() >= 2 && value * factor() < 1e10,
                        "Invalid drill diameter or units");
                require(definedHere.insert(t).second, "Duplicate drill tool");
                const auto diameter = std::llround(value * factor());
                auto entry = doc.tools.emplace(t, diameter);
                require(entry.second || entry.first->second == diameter, "External tool diameter conflict");
                setToolPlating(t);
                defined = true;
            }
            else
                require(key == 'F' || key == 'S' || key == 'B' || key == 'H', "Unsupported tool parameter");
        }
        if (!defined)
        {
            require(!tableOnly && doc.tools.count(t), "Missing drill diameter");
            setToolPlating(t);
        }
        if (!header)
            tool = t;
    }
    struct Words
    {
        std::optional<int64_t> x, y, i, j, a;
        bool xy() const
        {
            return x || y;
        }
        bool arc() const
        {
            return i || j || a;
        }
    };
    Words words(View &s) const
    {
        Words w;
        while (!s.empty())
        {
            char k = s.front();
            if (View("XYIJA").find(k) == View::npos)
                break;
            s.remove_prefix(1);
            auto &v = k == 'X' ? w.x : k == 'Y' ? w.y : k == 'I' ? w.i : k == 'J' ? w.j : w.a;
            require(!v, "Duplicate coordinate");
            v = coordinate(s);
        }
        return w;
    }
    Point target(const Words &w) const
    {
        Point p = incremental ? pos + Point(w.x.value_or(0), w.y.value_or(0))
                              : Point(w.x.value_or(pos.x), w.y.value_or(pos.y));
        require(std::abs(p.x) < 1000000000000LL && std::abs(p.y) < 1000000000000LL, "Position out of range");
        return p;
    }
    Point arcCenter(Point end, const Words &w) const
    {
        if (w.a)
        {
            require(!w.i && !w.j && *w.a > 0, "Invalid arc radius");
            auto chord = end - pos;
            double d = std::hypot(chord.x, chord.y), r = double(*w.a);
            require(d > 0 && d <= 2 * r + 1, "Impossible radius arc");
            double offset = std::sqrt(std::max(0., r * r - d * d / 4)) / d * (mode == 2 ? -1 : 1);
            return Point(std::llround((pos.x + end.x) * .5 - chord.y * offset),
                         std::llround((pos.y + end.y) * .5 + chord.x * offset));
        }
        auto center = pos + Point(w.i.value_or(0), w.j.value_or(0));
        auto a = pos - center, b = end - center;
        double r = std::hypot(a.x, a.y);
        require(r > 0 && b != Point(0, 0) &&
                    std::abs(r - std::hypot(b.x, b.y)) <=
                        std::max(2., std::min(5000., 2 * factor() * std::pow(10., -doc.decimalDigits))),
                "Inconsistent I/J arc");
        return center;
    }
    void cut(Kind kind, Point end, Point center = Point(0, 0))
    {
        require(tool != 0, "No drill tool selected");
        require((kind != Kind::Slot && kind != Kind::Line) || end != pos, "Zero length cut");
        doc.cuts.push_back({kind, tool, kind == Kind::Hole ? end : pos, end, center, line,
                            (kind == Kind::Hole || kind == Kind::Slot) ? Doc::Compensation::Off : compensation,
                            startsRoute});
        startsRoute = false;
        pos = end;
    }
    // R counts additional hits, and its pitch is incremental even in G90.
    void repeat(View s)
    {
        const int count = integer(s);
        require(count >= 1 && count <= 9999 && doc.cuts.size() + count <= 1000000, "Invalid repeat count");
        require(mode == 5 && !down && tool && !doc.cuts.empty() && doc.cuts.back().kind == Kind::Hole &&
                    doc.cuts.back().tool == tool && doc.cuts.back().end == pos, "Repeat requires a preceding hole");
        const auto w = words(s);
        Point step(w.x.value_or(0), w.y.value_or(0));
        require(s.empty() && !w.arc() && step != Point(0, 0), "Invalid repeat pitch");
        for (int i = 0; i < count; ++i)
        {
            const auto end = pos + step;
            require(std::abs(end.x) < 1000000000000LL && std::abs(end.y) < 1000000000000LL,
                    "Repeat position out of range");
            cut(Kind::Hole, end);
        }
    }
    // A G85 record can include both the initial positioning move and the slot endpoint.
    void motion(View s)
    {
        if (s == "G40" || s == "G41" || s == "G42")
        {
            require(!down, "Changing cutter compensation while cutting");
            compensation = s == "G40" ? Doc::Compensation::Off :
                           s == "G41" ? Doc::Compensation::Left : Doc::Compensation::Right;
            return;
        }
        while (s.substr(0, 3) != "G85" && take(s, "G"))
        {
            int g = integer(s);
            if (g == 90 || g == 91)
                incremental = g == 91;
            else
            {
                require(g <= 3 || g == 5, "Unsupported G code");
                require(!down || (g >= 1 && g <= 3), "Rapid or drill mode while cutting");
                if (g == 0 || g == 5) compensation = Doc::Compensation::Off;
                mode = g;
            }
            if (s.empty())
                return;
        }
        auto w = words(s);
        if (take(s, "G85"))
        {
            require(!down && !w.arc(), "Invalid G85 start");
            pos = target(w);
            auto end = words(s);
            require(end.xy() && !end.arc() && s.empty(), "Invalid G85 endpoint");
            cut(Kind::Slot, target(end));
            return;
        }
        if (take(s, "F"))
            number(s);
        require(s.empty() && (w.xy() || w.arc()), "Unsupported drill command");
        Point end = target(w);
        require(!w.arc() || mode == 2 || mode == 3, "Unexpected arc parameters");
        if (mode == 5)
            cut(Kind::Hole, end);
        else if (!down)
        {
            if (mode == 2 || mode == 3)
                arcCenter(end, w);
            pos = end;
        }
        else if (mode == 1)
            cut(Kind::Line, end);
        else
        {
            require(mode == 2 || mode == 3, "Cutting without interpolation mode");
            cut(mode == 2 ? Kind::Clockwise : Kind::Counterclockwise, end, arcCenter(end, w));
        }
    }
    static Plating platingOf(View value)
    {
        if (value == "PLATED" || value == "PTH") return Plating::Plated;
        if (value == "NONPLATED" || value == "NON_PLATED" || value == "NON-PLATED" || value == "NPTH")
            return Plating::NonPlated;
        return Plating::Unknown;
    }
    void layers(int from, int to)
    {
        require(from > 0 && to > 0 && from != to, "Invalid drill layer pair");
        // Some backdrills start at the bottom, so the order is significant.
        require(!doc.startLayer || (doc.startLayer == from && doc.endLayer == to), "Conflicting drill layers");
        doc.startLayer = from;
        doc.endLayer = to;
    }
    void attribute(View s)
    {
        if (!s.empty() && s.back() == '*') s.remove_suffix(1);
        if (take(s, "TF.FILEFUNCTION,"))
        {
            require(!hasFileFunction, "Duplicate drill file function");
            hasFileFunction = true;
            auto type = s.substr(0, s.find(','));
            doc.plating = platingOf(type);
            require(doc.plating != Plating::Unknown || type == "MIXEDPLATING" || type == "XPLATED",
                    "Invalid drill file function");
            s.remove_prefix(type.size());
            require(take(s, ","), "Missing drill layer pair");
            int from = integer(s);
            require(take(s, ","), "Missing drill end layer");
            layers(from, integer(s));
            if (!s.empty())
            {
                require(take(s, ","), "Invalid drill layer pair");
                auto subtype = platingOf(s.substr(0, s.find(',')));
                require(subtype == Plating::Unknown || subtype == doc.plating, "Conflicting drill plating");
            }
        }
        else if (take(s, "TA.APERFUNCTION,"))
            currentPlating = platingOf(s.substr(0, s.find(',')));
        else if (s == "TD" || s == "TD.APERFUNCTION")
            currentPlating = Plating::Unknown;
    }
    void command(View s)
    {
        if (ended && !s.empty() && s.front() == ';') return;
        if (take(s, ";#@!"))
        {
            attribute(s);
            return;
        }
        if (take(s, ";TYPE="))
        {
            currentPlating = platingOf(s);
            return;
        }
        if (take(s, ";LAYER_PAIR="))
        {
            int from = integer(s);
            require(take(s, ":") || take(s, "-") || take(s, ","), "Invalid LAYER_PAIR");
            layers(from, integer(s));
            require(s.empty(), "Invalid LAYER_PAIR");
            return;
        }
        // KiCad reports its fixed format and suppression in a header comment.
        if (take(s, ";FORMAT={"))
        {
            if (!s.empty() && std::isdigit(static_cast<unsigned char>(s.front())))
            {
                int a = integer(s);
                require(take(s, ":"), "Bad FORMAT");
                format(a, integer(s));
            }
            if (s.find("/METRIC/") != View::npos) setUnits(false, {});
            if (s.find("/INCH/") != View::npos) setUnits(true, {});
            if (s.find("/INCREMENTAL/") != View::npos) incremental = true;
            if (s.find("SUPPRESSTRAILING") != View::npos) suppression(true);
            if (s.find("SUPPRESSLEADING") != View::npos) suppression(false);
            return;
        }
        if (take(s, ";FILE_FORMAT=") || take(s, ";FILE_FORMAT:"))
        {
            int a = integer(s);
            require(take(s, ":"), "Bad FILE_FORMAT");
            format(a, integer(s));
            require(s.empty(), "Bad FILE_FORMAT");
            return;
        }
        s = s.substr(0, s.find(';'));
        if (s.empty())
            return;
        require(!ended, "Data after end of file");
        if (s == "M48")
        {
            require(!header && doc.cuts.empty(), "Misplaced header");
            header = true;
        }
        else if (s == "%" || s == "M95")
        {
            header = false;
            currentPlating = Plating::Unknown;
        }
        else if (s == "M30" || s == "M00")
        {
            require(!header && !down, "Incomplete drill file");
            ended = true;
        }
        else if (take(s, "METRIC"))
            setUnits(false, s);
        else if (take(s, "INCH"))
            setUnits(true, s);
        else if (s == "M71" || s == "M72")
            setUnits(s == "M72", {});
        else if (take(s, "T"))
            select(s);
        else if (s == "ICI,ON" || s == "ICI,OFF")
            incremental = s == "ICI,ON";
        else if (header)
            require(s == "FMAT,2" || s == "VER,1" || s == "DETECT,ON" || s == "DETECT,OFF",
                    "Unsupported header command");
        else if (tableOnly)
            require(false, "Unexpected command in tool table");
        else if (take(s, "R"))
            repeat(s);
        else if (s == "M15")
        {
            require(tool && !down && mode != 5, "Invalid cutter down");
            down = true;
            startsRoute = true;
        }
        else if (s == "M16" || s == "M17")
        {
            down = false;
            startsRoute = false;
        }
        else
            motion(s);
    }
};

std::string readBytes(const std::filesystem::path &file)
{
    std::ifstream in(file, std::ios::binary);
    if (!in)
        throw std::runtime_error("Cannot open " + file.u8string());
    std::string bytes{std::istreambuf_iterator<char>(in), {}};
    if (in.bad())
        throw std::runtime_error("Cannot read " + file.u8string());
    return bytes;
}

void readCommands(Reader &reader, View data, const DrillParseOptions &options)
{
    reader.configure(options);
    take(data, "\xef\xbb\xbf");
    try
    {
        while (!data.empty())
        {
            ++reader.line;
            auto n = data.find_first_of("\r\n");
            std::string s;
            for (unsigned char ch : data.substr(0, n))
                if (!std::isspace(ch))
                    s += char(std::toupper(ch));
            reader.command(s);
            if (n == View::npos)
                break;
            bool crlf = data.substr(n, 2) == "\r\n";
            data.remove_prefix(n + (crlf ? 2 : 1));
        }
        if (reader.tableOnly)
            require(!reader.definedHere.empty(), "Empty tool table");
        else
            require(reader.ended, "Missing M30");
        for (const auto &[id, diameter] : reader.doc.tools)
        {
            auto entry = reader.doc.toolPlating.emplace(id, reader.doc.plating);
            require(reader.doc.plating == Plating::Unknown || reader.doc.plating == entry.first->second,
                    "Conflicting file and tool plating");
        }
        // Only infer a file-wide value if every tool agrees and TF was absent.
        const auto &plating = reader.doc.toolPlating;
        if (!reader.hasFileFunction && !plating.empty() &&
            std::all_of(plating.begin(), plating.end(),
                        [&](const auto &t) { return t.second == plating.begin()->second; }))
            reader.doc.plating = plating.begin()->second;
    }
    catch (const std::runtime_error &e)
    {
        throw std::runtime_error("Excellon line " + std::to_string(reader.line) + ": " + e.what());
    }
}
} // namespace

std::map<int, int64_t> ExcellonParser::readToolTable(const std::filesystem::path &file, DrillParseOptions options)
{
    Reader reader;
    reader.tableOnly = true;
    require(options.externalTools.empty(), "Unexpected external tools while reading tool table");
    readCommands(reader, readBytes(file), options);
    return std::move(reader.doc.tools);
}

DrillDocument ExcellonParser::parse(std::string_view data, DrillParseOptions options)
{
    Reader reader;
    readCommands(reader, data, options);
    for (const auto &[tool, radius] : options.compensationRadii)
        require(tool > 0 && radius >= 0 && radius < 10000000000LL, "Invalid cutter compensation radius");
    reader.doc.compensationRadii = std::move(options.compensationRadii);
    if (options.autoCompose) reader.doc.compose();
    return std::move(reader.doc);
}

DrillDocument ExcellonParser::read(const std::filesystem::path &file, DrillParseOptions options)
{
    auto doc = parse(readBytes(file), std::move(options));
    doc.source = file;
    return doc;
}
} // namespace gerber
