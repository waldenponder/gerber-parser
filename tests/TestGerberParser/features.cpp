#include "GerberDocument.h"
#include "ExcellonParser.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace Clipper2Lib;
using Doc = gerber::GerberDocument;
const std::string header = "%FSLAX24Y24*%\n%MOMM*%\n";

void check(bool ok, const std::string &msg)
{
    if (!ok) throw std::logic_error(msg);
}

void rejects(const std::string &data)
{
    try { Doc::parse(data); }
    catch (const std::runtime_error &) { return; }
    throw std::logic_error("unexpected success: " + data);
}

void Macro()
{
    auto flash = [](const std::string &body, const std::string &base = "") {
        return Doc::parse(header + "%AMTEST*" + body + "%%ADD10TEST*%" + base + "D10*X0Y0D03*M02*").copper;
    };
    const std::string ring = "1,1,4,0,0*1,0,2,0,0*";
    auto paths = flash(ring);
    check(flash("0 ring with subtractive primitive*" + ring) == paths, "AM comment");
    auto param = Doc::parse(header + "%AMCUT*21,1,4,4,0,0,0*4,$1,4,-1,-1,1,-1,1,1,-1,1,-1,-1,0*%"
                                    "%ADD10CUT,0*%D10*X0Y0D03*M02*");
    check(Area(param.copper) == 12e12, "outline exposure parameter");
    check(paths.size() == 2 && std::abs(Area(paths) / 1e12 - 9.425) < .03, "annulus");
    check(flash("1,1,4,0,0*" + ring).size() == 2, "overlapping positives");
    check(Area(flash("21,1,4,4,0,0,0*4,0,4,-1,-1,1,-1,1,1,-1,1,-1,-1,0*")) == 12e12,
          "clear outline primitive");
    check(flash(ring + "1,1,1,0,0*").size() == 3, "island");
    check(flash("1,1,4,0,0*1,0,2,6,0*").size() == 1, "isolated clear");
    check(Area(flash(ring, "%ADD11R,6X6*%D11*X0Y0D03*")) == 36e12, "preserve background");
    check(Area(flash("21,1,4,4,0,0,0*21,0,2,2,0,0,0*")) == 12e12, "outline subtraction");
}

void Coordinates()
{
    const std::string body = "%ADD10C,0.2*%D10*X10000Y20000D03*X10000D03*Y-10000D03*G90*X0D03*M02*";
    for (auto data : {header + "G91*" + body, "%FSLIX24Y24*%%MOMM*%" + body})
    {
        auto d = Doc::parse(data);
        const auto &f = d.layers.at(0).features;
        check(f.size() == 4 && f[1].position == Point64(2000000, 2000000) &&
              f[2].position == Point64(2000000, 1000000) && f[3].position == Point64(0, 1000000),
              "incremental, omitted axis, absolute reset");
    }
    const auto tail = "%ADD10C,1*%D10*X0Y0D03*M02*";
    for (auto cmd : {"OFA1.0", "SFA2B1", "MIA1", "IR90", "ASAYBX", "IJA1"})
    {
        auto text = header + "%" + cmd + "*%" + tail;
        rejects(text);
        auto d = Doc::parse(text, {gerber::ParseMode::Compatible});
        check(d.warnings.size() == 1 && d.warnings[0].find(cmd) != std::string::npos &&
              d.warnings[0].find("line 3") != std::string::npos, "legacy diagnostic");
    }
    check(Doc::parse(header + "%IR0*IPPOS*OFA0B0*MIA0B0*SFA1B1*%" + tail).warnings.empty(), "identity");
    rejects(header + "%IR0*IPNEG*%" + tail);
    rejects(header + "%SFA?*%" + tail);
}

