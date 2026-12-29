#include "parameter_parser.h"
#include "aperture/gerber_macro.h"
#include "gerber_file.h"
#include "gerber_parser_impl.h"

#include "parameter_parser/ad_parser.h"
#include "parameter_parser/am_parser.h"
#include "parameter_parser/at_parser.h"
#include "parameter_parser/fs_parser.h"
#include "parameter_parser/if_parser.h"
#include "parameter_parser/in_parser.h"
#include "parameter_parser/io_parser.h"
#include "parameter_parser/ip_parser.h"
#include "parameter_parser/ko_parser.h"
#include "parameter_parser/ln_parser.h"
#include "parameter_parser/lp_parser.h"
#include "parameter_parser/mo_parser.h"
#include "parameter_parser/pf_parser.h"
#include "parameter_parser/sr_parser.h"

#include "log/log.h"
#include "gerber/gerber.h"
#include <charconv>
#include <cmath>
#include <string_view>

namespace {
// Several old CAM exporters put identity transforms and IP in one %...% block.
// Consume exactly one command, even when its effect cannot be represented.
bool legacy(GerberFile &file, Gerber &board, const std::string &code)
{
    const auto line = file.line_number_;
    std::string data;
    while (!file.EndOfFile() && file.PeekChar() != '*')
    {
        char c = file.GetChar();
        if (c == '%' || c == '\0') return false;
        data += c;
    }
    if (file.GetChar() != '*' || data.empty()) return false;
    bool identity = code == "AS" && data == "AXBY";
    if (code == "OF" || code == "SF" || code == "MI" || code == "IR")
    {
        identity = true;
        std::string_view s(data);
        bool a = false, b = false;
        while (!s.empty())
        {
            if (code != "IR")
            {
                if (s.front() == 'A' && !a) a = true;
                else if (s.front() == 'B' && !b) b = true;
                else return false;
                s.remove_prefix(1);
            }
            if (!s.empty() && s.front() == '+') s.remove_prefix(1);
            double n = 0;
            auto r = std::from_chars(s.data(), s.data() + s.size(), n, std::chars_format::fixed);
            if (r.ec != std::errc{} || !std::isfinite(n)) return false;
            s.remove_prefix(r.ptr - s.data());
            if (code == "IR" && !s.empty()) return false;
            if (n != (code == "SF" ? 1. : 0.)) identity = false;
        }
    }
    if (!identity)
        board.warnings.push_back("Gerber line " + std::to_string(line) +
                                 ": unsupported legacy command " + code + data);
    return true;
}
} // namespace

ParameterParser::ParameterParser(GerberParserImpl &gerber)
    : gerber_parser_(gerber)
{
    parsers_["AD"] = std::make_shared<AdParser>(gerber_parser_, *this);
    parsers_["AM"] = std::make_shared<AmParser>(gerber_parser_, *this);
    parsers_["FS"] = std::make_shared<FsParser>(gerber_parser_, *this);
    parsers_["IF"] = std::make_shared<IfParser>(gerber_parser_, *this);
    parsers_["IN"] = std::make_shared<InParser>(gerber_parser_, *this);
    parsers_["IO"] = std::make_shared<IoParser>(gerber_parser_, *this);
    parsers_["IP"] = std::make_shared<IpParser>(gerber_parser_, *this);
    parsers_["KO"] = std::make_shared<KoParser>(gerber_parser_, *this);
    parsers_["LN"] = std::make_shared<LnParser>(gerber_parser_, *this);
    parsers_["LP"] = std::make_shared<LpParser>(gerber_parser_, *this);
    parsers_["MO"] = std::make_shared<MoParser>(gerber_parser_, *this);
    parsers_["PF"] = std::make_shared<PfParser>(gerber_parser_, *this);
    parsers_["SR"] = std::make_shared<SrParser>(gerber_parser_, *this);
    parsers_["TA"] = std::make_shared<AtParser>(gerber_parser_, 'A');
    parsers_["TD"] = std::make_shared<AtParser>(gerber_parser_, 'D');
    parsers_["TF"] = std::make_shared<AtParser>(gerber_parser_, 'F');
    parsers_["TO"] = std::make_shared<AtParser>(gerber_parser_, 'O');
}

ParameterParser::~ParameterParser() // NOLINT
{
}

bool ParameterParser::Run()
{
    auto delimiter = gerber_parser_.gerber_file_
                         ->buffer_[gerber_parser_.gerber_file_->pointer_ - 1];

    gerber_parser_.gerber_file_->SkipWhiteSpace();

    while (gerber_parser_.gerber_file_->MoreThanLastOne())
    {
        auto first = gerber_parser_.gerber_file_->GetChar();
        if (first == delimiter)
        {
            return true;
        }

        auto second = gerber_parser_.gerber_file_->GetChar();
        std::string code;
        code += first;
        code += second;

        if (code == "OF" || code == "SF" || code == "MI" || code == "IR" ||
            code == "AS" || code == "IC" || code == "IJ") {
            if (!legacy(*gerber_parser_.gerber_file_, *gerber_parser_.gerber_, code)) return false;
        } else if (code == "AB" || code == "LM" || code == "LR" || code == "LS") {
            if (!gerber_parser_.ApertureCommand(code)) return false;
        } else if (parsers_.find(code) != parsers_.end())
        {
            auto parser = parsers_[code];
            if (!parser->Run())
            {
                return false;
            }
        }
        else
        {
            Log::log_ << "Line " << gerber_parser_.gerber_file_->line_number_
                      << " - Error: Unknown parameter: " << code;
            return false;
        }

        gerber_parser_.gerber_file_->SkipWhiteSpace();
    }

    Log::log_ << "Line " << gerber_parser_.gerber_file_->line_number_
              << " - Error: Parameter Block without end-delimiter";

    return false;
}

bool ParameterParser::EndOfFile() { return false; }

void ParameterParser::Add(const std::shared_ptr<GerberMacro> &macro)
{
    macros_.emplace_back(macro);
}

std::shared_ptr<GerberMacro> ParameterParser::FindMacro(
    const std::string &name)
{
    for (const auto &macro : macros_)
    {
        if (macro->Name() == name)
        {
            return macro;
        }
    }

    return nullptr;
}
