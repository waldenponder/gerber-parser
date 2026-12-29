#include "at_parser.h"
#include "gerber/gerber.h"
#include "gerber/plotter.h"
#include "gerber_file.h"
#include "gerber_parser/gerber_parser_impl.h"

#include <charconv>
#include <string_view>

namespace {
bool validName(std::string_view s) {
  if (!s.empty() && s.front() == '.') s.remove_prefix(1);
  constexpr auto letters = "_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ";
  return !s.empty() && (s.front() == '$' || s.find_first_of(letters) == 0) &&
         s.find_first_not_of("_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789", 1)
             == std::string_view::npos;
}

bool decode(std::string_view &s, std::string &field) {
  const size_t count = s.front() == 'u' ? 4 : s.front() == 'U' ? 8 : 0;
  if (!count || s.size() <= count) return false;
  s.remove_prefix(1);
  unsigned code = 0;
  auto end = s.data() + count;
  auto r = std::from_chars(s.data(), end, code, 16);
  if (r.ec != std::errc{} || r.ptr != end || code > 0x10ffff ||
      (code >= 0xd800 && code <= 0xdfff)) return false;
  s.remove_prefix(count);
  if (code < 128) field += char(code);
  else {
    int shift = code < 0x800 ? 6 : code < 0x10000 ? 12 : 18;
    field += char((shift == 6 ? 0xc0 : shift == 12 ? 0xe0 : 0xf0) | (code >> shift));
    while (shift) {
      shift -= 6;
      field += char(0x80 | ((code >> shift) & 63));
    }
  }
  return true;
}

// Split before unescaping, so an escaped comma stays in its original field.
bool fields(std::string_view s, std::vector<std::string> &values) {
  while (!s.empty()) {
    if (s.front() != ',') return false;
    s.remove_prefix(1);
    values.emplace_back();
    while (!s.empty() && s.front() != ',') {
      char c = s.front();
      s.remove_prefix(1);
      if (c == '\\') {
        if (s.empty() || !decode(s, values.back())) return false;
      } else values.back() += c;
    }
  }
  return true;
}

bool contains(const AttributeSnapshot &state, const std::string &name) {
  return state && state->count(name);
}

void erase(AttributeSnapshot &state, const std::string &name) {
  if (name.empty()) state.reset();
  else if (contains(state, name)) {
    auto copy = std::make_shared<GerberAttributes>(*state);
    copy->erase(name);
    state = copy;
  }
}
} // namespace

bool AtParser::Run() {
  auto &parser = gerber_parser_;
  auto &file = *parser.gerber_file_;
  auto &plotter = parser.plotter_;
  if (plotter && plotter->InRegion()) return false;
  std::string data;
  while (!file.EndOfFile() && file.PeekChar() != '*') {
    char c = file.GetChar();
    if (c == '\r' || c == '\n') {
      if (data.empty() || data.back() != ',') return false;
      if (c == '\r' && file.PeekChar() == '\n') ++file.pointer_;
      ++file.line_number_;
      continue;
    }
    if (c == '%' || c == '\0') return false;
    data += c;
  }
  if (file.GetChar() != '*') return false;

  auto &files = parser.gerber_->fileAttributes;
  auto &state = parser.attributes_;
  const auto name = data.substr(0, data.find(','));
  if ((!data.empty() || domain_ != 'D') && !validName(name)) return false;
  if (files.count(name)) return false; // TF is immutable
  const auto previous = state.object;
  if (domain_ == 'D') {
    if (data != name) return false;
    erase(state.aperture, name);
    erase(state.object, name);
  } else {
    std::vector<std::string> values;
    if (!fields(std::string_view(data).substr(name.size()), values)) return false;
    if ((domain_ != 'A' && contains(state.aperture, name)) ||
        (domain_ != 'O' && contains(state.object, name))) return false;
    if (domain_ == 'F') {
      files.emplace(name, std::move(values));
      return true;
    }
    auto &target = domain_ == 'A' ? state.aperture : state.object;
    auto copy = target ? std::make_shared<GerberAttributes>(*target)
                       : std::make_shared<GerberAttributes>();
    (*copy)[name] = std::move(values);
    target = copy;
  }
  if (plotter) {
    // A change of net must split a grouped stroke without moving the cursor.
    if (previous != state.object) plotter->FinishStroke(file.line_number_);
    plotter->attributes = state;
  }
  return true;
}