void Arcs()
{
    const std::string prefix = header + "%ADD10C,0.1*%D10*X10000Y0D02*";
    const auto quarter = prefix + "G74*G03X0Y10000I10000J0D01*M02*";
    auto q = Doc::parse(quarter);
    auto &path = q.layers.at(0).features.at(0).paths.at(0);
    check(path.back() == Point64(0, 1000000) && path[1].y > 0, "single quadrant");
    gerber::ParseOptions options;
    options.toleranceMm = 0.0001;
    auto fine = Doc::parse(quarter, options);
    const auto &points = fine.layers.at(0).features.at(0).paths.at(0);
    check(points.size() > path.size(), "curve tolerance");
    for (size_t i = 1; i < points.size(); ++i)
        check(std::abs(std::hypot(points[i].x + points[i-1].x, points[i].y + points[i-1].y) / 2.
                       - 1000000) <= 101, "chord error");
    auto circle = Doc::parse(prefix + "G75*G02I-10000J0D01*M02*");
    check(circle.copper.size() == 2 && std::abs(Area(circle.copper)/1e12 - .6283) < .005, "full circle");
    auto major = Doc::parse(prefix + "G75*G02X0Y10000I-10000J0D01*M02*");
    check(GetBounds(major.copper).left < -1040000, "major sweep");
    auto rounded = Doc::parse(prefix + "G75*G03X0Y10001I-10000J0D01*M02*");
    check(rounded.layers[0].features[0].paths[0].back() == Point64(0,1000100), "rounded endpoint");
    auto zero = Doc::parse(prefix + "G74*G03I10000J0D01*G01X20000Y0D01*M02*");
    check(zero.layers[0].features.size() == 1 && zero.layers[0].features[0].segments.size() == 1,
          "zero sweep in G74");
    auto smooth = Doc::parse(prefix + "G75*G03X0Y10040I-10000J0D01*M02*");
    const auto &v = smooth.layers.at(0).features.at(0).paths.at(0);
    const auto &mid = v.at(v.size()/2);
    check(std::abs(std::hypot(mid.x, mid.y) - 1002000) < 200, "rounded radius interpolation");
    rejects(prefix + "G01X20000D01*G75*G03X20000Y0I0J0D01*M02*");
    for (auto cmd : {"G75*G03X0Y20000I-10000J0", "G75*G03X0Y10000I0J0",
                     "G74*G03X0Y10000I-10000J0", "G74*G03X-10000Y0I10000J0", "G75*G02X0Y0I-10000J0"})
        rejects(prefix + cmd + "D01*M02*");
}

void Deferred()
{
    gerber::ParseOptions options;
    options.autoCompose = false;
    const auto text = header + "%ADD10R,1X2*%D10*X0Y0D03*M02*";
    try
    {
        Doc::parse(header + "%ADD10C,1*%%SRX0Y1I1J0*%D10*X0Y0D03*M02*", options);
        throw std::logic_error("accepted invalid deferred SR");
    }
    catch (const std::runtime_error &) {}
    auto scaled = Doc::parse(header + "%ADD10C,1*%%LS1000000000000000*%D10*X0Y0D02*X10000D01*M02*", options);
    try
    {
        const auto &l = scaled.layers.back();
        scaled.featureBounds(l, l.features.at(0));
        throw std::logic_error("accepted out-of-range radius");
    }
    catch (const std::runtime_error &) {}
    auto d = Doc::parse(text, options);
    check(!d.composed && d.copper.empty() && d.layers.at(0).features.size() == 1, "deferred features");
    d.compose();
    check(d.composed && d.copper == Doc::parse(text).copper, "eager equivalence");
    d.layers.at(0).features.at(0).position.x = 4000000;
    d.compose();
    check(GetBounds(d.copper).left == 3500000 && Area(d.copper) == 2e12, "rebuild after edit");
    auto path = std::filesystem::path(FIXTURES) / "2301115633lg.dat";
    auto file = Doc::read(path, options);
    check(file.source == path && !file.composed && file.copper.empty(), "deferred read");
    file.compose();
    check(file.copper == Doc::read(path).copper, "read equivalence");
    auto blank = Doc::read(path.parent_path() / "blend2d_unit_negative.gbr");
    check(blank.composed && blank.copper.empty(), "blank vs deferred");
    const auto drill = "M48\nMETRIC,TZ\nT1C1\n%\nT1\nX0Y0\nM30";
    auto holes = gerber::ExcellonParser::parse(drill, {false});
    check(!holes.composed && holes.cuts.size() == 1 && holes.removed.empty(), "deferred holes");
    holes.compose();
    check(holes.composed && holes.removed == gerber::ExcellonParser::parse(drill).removed, "hole equivalence");
}

