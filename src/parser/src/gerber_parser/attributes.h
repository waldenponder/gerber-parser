#pragma once
#include <map>
#include <memory>
#include <string>
#include <vector>

using GerberAttributes = std::map<std::string, std::vector<std::string>>;
using AttributeSnapshot = std::shared_ptr<const GerberAttributes>;

struct AttributeState
{
    AttributeSnapshot aperture, object;
};
