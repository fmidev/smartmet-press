// ======================================================================
/*!
 * \file
 * \brief Table cell helpers of the qdpress -J converter
 */
// ======================================================================

#include "DaliCells.h"

#include "DaliJson.h"
#include "DaliText.h"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <sstream>

namespace
{
// qdpress kFloatMissing and the start of the run-time completed MultiMapping values
// (NFmiMultiParamMapping.h FmiStartOfIncompleteValues)
const double kMissing = 32700;
const double kIncomplete = 31690;

bool Contains(const std::string& theText, const std::string& thePart)
{
  return theText.find(thePart) != std::string::npos;
}

std::string Drop(std::string theText, char theChar)
{
  std::string out;
  for (char c : theText)
    if (c != theChar)
      out += c;
  return out;
}

// A literal piece of a format: '%%' is a percent sign, then as qdpress shows text
std::string Literal(const std::string& theLatin1)
{
  std::string text;
  for (std::size_t i = 0; i < theLatin1.size(); i++)
  {
    if (theLatin1[i] == '%' && i + 1 < theLatin1.size() && theLatin1[i + 1] == '%')
      ++i;
    text += theLatin1[i];
  }
  return DaliPostScriptText(text);
}

double Clean(double theValue)
{
  double v = std::round(theValue * 1e7) / 1e7;
  if (v == 0)
    v = 0;  // no negative zero
  return v;
}

Json::Value JsonNumber(double theValue)
{
  const double v = Clean(theValue);
  if (v == std::floor(v) && std::fabs(v) < 1e9)
    return Json::Value(static_cast<Json::Int>(v));
  return Json::Value(v);
}

bool Integral(double theValue)
{
  return theValue == std::floor(theValue);
}

// strtod of a whole token
bool Numeric(const std::string& theToken, double& theValue)
{
  if (theToken.empty())
    return false;
  char* end = nullptr;
  const double v = std::strtod(theToken.c_str(), &end);
  if (end == theToken.c_str() || *end != '\0')
    return false;
  theValue = v;
  return true;
}

std::vector<std::string> Words(const std::string& theText)
{
  std::vector<std::string> words;
  std::istringstream in(theText);
  std::string word;
  while (in >> word)
    words.push_back(word);
  return words;
}

}  // namespace

// ----------------------------------------------------------------------
/*!
 * printf -> Dali number format
 */
// ----------------------------------------------------------------------

