#include "gerber_parser_impl.h"
#include "aperture/aperture.h"
#include "gerber/gerber_layer.h"
#include "gerber/plotter.h"
#include "gerber_file.h"
#include <algorithm>
#include <charconv>
#include <cmath>

namespace {
// The document retains the ordered layers of a block. A single filled
// footprint would lose clear objects that must erase earlier board copper.
class BlockAperture final : public Aperture {
 public:
  using Aperture::Aperture;
  ApertureType Type() const override { return tBlock; }
  bool SolidCircle() override { return false; }
  bool SolidRectangle() override { return false; }
  BoundBox BBox() const override { return {}; }
  void RenderAperture() override {}
};
}

bool GerberParserImpl::ApertureCommand(const std::string &code) {
  if (plotter_ && plotter_->InRegion()) return false;
  std::string value;
  while (!gerber_file_->EndOfFile() && gerber_file_->PeekChar() != '*')
    value += gerber_file_->GetChar();
  if (gerber_file_->GetChar() != '*') return false;

  // Finish pending strokes before changing any aperture state.
  AddNewLayer();
  start_of_layer_ = true;
  auto &layer = *current_layer_;
  if (code == "AB") {
    if (layer.IsCopyLayer()) return false;
    if (value.empty()) {
      if (blocks_.empty() || GetAperture(blocks_.back())) return false;
      int id = blocks_.back();
      blocks_.pop_back();
      SetAperture(id, new BlockAperture(id));
    } else {
      if (value.front() != 'D' || blocks_.size() >= 64) return false;
      int id = 0;
      const auto end = value.data() + value.size();
      auto result = std::from_chars(value.data() + 1, end, id);
      if (result.ec != std::errc{} || result.ptr != end || id < 10 ||
          id >= 3000 || GetAperture(id) ||
          std::find(blocks_.begin(), blocks_.end(), id) != blocks_.end())
        return false;
      gerber_->toolAttributes.emplace(id, attributes_.aperture);
      blocks_.push_back(id);
    }
    layer.block = blocks_.empty() ? 0 : blocks_.back();
    return true;
  }
  if (code == "LM") {
    if (value != "N" && value != "X" && value != "Y" && value != "XY")
      return false;
    layer.mirror_x = value.find('X') != std::string::npos;
    layer.mirror_y = value.find('Y') != std::string::npos;
    return true;
  }
  if (value.empty()) return false;
  const char *first = value.data();
  if (*first == '+') ++first;
  double number = 0;
  const auto end = value.data() + value.size();
  auto result = std::from_chars(first, end, number, std::chars_format::fixed);
  if (result.ec != std::errc{} || result.ptr != end || !std::isfinite(number) ||
      value.find_first_not_of("0123456789.", 1) != std::string::npos)
    return false;
  if (code == "LR") layer.rotation = std::fmod(number, 360.);
  else if (number > 0) layer.scale = number;
  else return false;
  return true;
}
