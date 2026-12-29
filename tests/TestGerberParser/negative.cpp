#include "GerberDocument.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace
{
using namespace Clipper2Lib;
using Doc = gerber::GerberDocument;
const std::string header = "%FSLAX24Y24*%%MOMM*%";
const std::string stroke = header + "%ADD10C,0.2*%D10*";

void check(bool ok, const char *message)
{
    if (!ok) throw std::logic_error(message);
}

template<class F> void rejects(F action, const char *message)
{
    try { action(); }
    catch (const std::runtime_error &) { return; }
    catch (const std::invalid_argument &) { return; }
    throw std::logic_error(message);
}

Path64 box(int64_t x, int64_t y, int64_t w, int64_t h)
{
    return Rect64(x * 1000000, y * 1000000, (x+w) * 1000000, (y+h) * 1000000).AsPath();
}

void images()
{
    gerber::ParseOptions options;
    const auto slot = Rect64(3500000,3500000,4500000,4500000).AsPath();
    options.boardBoundary = {box(-5,-5,10,10), slot};
    const auto image = header + "%IPNEG*%%ADD10R,6X6*%%ADD11R,2X2*%%ADD12R,1X1*%"
        "D10*X0Y0D03*%LPC*%D11*X0Y0D03*%LPD*%D12*X0Y0D03*X200000Y0D03*M02*";
    rejects([&] { Doc::parse(image); }, "negative image needs a boundary");
    auto negative = Doc::parse(image, options);
    check(negative.negative && negative.composed && Area(negative.copper) == 66e12,
          "subtract ordered image from board with slot");
    auto expected = Doc::normalizeBoundary({box(-5,-5,10,10), slot, box(-3,-3,6,6),
                                            box(-1,-1,2,2), Rect64(-500000,-500000,500000,500000).AsPath()});
    check(Xor(expected, negative.copper, FillRule::NonZero).empty(), "negative contour positions");
    negative.compose();
    check(Area(negative.copper) == 66e12, "recomposition retains boundary");
    negative.compose({box(-4,-4,8,8)});
    check(Area(negative.copper) == 31e12, "replacement boundary");

    auto empty = Doc::parse(header + "%IPNEG*%M02*", options);
    check(Area(empty.copper) == 99e12, "blank negative fills the board except internal openings");
    auto positive = Doc::parse(header + "%IPPOS*%%ADD10R,4X4*%D10*X50000Y0D03*M02*", options);
    check(!positive.negative && Area(positive.copper) == 8e12, "clip positive layer to board");
    gerber::ParseOptions lazy;
    lazy.autoCompose = false;
    auto deferred = Doc::parse(image, lazy);
    check(deferred.negative && !deferred.composed && deferred.copper.empty(), "deferred negative");
    rejects([&] { deferred.compose(); }, "deferred compose needs a boundary");
    deferred.compose(options.boardBoundary);
    check(Xor(expected, deferred.copper, FillRule::NonZero).empty(), "late boundary");
}

void profiles()
{
    gerber::ParseOptions lazy;
    lazy.autoCompose = false;
    auto outline = [&](const std::string &s) { return Doc::parse(stroke + s + "M02*", lazy).boardOutline(); };
    auto rings = outline("X0Y0D02*X50000D01*X0Y30000D02*X50000D01*"
                         "X0Y0D02*Y30000D01*X50000Y30000D02*Y0D01*"
                         "G36*X10000Y10000D02*X20000D01*Y20000D01*X10000D01*Y10000D01*G37*");
    check(rings.size() == 2 && Area(rings) == 14e12 && GetBounds(rings).Width() == 5000000,
          "stitch reversed unordered centerlines, region cutout");
    auto zero = Doc::parse(header + "%ADD10C,0*%D10*X0Y0D02*X20000D01*Y10000D01*X0D01*Y0D01*M02*");
    check(zero.copper.empty() && Area(zero.boardOutline()) == 2e12, "zero diameter profile");
    auto round = outline("G75*X10000Y0D02*G03I-10000J0D01*");
    check(std::abs(Area(round) / 1e12 - 3.141593) < .012, "circular profile");
    auto repeated = outline("%SRX2Y1I4J0*%X0Y0D02*X20000D01*Y10000D01*X0D01*Y0D01*%SR*%");
    check(repeated.size() == 2 && Area(repeated) == 4e12 && GetBounds(repeated).Width() == 6000000,
          "step and repeat islands");
    for (const char *bad : {"X0Y0D02*X10000D01*", "X0Y0D03*",
                            "%ABD20*%D10*X0Y0D03*%AB*%D20*X0Y0D03*",
                            "X0Y0D02*X10000D01*X0Y0D02*Y10000D01*X0Y0D02*X-10000D01*",
                            "G36*X0Y0D02*X10000D01*Y10000D01*G37*",
                            "%LPC*%X0Y0D02*X20000D01*Y10000D01*X0D01*Y0D01*"})
        rejects([&] { outline(bad); }, "ambiguous or open profile");
    auto ambiguous = Doc::parse(stroke + "X0Y0D02*X10000D01*Y10000D01*X0Y1D01*"
                                           "X0Y-1D02*X-10000D01*Y-10000D01*X0Y-2D01*M02*", lazy);
    rejects([&] { ambiguous.boardOutline(300); }, "do not guess between near endpoints");

    // Real CAM panels. The first contains 224 rectangular openings, the second
    // contains a 170 nm x 940 nm endpoint mismatch at the upper-right corner.
    const std::filesystem::path dir(FIXTURES);
    auto panel = Doc::read(dir / "2301113987c.rout", lazy).boardOutline();
    check(panel.size() == 225 && std::abs(Area(panel)/1e12 - 9158.185398) < .01, "panel geometry");
    auto gapped = Doc::read(dir / "2301115633.rout", lazy);
    rejects([&] { gapped.boardOutline(); }, "exact closure is the default");
    rejects([&] { gapped.boardOutline(900); }, "respect gap limit");
    auto repaired = gapped.boardOutline(1000);
    check(repaired.size() == 91 && GetBounds(repaired).Height() == 95000000, "opt-in panel join");
}

void invalidBoundaries()
{
    for (const Paths64 &bad : std::vector<Paths64>{
             {}, {{}}, {{{0,0}, {100,0}, {200,0}}},
             {{{0,0}, {100,100}, {0,80}, {100,0}}},
             {{{0,0}, {100,0}, {50,0}, {50,100}, {0,100}}},
             {box(0,0,4,4), box(2,2,4,4)}, {box(0,0,4,4), box(2,0,1,1)},
             {box(0,0,4,4), box(0,0,4,4)}})
        rejects([&] { Doc::normalizeBoundary(bad); }, "invalid board polygon accepted");
}
} // namespace

int main()
try
{
    images();
    profiles();
    invalidBoundaries();
    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