void Features()
{
    const auto data = header + "%ADD10C,0.4*%\n%ADD11R,3X4X0.5*%\n%ADD12P,2X6X-30*%\n"
        "%AMRING*1,1,$1,0,0*1,0,$2,0,0*%\n%ADD13RING,4X2*%\n"
        "D10*G75*X0Y0D02*\nX10000Y0D01*\nG03X0Y10000I-10000J0D01*\n"
        "G01*D11*X20000Y30000D03*\nG36*X0Y0D02*X10000Y0D01*Y10000D01*X0Y0D01*G37*M02*";
    auto d = Doc::parse(data);
    const auto &l = d.layers.at(0);
    const auto &f = l.features;
    check(f.size() == 3 && f[0].line == 9 && f[1].line == 11 && f[2].line == 12, "source lines");
    check(f[0].id == 1 && f[1].id == 2 && f[2].id == 3, "IDs");
    check(f[0].segments.size() == 2 && f[0].segments.front().kind == Doc::Segment::Kind::Line,
          "retain original line");
    const auto &arc = f[0].segments.back();
    check(arc.kind == Doc::Segment::Kind::Arc && arc.center == Point64(0, 0) &&
          arc.start == Point64(1000000, 0) && arc.end == Point64(0, 1000000) &&
          std::abs(arc.sweepDegrees - 90) < 1e-8, "original arc");
    check(f[2].segments.size() == 3 && f[2].segments.back().contour == 0, "region segments");
    auto b = d.featureBounds(l, f[1]).value();
    check(b.left == 500000 && b.bottom == 5000000 && d.featureBounds(l, f[0])->left == -200000, "bounds");
    auto cr = Doc::parse("%FSLAX24Y24*%\r%MOMM*%\r\n%ADD10C,1*%\rD10*X0Y0D03*M02*");
    check(cr.layers.at(0).features.at(0).line == 4, "mixed line endings");
    auto &t = d.tools.at(11);
    check(t.width == 3000000 && t.height == 4000000 && t.holeWidth == 500000 && t.roundHole, "tool");
    check(d.tools.at(12).vertices == 6 && d.tools.at(12).rotation == -30, "polygon");
    check(d.macros.at("RING").find("$1") != std::string::npos && d.tools.at(13).macroName == "RING" &&
          d.tools.at(13).modifiers == std::vector<double>{4., 2.}, "macro arguments");
    d.compose();
    check(f[2].id == Doc::parse(data).layers[0].features[2].id, "stable IDs");
    auto inch = Doc::parse("%FSLAX24Y24*%%MOIN*%%ADD10C,0.1*%D10*X0Y0D03*M02*");
    check(inch.tools.at(10).width == 2540000, "inch tool");
    auto block = Doc::parse(header + "%ADD10R,2X1*%%ABD11*%D10*X0Y0D03*%AB*%%LR90*%D11*X0Y0D03*M02*");
    auto &last = block.layers.back();
    check(last.features.at(0).id != block.blocks.at(11).at(0).features.at(0).id &&
          block.featureBounds(last, last.features[0])->Width() == 1000000, "rotated block");
}

void X2()
{
    const auto data = header +
        "%TF.FileFunction,Copper,L1,Top*%%TF.FilePolarity,Positive*%"
        "G04 #@! TA.AperFunction,ViaPad*%ADD10C,0.2*%%TD.AperFunction*%"
        "%ADD11R,2X1*%D10*%TO.N,GND*%%TO.C,U1*%%TO.P,U1,1,IN*%X0Y0D03*"
        "%TD.P*%%TO.N,VCC*%X10000Y0D03*%TD*%D11*X20000Y0D03*"
        "%TA.AperFunction,Conductor*%%TO.N,PLANE*%G36*X0Y0D02*X0Y10000D01*"
        "X10000Y0D01*X0Y0D01*G37*%TD*%M02*";
    auto d = Doc::parse(data);
    gerber::ParseOptions opts;
    opts.autoCompose = false;
    auto lazy = Doc::parse(data, opts);
    check(lazy.fileAttributes == d.fileAttributes && lazy.layers[0].features.at(0).attributes ==
          d.layers[0].features.at(0).attributes && lazy.copper.empty(), "deferred X2");
    check(d.fileAttributes.at(".FileFunction") == std::vector<std::string>{"Copper","L1","Top"} &&
          d.fileAttributes.at(".FilePolarity").at(0) == "Positive", "file attributes");
    const auto &f = d.layers.at(0).features;
    check(d.apertureAttributes(f.at(0)).at(".AperFunction").at(0) == "ViaPad" &&
          d.tools.at(11).attributes.empty(), "TA at aperture creation");
    check(f[0].attributes.at(".P").size() == 3 && f[0].attributes.at(".N")[0] == "GND", "pin and net");
    check(f[1].attributes.at(".C")[0] == "U1" && !f[1].attributes.count(".P") &&
          f[1].attributes.at(".N")[0] == "VCC" && f.at(2).attributes.empty(), "TD named and all");
    check(d.apertureAttributes(f.at(3)).at(".AperFunction")[0] == "Conductor" &&
          f[3].attributes.at(".N")[0] == "PLANE", "region attribute snapshot");

    auto split = Doc::parse(header + "%ADD10C,0.2*%D10*G75*%TO.N,A*%X0Y0D02*X10000Y0D01*"
                                     "%TO.N,B*%G03*X0Y10000I-10000J0D01*M02*");
    const auto &s = split.layers[0].features;
    check(s.size() == 2 && s[0].attributes.at(".N")[0] == "A" && s[1].attributes.at(".N")[0] == "B" &&
          s[0].paths[0].back() == s[1].paths[0].front(), "net change in stroke");
    auto custom = Doc::parse(header + "%TFNote,A\\u002CB,,\\u03BC,\\U0001F600,*%G04 #@! TFTag*"
                                      "%ADD10C,1*%%TAUser,block*%%ABD20*%%TD*%D10*X0Y0D03*"
                                      "%AB*%D20*X0Y0D03*M02*");
    check(custom.fileAttributes.at("Note") == std::vector<std::string>{"A,B","","\xCE\xBC","\xF0\x9F\x98\x80",""}
          && custom.fileAttributes.at("Tag").empty(), "fields, empty values and UTF-8");
    check(custom.tools.at(20).attributes.at("User")[0] == "block", "AB snapshot");
    for (auto bad : {"%TF*%", "%TF,A*%", "%TO.N,A*%%TA.N,B*%", "%TFUser*%%TFUser*%",
                     "%TFName*%%TDName*%", "%TD.N,A*%", "%TO.N,\\uX012*%", "%TFX,\\U00110000*%",
                     "%TA9foo*%", "G36*%TO.N,GND*%G37*"})
        rejects(header + bad + "%ADD10C,1*%D10*X0Y0D03*M02*");
}

