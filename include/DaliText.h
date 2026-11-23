// ======================================================================
/*!
 * \file
 * \brief Text helpers of the qdpress -J converter: fonts, baseline, colours
 */
// ======================================================================

#pragma once

#include <json/json.h>
#include <map>
#include <string>

// ----------------------------------------------------------------------
/*!
 * PostScript font name -> CSS font (data/converter/fonts.json)
 */
// ----------------------------------------------------------------------

struct DaliFont
{
  std::string family;  // CSS font-family
  std::string weight;  // CSS font-weight ("" = normal)
  std::string style;   // CSS font-style ("" = normal)
  bool known = false;  // false: the name is not in the table, family = the PostScript name
};

class DaliFontTable
{
 public:
  void Load(const std::string& theFileName);
  void Set(const Json::Value& theTable);
  DaliFont Find(const std::string& thePostScriptName) const;
  std::size_t Size() const { return itsFonts.size(); }

 private:
  std::map<std::string, DaliFont> itsFonts;
};

// qdpress centres a text vertically on its point: the text box of height size is centred on
// the point and the baseline is 0.147 * size above the box bottom (NFmiPressText::WriteString).
// Returns how far below the point (Dali y down) the baseline is: 0.353 * size.
double DaliTextBaseline(double theSize);

// The text qdpress shows for a text written as a PostScript string, as UTF-8: '_' is a space
// (NFmiPressText::WriteString), PostScript escapes (\ooo octal, \\, \(, \)) are decoded and
// the bytes mapped with qdpress's Latin encoding (ISO-8859-1 with 130 endash, 131 scaron,
// 138 Scaron; 150, which qdpress uses as a long dash, as an en dash). Upper or lower case
// conversion (UpperCase, LowerCase) is applied to the ISO-8859-1 text first.
std::string DaliPostScriptText(const std::string& theLatin1, int theCase = 0);

// "#rrggbb" of an RGB colour (components 0-1)
std::string DaliRgbColor(double theRed, double theGreen, double theBlue);

// "#rrggbb" of a CMYK colour (components 0-1), naive conversion r = (1-c)(1-k)
std::string DaliCmykColor(double theCyan, double theMagenta, double theYellow, double theBlack);

// ======================================================================