DaliNumberFormat DaliTranslatePrintf(const std::string& theLatin1Format)
{
  DaliNumberFormat result;
  std::string format = theLatin1Format;

  // NFmiNumberParamRect::WritePS: the parenthesised extensions
  const bool parenPlus = Contains(format, "(+") || Contains(format, "+)");
  const bool parenDecimals = Contains(format, ".(") || Contains(format, ")f");
  if (parenPlus || parenDecimals)
    format = Drop(Drop(format, '('), ')');

  // The conversion
  std::size_t pos = std::string::npos;
  for (std::size_t i = 0; i < format.size(); i++)
  {
    if (format[i] != '%')
      continue;
    if (i + 1 < format.size() && format[i + 1] == '%')
    {
      ++i;
      continue;
    }
    pos = i;
    break;
  }
  if (pos == std::string::npos)
  {
    result.prefix = Literal(format);
    result.gaps.push_back("Format `" + DaliJson::Latin1ToUtf8(theLatin1Format) +
                          "` has no conversion: qdpress prints only the text");
    return result;
  }
  result.prefix = Literal(format.substr(0, pos));

  std::size_t i = pos + 1;
  std::string flags;
  while (i < format.size() && std::string("-+ 0#").find(format[i]) != std::string::npos)
    flags += format[i++];
  std::string width;
  while (i < format.size() && std::isdigit(static_cast<unsigned char>(format[i])) != 0)
    width += format[i++];
  std::string precision = "6";  // printf default without '.'
  if (i < format.size() && format[i] == '.')
  {
    ++i;
    precision.clear();
    while (i < format.size() && std::isdigit(static_cast<unsigned char>(format[i])) != 0)
      precision += format[i++];
  }
  while (i < format.size() && (format[i] == 'l' || format[i] == 'L' || format[i] == 'h'))
    ++i;
  const char conversion = (i < format.size() ? format[i] : '\0');
  if (i < format.size())
    ++i;
  result.suffix = Literal(format.substr(i));

  if (conversion != 'f' && conversion != 'F')
    result.gaps.push_back("Format `" + DaliJson::Latin1ToUtf8(theLatin1Format) + "`: conversion '" +
                          std::string(1, conversion) +
                          "' is not a fixed point conversion; printed as %f");

  result.precision = (precision.empty() ? 0 : std::atoi(precision.c_str()));

  if (parenDecimals)
  {
    // qdpress replaces every '1' of the format by '0' when |value| >= 0.95
    std::string replaced = precision;
    for (char& c : replaced)
      if (c == '1')
        c = '0';
    const int whole = (replaced.empty() ? 0 : std::atoi(replaced.c_str()));
    if (whole != result.precision)
    {
      result.wholeFrom = true;
      if (whole != 0)
        result.gaps.push_back("Format `" + DaliJson::Latin1ToUtf8(theLatin1Format) +
                              "`: from 0.95 up qdpress prints " + std::to_string(whole) +
                              " decimals, Dali whole_from prints none");
    }
  }

  if (Contains(flags, "+"))
    result.plus = (parenPlus ? "below_ten" : "always");
  if (Contains(flags, " "))
    result.gaps.push_back("Format `" + DaliJson::Latin1ToUtf8(theLatin1Format) +
                          "`: the space flag (a space before positive values) is not supported");
  if (Contains(flags, "#"))
    result.gaps.push_back("Format `" + DaliJson::Latin1ToUtf8(theLatin1Format) +
                          "`: the '#' flag is not supported");
  const int w = (width.empty() ? 0 : std::atoi(width.c_str()));
  if (w >= 2)
    result.gaps.push_back("Format `" + DaliJson::Latin1ToUtf8(theLatin1Format) + "`: width " +
                          std::to_string(w) + " pads short numbers with " +
                          (Contains(flags, "0") ? std::string("zeros") : std::string("spaces")) +
                          ", Dali does not pad");
  return result;
}

// ----------------------------------------------------------------------
/*!
 * Ranges
 */
// ----------------------------------------------------------------------

Json::Value DaliRange::ToJson() const
{
  Json::Value json(Json::objectValue);
  if (exact)
    json["value"] = JsonNumber(value);
  else
  {
    json["lolimit"] = JsonNumber(lolimit);
    json["hilimit"] = JsonNumber(hilimit);
  }
  return json;
}

DaliRange DaliMappingRange(double theBottom, double theTop)
{
  const double lo = std::round((theBottom + kQdpressMappingEpsilon) * 1e6) / 1e6;
  const double hi = std::round((theTop - kQdpressMappingEpsilon) * 1e6) / 1e6;
  DaliRange range;
  if (lo == hi && Integral(lo))
  {
    range.exact = true;
    range.value = lo;
    return range;
  }
  range.lolimit = (Integral(lo) ? lo : Clean(theBottom));
  range.hilimit = Clean(hi + kDaliRangeEpsilon);
  return range;
}

int DaliMissingInterval(const std::vector<std::pair<double, double>>& theIntervals)
{
  for (std::size_t i = 0; i < theIntervals.size(); i++)
    if (kMissing >= theIntervals[i].first && kMissing <= theIntervals[i].second)
      return static_cast<int>(i);
  return -1;
}

DaliRange DaliInclusiveRange(double theMin, double theMax)
{
  DaliRange range;
  range.lolimit = Clean(theMin);
  range.hilimit = Clean(theMax + kDaliRangeEpsilon);
  return range;
}

// ----------------------------------------------------------------------
/*!
 * MultiMapping rows
 */
// ----------------------------------------------------------------------

bool DaliBoundValue(const std::string& theToken,
                    const std::map<std::string, double>& theVariables,
                    double& theValue)
{
  auto it = theVariables.find(theToken);
  if (it != theVariables.end())
  {
    theValue = it->second;
    return true;
  }
  return Numeric(theToken, theValue);
}

