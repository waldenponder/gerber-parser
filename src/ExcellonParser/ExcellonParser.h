#pragma once
#include "DrillDocument.h"
#include <optional>
#include <string_view>
#include <utility>

namespace gerber
{
struct DrillParseOptions
{
    bool autoCompose = true;
    // Optional caller declarations. A conflicting declaration in the file is rejected.
    std::optional<bool> inches;
    std::optional<bool> leadingZerosPresent; // true = LZ, false = TZ
    std::optional<std::pair<int, int>> format; // integer and fractional digits
    std::map<int, int64_t> compensationRadii; // optional G41/G42 offsets in nm, by tool
    std::map<int, int64_t> externalTools; // diameter in nm, independent of file units
};

struct ExcellonParser
{
    static std::map<int, int64_t> readToolTable(const std::filesystem::path &file,
                                                DrillParseOptions options = {});
    static DrillDocument read(const std::filesystem::path &file, DrillParseOptions options = {});
    static DrillDocument parse(std::string_view data, DrillParseOptions options = {});
};
} // namespace gerber
