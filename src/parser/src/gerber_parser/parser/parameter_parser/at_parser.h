#pragma once
#include "pparser.h"
#include <string>

class GerberParserImpl;
class ParameterParser;

class AtParser : public PParser {
 public:
  AtParser(GerberParserImpl& gerber, char domain)
      : gerber_parser_(gerber), domain_(domain) {}
  bool Run() override;

 private:
  GerberParserImpl& gerber_parser_;
  char domain_;
};