DaliMultiRow DaliParseMultiRow(const std::string& theLatin1Text,
                               const std::map<std::string, double>& theVariables)
{
  // NFmiMultiParamMapping::ReadOneMapping: the line is split at commas; each piece gives the
  // low and high border if numeric; a piece with a third word ends the row with the symbol;
  // the symbol is the last word read (after a "-" the next one).
  DaliMultiRow row;
  std::string text = theLatin1Text;
  for (char& c : text)
    if (c == '\t')
      c = ' ';

  std::vector<std::string> pieces;
  std::string piece;
  for (char c : text)
  {
    if (c == ',')
    {
      pieces.push_back(piece);
      piece.clear();
    }
    else
      piece += c;
  }
  pieces.push_back(piece);

  // 'last' is the last word read (NFmiHyphenationString::NextSubString leaves it unchanged
  // when the piece has no more words), 'next' the word after it in the same piece
  std::string last;
  std::string next;
  for (const auto& p : pieces)
  {
    const auto words = Words(p);
    DaliMultiBound bound;
    double v = 0;
    if (!words.empty())
    {
      last = words[0];
      next = (words.size() > 1 ? words[1] : std::string());
    }
    if (!words.empty() && DaliBoundValue(words[0], theVariables, v))
    {
      bound.lo = words[0];
      if (words.size() > 1)
      {
        last = words[1];
        next = (words.size() > 2 ? words[2] : std::string());
      }
      if (words.size() > 1 && DaliBoundValue(words[1], theVariables, v))
      {
        bound.hi = words[1];
        if (words.size() > 2)
        {
          last = words[2];
          next = (words.size() > 3 ? words[3] : std::string());
          row.bounds.push_back(bound);
          break;
        }
      }
    }
    row.bounds.push_back(bound);
  }
  if (last == "-" && !next.empty())
    last = next;
  row.symbol = last;
  return row;
}

std::string DaliVariableName(const std::string& theLatin1Token)
{
  if (theLatin1Token.rfind("$#", 0) == 0)
    return DaliJson::Latin1ToUtf8("$" + theLatin1Token.substr(2));
  return DaliJson::Latin1ToUtf8(theLatin1Token);
}

Json::Value DaliMultiWhen(const DaliMultiBound& theBound,
                          const std::map<std::string, double>& theVariables,
                          bool& theNeverMatches)
{
  theNeverMatches = false;
  double lo = kMissing;
  double hi = kMissing;
  const bool hasLo = DaliBoundValue(theBound.lo, theVariables, lo) && lo != kMissing;
  bool hasHi = DaliBoundValue(theBound.hi, theVariables, hi) && hi != kMissing;
  if (!hasLo)
    return Json::Value(Json::nullValue);  // NFmiMultiParamMapping::Map checks nothing
  std::string hiToken = theBound.hi;
  if (!hasHi)
  {
    hi = lo;  // a single value
    hiToken = theBound.lo;
    hasHi = true;
  }
  if (lo >= kIncomplete || hi >= kIncomplete)
  {
    theNeverMatches = true;
    Json::Value never(Json::arrayValue);
    never.append(1);
    never.append(0);
    return never;
  }
  auto bound = [&theVariables](const std::string& theToken, double theValue)
  {
    if (theVariables.count(theToken) > 0)
      return Json::Value(DaliVariableName(theToken));
    return JsonNumber(theValue);
  };
  Json::Value range(Json::arrayValue);
  range.append(bound(theBound.lo, lo));
  range.append(bound(hiToken, hi));
  return range;
}

std::map<std::string, double> DaliReadVariables(const std::string& theLatin1Text)
{
  std::map<std::string, double> variables;
  std::istringstream in(theLatin1Text);
  std::string line;
  while (std::getline(in, line))
  {
    const auto comment = line.find("//");
    if (comment != std::string::npos)
      line.erase(comment);
    const auto words = Words(line);
    if (words.size() < 3)
      continue;
    const std::string key = DaliJson::Latin1ToLower(words[0]);
    if (key != "muuttuja" && key != "variable")
      continue;
    double value = 0;
    if (words[1].rfind("$#", 0) == 0 && Numeric(words[2], value))
      variables[words[1]] = value;
  }
  return variables;
}

// ======================================================================
