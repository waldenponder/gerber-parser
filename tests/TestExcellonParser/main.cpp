#include "ExcellonParser.h"
#include <iostream>
#include <stdexcept>

using namespace Clipper2Lib;
using Parser = gerber::ExcellonParser;
using Kind = gerber::DrillDocument::Kind;
void check(bool ok, const char *name)
{
    if (!ok)
        throw std::logic_error(name);
}
int main()
try
{
    const std::string header = "M48\nMETRIC,TZ,000.000\nT01C1.0\n%\nT01\n";
    auto holes = Parser::parse(header + "X-1000Y2000\nY4000\nG91\nX3000\nM30");
    check(holes.cuts.size() == 3 && holes.cuts[2].end == Point64(2000000, 4000000), "modal coordinates");
    check(std::abs(Area(holes.removed) / 1e12 - 2.356) < 0.02, "round hole area");
    auto inch = Parser::parse("M48\r\n;FILE_FORMAT=2:4\r\nINCH,LZ\r\nT02F10S100C.04\r\nM95\r\nT02\r\nX01Y005\r\nM30");
    check(inch.tools.at(2) == 1016000 && inch.cuts.at(0).end == Point64(25400000, 12700000), "inch LZ");
    auto fixed = Parser::parse(
        "M48\n; FORMAT={3:4/ absolute / metric / suppress leading zeros}\nMETRIC,TZ\nT1C0.6\n%\nT1\nX12345Y-1000\nM30");
    check(fixed.cuts.at(0).end == Point64(1234500, -100000), "header format");
    auto slot = Parser::parse(header + "X0Y0G85X3000Y0\nG85Y3.0\nM30");
    check(slot.cuts.size() == 2 && slot.cuts[0].kind == Kind::Slot && slot.cuts[1].start == Point64(3000000, 0),
          "slot endpoints");
    // Each rounded end is approximated to 0.002 mm.
    check(slot.tools.at(1) == 1000000 && slot.cuts[1].end == Point64(3000000, 3000000), "slot tool and end");
    check(std::abs(GetBounds(slot.removed).Height() - 4000000) <= 4000, "slot width");
    auto route = Parser::parse(header + "G00X0Y0\nM15\nG01X3000\nY2000\nG03X1000Y2000I-"
                                        "1000J0\nM16\nG00X10000Y0\nM15\nG02X12000Y0A1000\nM17\nG05\nX15000Y0\nM30");
    check(route.cuts.size() == 5 && route.cuts[2].kind == Kind::Counterclockwise &&
              route.cuts[3].kind == Kind::Clockwise && route.cuts[4].kind == Kind::Hole,
          "motion modes");
    check(route.cuts[3].center == Point64(11000000, 0) && route.removed.size() == 3, "arc center and rapid gap");
    check(std::abs(GetBounds(route.removed).bottom - 3500000) < 4000, "CCW sweep");
    auto ring = Parser::parse(header + "G00X2000Y0\nM15\nG02I-2000J0\nM16\nM30");
    check(ring.removed.size() == 2 && std::abs(Area(ring.removed) / 1e12 - 12.566) < 0.06, "full circle");
    for (auto bad : {"T99\nM30", "X0Y0", "G87X1\nM30", "X1G85\nM30", "G00X0\nM15\nG02X10A1\nM16\nM30", "M30\nX0",
                     "G00X0\nM15\nM30", "X1Y?\nM30"})
    {
        try
        {
            Parser::parse(header + "X0Y0\n" + bad);
        }
        catch (const std::runtime_error &e)
        {
            check(std::string(e.what()).find("line ") != std::string::npos, "line diagnostic");
            continue;
        }
        throw std::logic_error(bad);
    }
    return 0;
}
catch (const std::exception &e)
{
    std::cerr << e.what() << '\n';
    return 1;
}