void Composition()
{
    // Compare against an explicitly expanded panel. Repeated block clears must
    // still erase earlier flashes, even between ordinary cached primitives.
    const std::string setup = header + "%ADD10R,4X4*%%ADD11R,2X2*%%ADD12C,0.2*%"
        "%ABD20*%%LPC*%D11*X0Y0D03*%LPD*%%AB*%";
    auto group = [](int x, int y) {
        auto pt = [](int x, int y) { return "X" + std::to_string(x) + "Y" + std::to_string(y); };
        return "D10*" + pt(x,y) + "D03*D20*" + pt(x,y) + "D03*D12*" +
               pt(x-20000,y) + "D02*" + pt(x+20000,y) + "D01*";
    };
    auto d = Doc::parse(setup + "%SRX3Y2I5J5*%" + group(0,0) + "%SR*%M02*");
    std::string flat = setup;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 2; ++j) flat += group(50000*i, 50000*j);
    check(Xor(d.copper, Doc::parse(flat + "M02*").copper, FillRule::NonZero).empty(), "SR versus flat");
    auto before = d.copper;
    d.tools.at(11).footprint = {Rect64(-500000,-500000,500000,500000).AsPath()};
    d.compose();
    check(Area(d.copper) > Area(before), "no stale repeat cache after tool edit");

    // Use full unpartitioned Clipper operations as the oracle. The test spans
    // both intersecting and disjoint boxes, including entire nested holes.
    const std::string pads = header + "%ADD10C,3X1*%%ADD11R,1X1*%%ADD12R,0.4X0.4*%"
        "%SRX12Y9I4J4*%D10*X0Y0D03*%SR*%";
    auto dark = Doc::parse(pads + "M02*").copper;
    check(dark.size() == 216, "annular panel");
    auto box = [](int64_t x, int64_t y, int64_t r) {
        return Rect64(x-r,y-r,x+r,y+r).AsPath();
    };
    Paths64 erase;
    std::string clear = "%LPC*%D11*";
    for (int k = 0; k < 12; ++k)
    {
        erase.push_back(box(4000000*k+1300000,0,500000));
        clear += "X" + std::to_string(40000*k+13000) + "Y0D03*";
    }
    Paths64 add{box(0,0,200000), box(1000000,0,200000), box(80000000,0,200000)};
    auto expected = Union(Difference(dark, erase, FillRule::NonZero), add, FillRule::NonZero);
    auto actual = Doc::parse(pads + clear + "%LPD*%D12*X0Y0D03*X10000Y0D03*X800000Y0D03*M02*");
    check(expected.size() == actual.copper.size() &&
          Xor(expected, actual.copper, FillRule::NonZero).empty(), "indexed composition versus full clipping");
}

int main(int argc, char **argv)
try
{
    const std::string which = argc > 1 ? argv[1] : "";
    if (which == "Macro") { Macro(); return 0; }
    if (which == "Coordinates") { Coordinates(); return 0; }
    if (which == "Arcs") { Arcs(); return 0; }
    if (which == "Deferred") { Deferred(); return 0; }
    if (which == "Features") { Features(); return 0; }
    if (which == "X2") { X2(); return 0; }
    if (which == "Composition") { Composition(); return 0; }
    throw std::logic_error("unknown test");
}
catch (const std::exception &e)
{
    std::cerr << e.what() << '\n';
    return 1;
}
