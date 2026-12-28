#include "ExcellonParser.h"
#include <charconv>
#include <cmath>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <cctype>

namespace gerber
{
namespace
{
using Doc = DrillDocument;
using Point = Doc::Point;
using Kind = Doc::Kind;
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
    int tool = 0, mode = 5;
    Point pos{0, 0};
    double factor() const
    {
        return doc.inches ? 25400000. : Doc::perMm;
    }
    void format(int a, int b)
    {
        require(a >= 1 && a <= 7 && b >= 0 && b <= 8, "Invalid coordinate format");
        doc.integerDigits = a;
        doc.decimalDigits = b;
    }
    void setUnits(bool inch, View s)
    {
        require(!units || doc.inches == inch, "Unit change within drill file");
        units = true;
        doc.inches = inch;
        if (!doc.integerDigits)
            format(inch ? 2 : 3, inch ? 4 : 3);
        while (!s.empty())
        {
            require(take(s, ","), "Invalid unit declaration");
            if (take(s, "LZ"))
                doc.leadingZerosPresent = true;
            else if (take(s, "TZ"))
                doc.leadingZerosPresent = false;
            else
            {
                auto dot = s.find('.');
                require(dot != View::npos && s.find_first_not_of("0.") == View::npos && s.rfind('.') == dot,
                        "Invalid unit format");
                format(int(dot), int(s.size() - dot - 1));
                break;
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
    void select(View s)
    {
        require(!down, "Tool change while cutting");
        int t = integer(s);
        if (s.empty())
        {
            if (header)
                return;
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
                require(doc.tools.emplace(t, std::llround(value * factor())).second, "Duplicate drill tool");
                defined = true;
            }
            else
                require(key == 'F' || key == 'S' || key == 'B' || key == 'H', "Unsupported tool parameter");
        }
        require(defined, "Missing drill diameter");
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
        doc.cuts.push_back({kind, tool, kind == Kind::Hole ? end : pos, end, center, line});
        pos = end;
    }
    // A G85 record can include both the initial positioning move and the slot endpoint.
    void motion(View s)
    {
        while (s.substr(0, 3) != "G85" && take(s, "G"))
        {
            int g = integer(s);
            if (g == 90 || g == 91)
                incremental = g == 91;
            else
            {
                require(g <= 3 || g == 5, "Unsupported G code");
                require(!down || (g >= 1 && g <= 3), "Rapid or drill mode while cutting");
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
    void command(View s)
    {
        // KiCad reports its fixed format and suppression in a header comment.
        if (take(s, ";FORMAT={"))
        {
            if (!s.empty() && std::isdigit(static_cast<unsigned char>(s.front())))
            {
                int a = integer(s);
                require(take(s, ":"), "Bad FORMAT");
                format(a, integer(s));
            }
            if (s.find("SUPPRESSTRAILING") != View::npos)
                doc.leadingZerosPresent = true;
            if (s.find("SUPPRESSLEADING") != View::npos)
                doc.leadingZerosPresent = false;
            return;
        }
        if (take(s, ";FILE_FORMAT="))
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
            header = false;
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
        else if (s == "M15")
        {
            require(tool && !down && mode != 5, "Invalid cutter down");
            down = true;
        }
        else if (s == "M16" || s == "M17")
            down = false;
        else
            motion(s);
    }
};
} // namespace

DrillDocument ExcellonParser::parse(std::string_view data)
{
    Reader reader;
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
        require(reader.ended, "Missing M30");
    }
    catch (const std::runtime_error &e)
    {
        throw std::runtime_error("Excellon line " + std::to_string(reader.line) + ": " + e.what());
    }
    reader.doc.compose();
    return std::move(reader.doc);
}

DrillDocument ExcellonParser::read(const std::filesystem::path &file)
{
    std::ifstream in(file, std::ios::binary);
    if (!in)
        throw std::runtime_error("Cannot open " + file.u8string());
    std::string bytes{std::istreambuf_iterator<char>(in), {}};
    if (in.bad())
        throw std::runtime_error("Cannot read " + file.u8string());
    auto doc = parse(bytes);
    doc.source = file;
    return doc;
}
} // namespace gerber
