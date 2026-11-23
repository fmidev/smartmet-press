// ======================================================================
/*!
 * \file
 * \brief Implementation of the DaliJson helpers
 */
// ======================================================================

#include "DaliJson.h"

#include <cmath>
#include <cstdio>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>

namespace DaliJson
{
std::string Latin1ToUtf8(const std::string& theText)
{
  std::string out;
  out.reserve(theText.size() + theText.size() / 8);
  for (char c : theText)
  {
    const auto ch = static_cast<unsigned char>(c);
    if (ch < 0x80)
      out += c;
    else
    {
      out += static_cast<char>(0xC0 | (ch >> 6));
      out += static_cast<char>(0x80 | (ch & 0x3F));
    }
  }
  return out;
}

std::string Latin1ToLower(const std::string& theText)
{
  std::string out = theText;
  for (char& c : out)
  {
    const auto ch = static_cast<unsigned char>(c);
    if (ch >= 'A' && ch <= 'Z')
      c = static_cast<char>(ch + 0x20);
    else if (ch >= 0xC0 && ch <= 0xDE &&
             ch != 0xD7)  // Latin-1 capitals except the multiplication sign
      c = static_cast<char>(ch + 0x20);
  }
  return out;
}

double Round(double theValue, int theDecimals)
{
  const double factor = std::pow(10.0, theDecimals);
  double value = std::round(theValue * factor) / factor;
  if (value == 0)
    value = 0;  // no negative zero
  return value;
}

Json::Value Number(double theValue)
{
  const double value = Round(theValue);
  if (value == std::trunc(value) && std::fabs(value) < 1e15)
    return Json::Value(static_cast<Json::Int64>(value));
  return Json::Value(value);
}

std::string FormatNumber(double theValue)
{
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "%.2f", Round(theValue));
  std::string text = buffer;
  auto pos = text.find('.');
  if (pos != std::string::npos)
  {
    while (!text.empty() && text.back() == '0')
      text.pop_back();
    if (!text.empty() && text.back() == '.')
      text.pop_back();
  }
  if (text == "-0")
    text = "0";
  return text;
}

std::string Translate(double theX, double theY)
{
  return "translate(" + FormatNumber(theX) + "," + FormatNumber(theY) + ")";
}

std::string ToString(const Json::Value& theValue)
{
  Json::StreamWriterBuilder builder;
  builder["indentation"] = "  ";
  builder["emitUTF8"] = true;
  builder["precision"] = 10;
  builder["precisionType"] = "significant";
  builder["enableYAMLCompatibility"] = false;
  builder["dropNullPlaceholders"] = false;
  builder["commentStyle"] = "None";
  return Json::writeString(builder, theValue) + "\n";
}

Json::Value ReadFile(const std::string& theFileName)
{
  std::ifstream in(theFileName);
  if (!in)
    throw std::runtime_error("Cannot open " + theFileName);
  Json::CharReaderBuilder builder;
  Json::Value value;
  std::string errors;
  if (!Json::parseFromStream(builder, in, &value, &errors))
    throw std::runtime_error("Cannot parse " + theFileName + ": " + errors);
  return value;
}

}  // namespace DaliJson
