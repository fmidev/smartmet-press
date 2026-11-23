// ======================================================================
/*!
 * \file
 * \brief Implementation of the text helpers of the qdpress -J converter
 */
// ======================================================================

#include "DaliText.h"

#include "DaliJson.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

void DaliFontTable::Load(const std::string& theFileName)
{
  Set(DaliJson::ReadFile(theFileName));
}

void DaliFontTable::Set(const Json::Value& theTable)
{
  itsFonts.clear();
  const auto& fonts = theTable["fonts"];
  for (const auto& name : fonts.getMemberNames())
  {
    const auto& entry = fonts[name];
    DaliFont font;
    font.family = entry["family"].asString();
    font.weight = entry.get("weight", "").asString();
    font.style = entry.get("style", "").asString();
    font.known = true;
    itsFonts[name] = font;
  }
}

DaliFont DaliFontTable::Find(const std::string& thePostScriptName) const
{
  auto it = itsFonts.find(thePostScriptName);
  if (it != itsFonts.end())
    return it->second;
  DaliFont font;
  font.family = DaliJson::Latin1ToUtf8(thePostScriptName);
  return font;
}

std::string DaliPostScriptText(const std::string& theLatin1, int theCase)
{
  std::string bytes;
  for (std::size_t i = 0; i < theLatin1.size(); i++)
  {
    char c = theLatin1[i];
    if (c == '\\' && i + 1 < theLatin1.size())
    {
      std::size_t n = 0;
      int value = 0;
      while (n < 3 && i + 1 + n < theLatin1.size() && theLatin1[i + 1 + n] >= '0' &&
             theLatin1[i + 1 + n] <= '7')
      {
        value = value * 8 + (theLatin1[i + 1 + n] - '0');
        ++n;
      }
      if (n > 0)
      {
        bytes += static_cast<char>(value & 0xFF);
        i += n;
        continue;
      }
      // qdpress replaces every '_' by a space before writing
      // (NFmiPressText::WritePSUpdatingSubText, NFmiTextParamRect::Construct), so "\_" is "\ ", a
      // space in PostScript
      const char next = theLatin1[++i];
      bytes += (next == 'n' ? '\n' : next == 't' ? '\t' : next == '_' ? ' ' : next);
      continue;
    }
    bytes += (c == '_' ? ' ' : c);
  }

  std::string out;
  for (char c : bytes)
  {
    auto ch = static_cast<unsigned char>(c);
    if (theCase > 0)
    {
      if ((ch >= 'a' && ch <= 'z') || (ch >= 0xE0 && ch <= 0xFE && ch != 0xF7))
        ch -= 0x20;
    }
    else if (theCase < 0)
    {
      if ((ch >= 'A' && ch <= 'Z') || (ch >= 0xC0 && ch <= 0xDE && ch != 0xD7))
        ch += 0x20;
    }
    switch (ch)
    {
      case 130:
      case 150:
        out += "\u2013";
        break;
      case 131:
        out += "\u0161";
        break;
      case 138:
        out += "\u0160";
        break;
      default:
        out += DaliJson::Latin1ToUtf8(std::string(1, static_cast<char>(ch)));
    }
  }
  return out;
}

double DaliTextBaseline(double theSize)
{
  return (0.5 - 0.147) * theSize;
}

namespace
{
int Byte(double theValue)
{
  const double v = std::clamp(theValue, 0.0, 1.0);
  return static_cast<int>(std::lround(v * 255));
}
}  // namespace

std::string DaliRgbColor(double theRed, double theGreen, double theBlue)
{
  char buffer[8];
  std::snprintf(
      buffer, sizeof(buffer), "#%02x%02x%02x", Byte(theRed), Byte(theGreen), Byte(theBlue));
  return buffer;
}

std::string DaliCmykColor(double theCyan, double theMagenta, double theYellow, double theBlack)
{
  const double k = 1 - std::clamp(theBlack, 0.0, 1.0);
  return DaliRgbColor((1 - std::clamp(theCyan, 0.0, 1.0)) * k,
                      (1 - std::clamp(theMagenta, 0.0, 1.0)) * k,
                      (1 - std::clamp(theYellow, 0.0, 1.0)) * k);
}

// ======================================================================
