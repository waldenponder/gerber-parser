#include "ExcellonParser.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

using Parser = gerber::ExcellonParser;
using Options = gerber::DrillParseOptions;
using Plating = gerber::DrillDocument::Plating;
using Point = gerber::DrillDocument::Point;
const std::filesystem::path fixtures(DRILL_FIXTURES);

void check(bool ok, const char *name)
{
    if (!ok) throw std::logic_error(name);
}

void rejects(const std::string &data, Options options = {})
{
    try { Parser::parse(data, options); }
    catch (const std::runtime_error &) { return; }
    throw std::logic_error("Accepted unexpected input: " + data);
}

void repeat()
{
    auto vias = Parser::read(fixtures / "blind-vias.drl");
    check(vias.startLayer == 1 && vias.endLayer == 2 && vias.plating == Plating::Plated &&
          vias.toolPlating.at(1) == Plating::Plated, "blind via");
    check(vias.cuts.size() == 4 && vias.cuts.at(3).end == Point(4000000, 2000000) &&
          vias.cuts.at(3).line == 13 && vias.removed.size() == 4, "additional R count and source lines");
    check(std::abs(Clipper2Lib::Area(vias.removed) / 1e12 - 0.50265) < .01, "via area");
    const std::string header = "M48\nMETRIC,TZ\nT1C0.4\nT2C0.8\n%\nT1\n";
    auto d = Parser::parse(header + "X0Y0\nR02X-1000Y+2500\nG91\nR1X2000\nY-1000\nM30", {false});
    check(!d.composed && d.cuts.at(2).end == Point(-2000000, 5000000) &&
          d.cuts.back().end == Point(0, 4000000), "signed repeat and modal position");
    d.compose();
    check(d.removed.size() == 5, "deferred repeated holes");
    rejects(header + "R1X1\nM30");
    for (auto bad : {"R0X1", "RX1", "R10000X1", "R1", "R1X0", "R2X1X2", "R1I10", "R1X1?", "T2\nR1X1",
                     "G00X0Y0\nR1X1", "G85X1000Y1000\nR2X1", "R3Y500000.0"})
        rejects(header + "X0Y0\n" + bad + "\nM30");
}

void external()
{
    Options opt;
    opt.externalTools = Parser::readToolTable(fixtures / "legacy.tools");
    check(opt.externalTools.at(2) == 1200000, "external tool units");
    opt.inches = false;
    opt.format = {2,4};
    opt.leadingZerosPresent = true;
    auto d = Parser::read(fixtures / "legacy.drl", opt);
    check(d.cuts.at(1).end == Point(3000000,4000000) && d.tools.at(1) == 400000 &&
          d.integerDigits == 2 && d.decimalDigits == 4, "caller format");
    auto feed = Parser::parse("M48\nT1F30S60\n%\nT1\nX01Y02\nM30", opt);
    check(feed.tools.at(1) == 400000 && feed.cuts.size() == 1, "feed and speed with external diameter");
    rejects("M48\nT3F30S60\n%\nT3\nX01Y02\nM30", opt);
    auto same = Parser::parse("METRIC,00.0000,LZ\nT1C0.4\nX01Y03\nM30", opt);
    check(same.cuts.at(0).end == Point(1000000,3000000), "matching external tool");
    rejects("INCH\nM30", opt);
    rejects("METRIC,TZ\nM30", opt);
    rejects(";FILE_FORMAT=3:3\nM30", opt);
    rejects("T1C1\nX01Y03\nM30", opt);
    rejects("T3\nX01Y03\nM30", opt);
    opt.externalTools[1] = -1;
    rejects("T1\nX01Y03\nM30", opt);
    try { Parser::readToolTable(fixtures / "blind-vias.drl"); }
    catch (const std::runtime_error &) { return; }
    throw std::logic_error("Accepted tool table with motion commands");
}

void metadata()
{
    auto mixed = Parser::read(fixtures / "mixed.drl");
    check(mixed.plating == Plating::Unknown && mixed.toolPlating.at(1) == Plating::Plated &&
          mixed.toolPlating.at(2) == Plating::NonPlated && mixed.cuts.at(1).end == Point(50800000,12700000),
          "mixed plated and non-plated tools");
    auto npth = Parser::parse("M48\n;TYPE=NON_PLATED\nMETRIC\nT1C1.0\nT2C0.5\n%\nT1\nX0Y0\nM30");
    check(npth.plating == Plating::NonPlated, "homogeneous tool plating");
    auto buried = Parser::parse("M48\n;#@! TF.FileFunction,Plated,2,5,Buried\n"
                                ";FORMAT={3:4/absolute/metric/suppress leading zeros}\nT1C.2\n%\nT1\nX12345Y0\nM30");
    check(buried.startLayer == 2 && buried.endLayer == 5 && buried.toolPlating.at(1) == Plating::Plated &&
          buried.cuts.at(0).end == Point(1234500,0), "buried via");
    auto back = Parser::parse("M48\n;#@! TF.FileFunction,NonPlated,8,7,Blind\nMETRIC\nT1C.3\n%\nT1\nX0Y0\nM30");
    check(back.plating == Plating::NonPlated && back.startLayer == 8 && back.endLayer == 7, "backdrill order");
    auto x2 = Parser::parse("M48\n;#@! TF.FileFunction,MixedPlating,1,4\nMETRIC\n"
                            ";#@! TA.AperFunction,Plated,PTH,ViaDrill\nT1C0.4\n"
                            ";#@! TA.AperFunction,NonPlated,NPTH,ComponentDrill\nT2C1.0\n%\nT1\nX0Y0\nM30");
    check(x2.toolPlating.at(1) == Plating::Plated && x2.toolPlating.at(2) == Plating::NonPlated, "X2 mix");
    for (auto bad : {"METRIC,LZ,TZ", ";LAYER_PAIR=2-2", ";#@! TF.FileFunction,Plated,2,3,NPTH",
                     ";#@! TF.FileFunction,NonPlated,1,4,NPTH\n;TYPE=PLATED", ";#@! TF.FileFunction,Plated,0,4,PTH"})
        rejects(std::string("M48\nMETRIC\n") + bad + "\nT1C.4\n%\nT1\nX0Y0\nM30");
}

int main()
try
{
    repeat();
    external();
    metadata();
    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
