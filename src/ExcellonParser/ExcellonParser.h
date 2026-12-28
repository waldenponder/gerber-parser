#pragma once
#include "DrillDocument.h"
#include <string_view>

namespace gerber
{
struct ExcellonParser
{
    static DrillDocument read(const std::filesystem::path &file);
    static DrillDocument parse(std::string_view data);
};
} // namespace gerber
