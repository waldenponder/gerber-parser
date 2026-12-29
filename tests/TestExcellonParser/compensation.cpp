#include "ExcellonParser.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace Clipper2Lib;
using Parser = gerber::ExcellonParser;
using Side = gerber::DrillDocument::Compensation;
void check(bool ok, const char *name)
{
    if (!ok) throw std::logic_error(name);
}

int main()
try
{
    const std::string header = "M48\nMETRIC,TZ,000.000\nT01C2\n%\nT01\nG00X0Y0\n";
    auto read = [&](std::string data, gerber::DrillParseOptions opts = {}) {
        return Parser::parse(header + data + "\nM30", opts);
    };
    const std::string line = "\nM15\nG01X10.0Y0\nM16";
    auto left = read("G41" + line);
    auto right = read("G42" + line);
    check(left.cuts.at(0).compensation == Side::Left && left.cuts[0].start == Point64(0, 0) &&
          left.cuts[0].end == Point64(10000000, 0), "raw route");
    check(GetBounds(left.removed).top == 0 && GetBounds(left.removed).bottom == 2000000 &&
          GetBounds(right.removed).top == -2000000 && GetBounds(right.removed).bottom == 0, "side");
    auto straight = read("G41\nG40" + line);
    check(GetBounds(straight.removed).top == -1000000, "G40");
    check(read("G42\nG00X0" + line).removed == straight.removed, "G00 resets compensation");
    gerber::DrillParseOptions opts;
    opts.autoCompose = false;
    opts.compensationRadii[1] = 250000;
    auto edit = read("G41" + line, opts);
    check(!edit.composed && edit.removed.empty(), "deferred");
    edit.compose();
    check(GetBounds(edit.removed).top == -750000, "custom radius");
    edit.compensationRadii.clear();
    edit.compose();
    check(edit.removed == left.removed, "repeatable composition");
    auto corner = read("G41\nM15\nG01X10.0\nY10.0\nM16");
    check(GetBounds(corner.removed).right == 10000000 && GetBounds(corner.removed).top == 0,
          "trim inner corner");
    auto outer = read("G42\nM15\nG01X10.0\nY10.0\nM16");
    check(std::abs(GetBounds(outer.removed).right - 12000000) < 5000 && outer.removed.size() == 1,
          "round outer corner");
    auto square = read("G41\nM15\nG01X10.0\nY10.0\nX0\nY0\nM16");
    check(square.removed.size() == 2 && std::abs(GetBounds(square.removed).Width() - 10000000) < 5000,
          "closed route");
    for (auto data : {"G41\nM15\nG03I3.0J0\nM16", "G42\nM15\nG02I3.0J0\nM16"})
    {
        auto ring = read(data);
        check(ring.removed.size() == 2 && std::abs(Area(ring.removed) / 1e12 - 25.1327) < .08,
              "inner circle");
    }
    auto separate = read("G41" + line + "\nM15\nG01Y10.0\nM17");
    check(separate.cuts.at(1).startsRoute && GetBounds(separate.removed).right > 10995000, "separate plunges");
    for (auto bad : {"M15\nG41\nM16", "G41\nM15\nG03I1.0J0\nM16", "G41\nM15\nG01X10.0\nX0\nM16"})
    {
        try { read(bad); }
        catch (const std::runtime_error &e)
        {
            check(std::string(e.what()).find("line ") != std::string::npos, "diagnostic");
            continue;
        }
        throw std::logic_error("invalid compensation accepted");
    }
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << e.what() << '\n';
    return 1;
}
