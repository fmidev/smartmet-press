// ======================================================================
/*!
 * \file
 * \brief Table cell helpers of the qdpress -J converter
 *
 * Pure translations used by the segment -> table conversion
 * (NFmiDaliWriterTables.cpp): printf number formats to the Dali cell
 * format, qdpress inclusive value ranges to Dali half-open limits and
 * MultiMapping rows to multisymbol rules.
 */
// ======================================================================

#pragma once

#include <json/json.h>
#include <map>
#include <string>
#include <vector>

// ----------------------------------------------------------------------
/*!
 * A qdpress #Number format (printf "%.1f" plus the qdpress extensions
 * "%(+).0f": no plus sign from 9.5 up, and "%.(1)f": decimals only below
 * 0.95, NFmiNumberParamRect::WritePS) as a Dali number format
 * (docs/press-layers.md 9.3).
 */
// ----------------------------------------------------------------------

struct DaliNumberFormat
{
  int precision = 0;
  std::string plus = "none";      // none, always, below_ten
  bool wholeFrom = false;         // whole_from 0.95
  std::string prefix;             // UTF-8, literal text before the conversion
  std::string suffix;             // UTF-8, literal text after the conversion
  std::vector<std::string> gaps;  // what Dali cannot reproduce
};

DaliNumberFormat DaliTranslatePrintf(const std::string& theLatin1Format);

// Epsilon added to an inclusive qdpress upper limit to make it a Dali exclusive hilimit. It is
// below the resolution of the press data (0.01 for precipitation, 0.1 for temperatures), so a
// data value equal to the qdpress limit is still inside and the next possible value outside.
constexpr double kDaliRangeEpsilon = 0.001;

// The epsilon qdpress subtracts from / adds to a Mapping range (NFmiSymbolParamRect,
// NFmiTextParamRect: intervalEps)
constexpr double kQdpressMappingEpsilon = 0.00001;

// A Dali range: an exact value or lolimit (inclusive) / hilimit (exclusive)
struct DaliRange
{
  bool exact = false;
  double value = 0;
  double lolimit = 0;
  double hilimit = 0;

  // {"value": v} or {"lolimit": lo, "hilimit": hi}
  Json::Value ToJson() const;
};

// A qdpress Mapping interval as stored by the parser (bottom = lo - 1e-5, top = hi + 1e-5,
// both inclusive): an integral single value becomes an exact value, otherwise lolimit is the
// qdpress bottom (the limit itself when it is integral) and hilimit the upper limit plus
// kDaliRangeEpsilon.
DaliRange DaliMappingRange(double theBottom, double theTop);

// qdpress maps a missing value (32700) through the Mapping like any value
// (NFmiParamMapping::Map): the index of the first interval [bottom, top] containing 32700, or -1
int DaliMissingInterval(const std::vector<std::pair<double, double>>& theIntervals);

// An inclusive qdpress range without epsilon (CMYKMapping/RGBMapping: min <= value <= max)
DaliRange DaliInclusiveRange(double theMin, double theMax);

// ----------------------------------------------------------------------
/*!
 * MultiMapping rows (NFmiMultiParamMapping::ReadOneMapping) from the
 * source text, so that "$#X" variables keep their names.
 */
// ----------------------------------------------------------------------

struct DaliMultiBound
{
  std::string lo;  // number or "$#X" as written, "" = missing
  std::string hi;
};

struct DaliMultiRow
{
  std::vector<DaliMultiBound> bounds;  // per parameter as read (may be shorter)
  std::string symbol;                  // ISO-8859-1
};

// Parse the text after '=' of a MultiMapping row like ReadOneMapping: pairs separated by
// commas, a token is numeric if it is a number or a known variable "$#X".
DaliMultiRow DaliParseMultiRow(const std::string& theLatin1Text,
                               const std::map<std::string, double>& theVariables);

// The numeric value of a bound token (variables substituted); false if not numeric
bool DaliBoundValue(const std::string& theToken,
                    const std::map<std::string, double>& theVariables,
                    double& theValue);

// The Dali multisymbol "when" entry of one parameter: null (no limits or 32700), [lo, hi]
// (numbers or "$X"), a single value as [v, v]; a bound >= 31690 (qdpress run-time completed
// values) makes the row never match: the entry is [1, 0] and theNeverMatches is set.
Json::Value DaliMultiWhen(const DaliMultiBound& theBound,
                          const std::map<std::string, double>& theVariables,
                          bool& theNeverMatches);

// "$#X" -> "$X" (UTF-8), other tokens unchanged
std::string DaliVariableName(const std::string& theLatin1Token);

// The global $# variables of inc/season_status.txt ("Muuttuja $#H .04"): name ("$#H",
// ISO-8859-1) -> value
std::map<std::string, double> DaliReadVariables(const std::string& theLatin1Text);

// ======================================================================
