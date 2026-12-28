#include "GerberDocument.h"
#include <iostream>
#include <stdexcept>

using Doc = gerber::GerberDocument;
using namespace Clipper2Lib;
void check(bool ok, const char *msg)
{
    if (!ok)
        throw std::runtime_error(msg);
}

int main()
try
{
    const std::string header = "%FSLAX24Y24*%\n%MOMM*%\n";
    const auto layered = Doc::parse(header + "%ADD10R,4X4*%\n%ADD11R,2X2*%\n%ADD12R,1X1*%\n"
                                             "D10*X010000Y020000D03*%LPC*%\nD11*X010000Y020000D03*"
                                             "%LPD*%\nD12*X010000Y020000D03*M02*");
    check(layered.layers.size() == 3 && layered.layers[1].clear, "layer polarity");
    check(Area(layered.copper) == 13e12, "ordered dark-clear-dark");
    const auto inch = Doc::parse("%FSLAX24Y24*%\n%MOIN*%\n%ADD10C,0.4*%\nD10*X10000Y10000D03*M02*");
    check(inch.inches && GetBounds(inch.copper).left == 20320000, "inch conversion");
    const auto ring = Doc::parse(header + "%ADD10C,4X2*%\nD10*X0Y0D03*M02*");
    check(ring.copper.size() == 2 && std::abs(Area(ring.copper) / 1e12 - 9.425) < 0.04, "annular pad");
    const auto repeat = Doc::parse(header + "%SRX2Y2I2.0J1.0*%\n%ADD10C,0.4*%\nD10*X0Y0D03*%SR*%\nM02*");
    check(repeat.copper.size() == 4 && GetBounds(repeat.copper).Width() == 2400000, "step repeat");
    const auto trace = Doc::parse(header + "%ADD10C,1*%\nD10*X0Y0D02*X30000Y0D01*M02*");
    check(std::abs(Area(trace.copper) / 1e12 - 3.785) < 0.02, "round trace");
    const auto region = Doc::parse(header + "G36*X0Y0D02*X20000Y0D01*X0Y20000D01*X0Y0D01*G37*M02*");
    check(Area(region.copper) == 2e12, "filled region");
    auto x2 = Doc::parse(header + "%TF.FileFunction,Copper,L1,Top*%\n%ADD10C,1*%\nD10*X0Y0D03*M02*");
    check(x2.copper.size() == 1, "X2 attribute");
    auto arc = Doc::parse(header + "%ADD10C,0.4*%\nD10*G75*X10000Y0D02*G03X0Y10000I-10000J0D01*M02*");
    check(std::abs(Area(arc.copper) / 1e12 - 0.754) < 0.02, "quarter circle stroke");
    try
    {
        Doc::parse(header + "X0Y0D03*M02*");
        throw std::logic_error("accepted missing tool");
    }
    catch (const std::runtime_error &)
    {
    }
    try
    {
        Doc::parse(header + "%ADD10C,1*%\nD10*X0Y0D03*%ZZ*%\nM02*");
        throw std::logic_error("accepted partial parse");
    }
    catch (const std::runtime_error &)
    {
    }
    const auto valid = header + "%ADD10R,2X1*%D10*X0Y0D03*";
    for (auto bad : {"%ZZ*%M02*", "X1D03M02*", "%IFa*%M02*", "%AMbad*99,1*%M02*", "D99*M02*", "D3000*M02*", "G36*M02*", "G37*M02*",
                     "XQ1D03*M02*", "X1YD03*M02*", "M00*M02*", "M02*D10*", "M02", "",
                     "%AB*%M02*", "%ABD10*%%AB*%M02*", "%ABD20*%M02*", "%ABD20*%D20*%AB*%M02*",
                     "%LMZ*%M02*", "%LR-*%M02*", "%LS0*%M02*", "%LS-2*%M02*", "%LS1.2.3*%M02*"})
    {
        try { Doc::parse(valid + bad); }
        catch (const std::runtime_error &) { continue; }
        throw std::logic_error(std::string("accepted bad tail: ") + bad);
    }

    auto transformed = Doc::parse(header + "%ADD10R,2X1*%%ABD20*%D10*X10000Y20000D03*%AB*%"
                                          "%LMX*%%LR90*%%LS2*%D20*X100000Y100000D03*M02*");
    auto box = GetBounds(transformed.copper);
    check(box.left == 5000000 && box.right == 7000000 && box.top == 6000000 && box.bottom == 10000000,
          "mirror then rotate around block origin and scale");
    check(transformed.blocks.count(20) && transformed.tools.at(20).shape == Doc::Shape::Block, "block stored");
    transformed.compose();
    check(Area(transformed.copper) == 8e12, "block recomposition");

    auto mirrored = Doc::parse(header + "%ADD10R,1X1*%%ABD20*%D10*X10000Y20000D03*%AB*%"
                                        "D20*%LMY*%X0Y0D03*%LMXY*%X0Y0D03*%LMN*%X0Y0D03*M02*");
    auto bounds = GetBounds(mirrored.copper);
    check(mirrored.copper.size() == 3 && bounds.left == -1500000 && bounds.top == -2500000 &&
          bounds.bottom == 2500000, "Y, XY and mirror reset");
    auto diagonal = Doc::parse(header + "%ADD10R,2X1*%%LR-45*%%LS.5*%D10*X0Y0D03*M02*");
    check(std::abs(Area(diagonal.copper) - 0.5e12) < 2e6, "fractional scaling and negative rotation");
    auto nested = Doc::parse(header + "%ADD10R,1X1*%%ABD21*%%ABD20*%D10*X10000Y0D03*%AB*%"
                                     "D20*X20000Y0D03*%AB*%D21*X0Y0D03*D20*X0Y0D03*M02*");
    check(nested.copper.size() == 2 && GetBounds(nested.copper).right == 3500000, "nested block scope");
    const auto mask = header + "%ADD10R,6X6*%%ADD11R,4X4*%%ADD12R,2X2*%%ABD20*%"
                               "D11*X0Y0D03*%LPC*%D12*X0Y0D03*%LPD*%%AB*%D10*X0Y0D03*";
    check(Area(Doc::parse(mask + "D20*X0Y0D03*M02*").copper) == 32e12, "clear inside block erases board");
    check(Area(Doc::parse(mask + "%LPC*%D20*X0Y0D03*M02*").copper) == 24e12, "invert each block exposure");
    auto reset = Doc::parse(header + "%ADD10R,2X1*%D10*%LR90*%%LS2*%X0Y0D03*"
                                     "%LMN*%%LR0*%%LS1*%X100000Y0D03*M02*");
    check(Area(reset.copper) == 10e12 && GetBounds(reset.copper).right == 11000000, "transform reset");
    auto rect = Doc::parse(header + "%ADD10R,2X1*%D10*X0Y0D02*%LR90*%%LS2*%X30000Y0D01*M02*");
    check(Area(rect.copper) == 20e12, "only rectangular aperture transforms, not centre line");
    auto line = Doc::parse(header + "%ADD10C,1*%D10*%LS2*%X0Y0D02*X30000Y0D01*M02*");
    check(GetBounds(line.copper).Height() == 2000000, "scaled circular stroke");
    return 0;
}
catch (const std::exception &error)
{
    std::cerr << error.what() << '\n';
    return 1;
}
