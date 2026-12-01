// ======================================================================
/*!
 * \file
 * \brief NFmiDaliWriter: segments to Dali table layers (qdpress -J)
 *
 * A #Segment with station tables (StationTable, TimeSeries) and a
 * #Parameters group becomes table layers in the segment's group. The cell
 * geometry repeats NFmiSymbolGroup::WritePS (the group rectangle centred
 * on the station point), NFmiTextParamRect::WriteCode (text anchor and
 * baseline) and NFmiPsWriting/NFmiWritePSConcat (symbol transform) with
 * the parsed values.
 */
// ======================================================================

#include "NFmiDaliWriter.h"

#include "DaliCells.h"
#include "DaliJson.h"
#include "DaliText.h"
#include "DaliTimeFormat.h"
#include "NFmiPressText.h"
#include "NFmiPressTimeText.h"
#include "NFmiExtremePlaceParamRect.h"
#include "NFmiExtremeTimeParamRect.h"
#include "NFmiLetterParamRect.h"
#include "NFmiMultiParamMapping.h"
#include "NFmiNumberParamRect.h"
#include "NFmiParamMapping.h"
#include "NFmiPressParam.h"
#include "NFmiPressProduct.h"
#include "NFmiPressStationText.h"
#include "NFmiRotatingParamRect.h"
#include "NFmiScalingParamRect.h"
#include "NFmiSettings.h"
#include "NFmiSubstituteParamRect.h"
#include "NFmiSunTimeParamRect.h"
#include "NFmiSymbolParamRect.h"
#include "NFmiTimeParamRect.h"

#include <newbase/NFmiEnumConverter.h>
#include <newbase/NFmiFileSystem.h>
#include <newbase/NFmiLocationFinder.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <sstream>

namespace
{
const double kTolerance = 0.01;

std::string Str(const NFmiString& theString)
{
  return static_cast<std::string>(theString);
}

std::string ParamName(unsigned long theParam)
{
  // User decision 2026-11-26: always HourlyMaximumGust (467) instead of HourlyMaximumWindSpeed
  // (466), which the data does not have
  if (theParam == kFmiHourlyMaximumWindSpeed)
    theParam = kFmiHourlyMaximumGust;
  static NFmiEnumConverter converter;
  std::string name = converter.ToString(theParam);
  if (name.empty())
    name = std::to_string(theParam);
  return name;
}

std::string Anchor(int theAlignment)
{
  if (theAlignment == kRight)
    return "end";
  if (theAlignment == kCenter)
    return "middle";
  return "start";
}

std::string Fill(const FmiGenericColor& theColor)
{
  if (theColor.isRgb)
    return DaliRgbColor(theColor.color.rgb.red, theColor.color.rgb.green, theColor.color.rgb.blue);
  return DaliCmykColor(theColor.color.cmyk.cyan,
                       theColor.color.cmyk.magenta,
                       theColor.color.cmyk.yellow,
                       theColor.color.cmyk.black);
}

// ASCII slug of an ISO-8859-1 name
std::string Slug(const std::string& theLatin1)
{
  std::string out;
  for (unsigned char c : DaliJson::Latin1ToLower(theLatin1))
  {
    if (c == 0xe4 || c == 0xe5)
      out += 'a';
    else if (c == 0xf6)
      out += 'o';
    else if (std::isalnum(c) != 0)
      out += static_cast<char>(c);
    else
      out += '_';
  }
  return out;
}

std::string Trim(const std::string& theText)
{
  const auto b = theText.find_first_not_of(" \t\r\n");
  if (b == std::string::npos)
    return "";
  const auto e = theText.find_last_not_of(" \t\r\n");
  return theText.substr(b, e - b + 1);
}

std::string FloatToken(float theValue)
{
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "%g", static_cast<double>(theValue));
  return buffer;
}

// The MultiMapping rows of a definition file, as written (after '='): comments removed
std::vector<std::string> MultiMappingRows(const std::string& theFile)
{
  std::vector<std::string> rows;
  std::ifstream in(theFile, std::ios::in | std::ios::binary);
  if (!in)
    return rows;
  std::stringstream buffer;
  buffer << in.rdbuf();
  std::string text = buffer.str();

  // remove /* */ comments (keeping the newlines)
  std::string clean;
  for (std::size_t i = 0; i < text.size(); i++)
  {
    if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '*')
    {
      auto end = text.find("*/", i + 2);
      if (end == std::string::npos)
        end = text.size();
      for (std::size_t j = i; j < end && j < text.size(); j++)
        if (text[j] == '\n')
          clean += '\n';
      i = end + 1;
      continue;
    }
    clean += text[i];
  }

  std::istringstream lines(clean);
  std::string line;
  while (std::getline(lines, line))
  {
    const auto comment = line.find("//");
    if (comment != std::string::npos)
      line.erase(comment);
    const std::string trimmed = Trim(line);
    std::size_t end = 0;
    while (end < trimmed.size() && trimmed[end] != '=' && trimmed[end] != ' ' &&
           trimmed[end] != '\t')
      ++end;
    const std::string keyword = DaliJson::Latin1ToLower(trimmed.substr(0, end));
    if (keyword != "monimuunnos" && keyword != "multimapping")
      continue;
    const auto eq = trimmed.find('=', end);
    if (eq == std::string::npos)
      continue;
    rows.push_back(trimmed.substr(eq + 1));
  }
  return rows;
}

struct MultiSource
{
  std::string file;  // path
  std::string name;  // relative to the include directory, without .inc
  std::vector<std::string> rows;
};

const std::vector<MultiSource>& MultiSources(const std::string& theIncPath)
{
  static std::map<std::string, std::vector<MultiSource>> cache;
  auto it = cache.find(theIncPath);
  if (it != cache.end())
    return it->second;
  auto& sources = cache[theIncPath];
  std::error_code ec;
  if (theIncPath.empty() || !std::filesystem::is_directory(theIncPath, ec))
    return sources;
  std::vector<std::string> files;
  for (auto entry = std::filesystem::recursive_directory_iterator(theIncPath, ec);
       entry != std::filesystem::recursive_directory_iterator();
       entry.increment(ec))
  {
    if (ec)
      break;
    if (entry->is_regular_file(ec) && entry->file_size(ec) < 2000000)
      files.push_back(entry->path().string());
  }
  std::sort(files.begin(), files.end());
  for (const auto& file : files)
  {
    auto rows = MultiMappingRows(file);
    if (rows.empty())
      continue;
    MultiSource source;
    source.file = file;
    source.name = file.substr(theIncPath.size() + (theIncPath.back() == '/' ? 0 : 1));
    if (source.name.size() > 4 && source.name.substr(source.name.size() - 4) == ".inc")
      source.name.erase(source.name.size() - 4);
    source.rows = std::move(rows);
    sources.push_back(std::move(source));
  }
  return sources;
}

// A parsed MultiMapping row (NFmiMultiParamMapping::itsMappingIntervals)
struct ParsedRow
{
  std::vector<float> lo;
  std::vector<float> hi;
  std::string symbol;
};

// Do the source rows [first, first + n) parse to the parsed mapping
bool SameRows(const std::vector<std::string>& theRows,
              std::size_t theFirst,
              const std::vector<ParsedRow>& theMapping,
              int theParams,
              const std::map<std::string, double>& theVariables)
{
  const auto n = theMapping.size();
  if (theFirst + n > theRows.size())
    return false;
  for (std::size_t j = 0; j < n; j++)
  {
    const auto row = DaliParseMultiRow(theRows[theFirst + j], theVariables);
    const auto& parsed = theMapping[j];
    if (row.symbol != parsed.symbol)
      return false;
    for (int i = 0; i < theParams; i++)
    {
      double lo = kFloatMissing;
      double hi = kFloatMissing;
      if (i < static_cast<int>(row.bounds.size()))
      {
        if (!DaliBoundValue(row.bounds[i].lo, theVariables, lo))
          lo = kFloatMissing;
        if (!DaliBoundValue(row.bounds[i].hi, theVariables, hi))
          hi = kFloatMissing;
      }
      if (static_cast<float>(lo) != parsed.lo[i] || static_cast<float>(hi) != parsed.hi[i])
        return false;
    }
  }
  return true;
}

// Sorted positions forming arithmetic progressions: split into maximal runs
template <typename T>
std::vector<std::vector<T>> Progressions(std::vector<T> theItems,
                                         const std::function<double(const T&)>& thePos)
{
  std::vector<std::vector<T>> runs;
  std::stable_sort(theItems.begin(),
                   theItems.end(),
                   [&](const T& a, const T& b) { return thePos(a) < thePos(b) - kTolerance; });
  std::vector<T> current;
  double step = 0;
  for (const auto& item : theItems)
  {
    if (current.empty())
    {
      current.push_back(item);
      continue;
    }
    const double d = thePos(item) - thePos(current.back());
    if (current.size() == 1 && d > kTolerance)
    {
      step = d;
      current.push_back(item);
    }
    else if (current.size() > 1 && std::fabs(d - step) <= kTolerance)
      current.push_back(item);
    else
    {
      runs.push_back(current);
      current.clear();
      current.push_back(item);
    }
  }
  if (!current.empty())
    runs.push_back(current);
  return runs;
}

double Spacing(const std::vector<double>& thePositions)
{
  if (thePositions.size() < 2)
    return 1;
  return (thePositions.back() - thePositions.front()) /
         static_cast<double>(thePositions.size() - 1);
}

}  // namespace

// ----------------------------------------------------------------------
/*!
 * Style classes (defs.styles)
 */
// ----------------------------------------------------------------------

std::string NFmiDaliWriter::CellClass(Block& theBlock,
                                      const std::string& thePostScriptFont,
                                      const FmiGenericColor& theColor,
                                      double theSize,
                                      int theAlignment,
                                      double theLetterSpacing)
{
  Json::Value css = FontStyle(theBlock, thePostScriptFont, theColor, theSize);
  css["text-anchor"] = Anchor(theAlignment);
  if (theLetterSpacing != 0)
    css["letter-spacing"] = DaliJson::FormatNumber(theLetterSpacing) + "px";
  const std::string key = DaliJson::ToString(css);
  auto it = itsStyleNames.find(key);
  if (it != itsStyleNames.end())
    return it->second;
  const std::string name = "c" + std::to_string(itsStyleNames.size() + 1);
  itsStyleNames[key] = name;
  itsStyles["." + name] = css;
  return name;
}

// A value dependent colour: '.v<n>' sorts after the '.c<n>' classes in defs.styles, so its fill
// wins over the base class fill
std::string NFmiDaliWriter::ColourClass(const FmiGenericColor& theColor)
{
  const std::string fill = Fill(theColor);
  auto it = itsColourNames.find(fill);
  if (it != itsColourNames.end())
    return it->second;
  const std::string name = "v" + std::to_string(itsColourNames.size() + 1);
  itsColourNames[fill] = name;
  Json::Value css(Json::objectValue);
  css["fill"] = fill;
  itsStyles["." + name] = css;
  return name;
}

Json::Value NFmiDaliWriter::FontStyle(Block& theBlock,
                                      const std::string& thePostScriptFont,
                                      const FmiGenericColor& theColor,
                                      double theSize) const
{
  Json::Value attributes(Json::objectValue);
  const DaliFont font = itsFonts.Find(thePostScriptFont);
  if (!font.known)
  {
    std::string note = "Font `" + DaliJson::Latin1ToUtf8(thePostScriptFont) +
                       "` is not in fonts.json; its PostScript name is used as the family";
    if (std::find(theBlock.notes.begin(), theBlock.notes.end(), note) == theBlock.notes.end())
      theBlock.notes.push_back(note);
  }
  attributes["font-family"] = font.family;
  if (!font.weight.empty())
    attributes["font-weight"] = font.weight;
  if (!font.style.empty())
    attributes["font-style"] = font.style;
  attributes["font-size"] = DaliJson::FormatNumber(theSize) + "px";
  const std::string fill = Fill(theColor);
  if (fill != "#000000")
    attributes["fill"] = fill;
  return attributes;
}

const std::set<std::string>* NFmiDaliWriter::HandledSet(const std::set<std::string>& theNames)
{
  itsHandledSets.push_back(theNames);
  return &itsHandledSets.back();
}

const std::map<std::string, double>& NFmiDaliWriter::Variables()
{
  if (!itsVariablesRead)
  {
    itsVariablesRead = true;
    const std::string inc = NFmiSettings::Optional<std::string>("press::incpath", "");
    std::ifstream in(inc + "/season_status.txt", std::ios::in | std::ios::binary);
    if (in)
    {
      std::stringstream buffer;
      buffer << in.rdbuf();
      itsVariables = DaliReadVariables(buffer.str());
    }
  }
  return itsVariables;
}

// ----------------------------------------------------------------------
/*!
 * data/converter/symbols.json
 */
// ----------------------------------------------------------------------

const Json::Value& NFmiDaliWriter::Symbols()
{
  if (!itsSymbolsRead)
  {
    itsSymbolsRead = true;
    const std::string file = DataFile("symbols.json", false);
    std::error_code ec;
    if (std::filesystem::exists(file, ec))
      itsSymbols = DaliJson::ReadFile(file);
  }
  return itsSymbols;
}

std::string NFmiDaliWriter::SymbolName(const std::string& theSet,
                                       const std::string& theSymbol,
                                       bool& theFound)
{
  const std::string dir =
      NFmiSettings::Optional<std::string>("press::path", "") + "/symbols/" + theSet + "/";
  std::string symbol = theSymbol;
  std::string file = dir + symbol + ".ai";
  theFound = NFmiFileSystem::FileExists(file);
  if (!theFound)
  {
    // A symbol missing from its set may have a substitute (data/converter/symbols.json), e.g.
    // WeatherSymbol3 64 (heavy thunder) drawn with symbol_63 in the FMI Classic sets
    const auto& substitute = Symbols()["substitutes"][theSet][theSymbol];
    if (substitute.isString() && NFmiFileSystem::FileExists(dir + substitute.asString() + ".ai"))
    {
      symbol = substitute.asString();
      file = dir + symbol + ".ai";
      theFound = true;
    }
  }
  const std::string name = DaliJson::Latin1ToUtf8("converted/symbols/" + theSet + "/" + symbol);
  std::ostringstream line;
  line << "symbol\t" << name << "\t" << DaliJson::Latin1ToUtf8(file) << "\t";
  itsAssets.insert(line.str());
  return name;
}

namespace
{
// ----------------------------------------------------------------------
/*!
 * qdpress NFmiParamRect::ReadCurrentValue: with a modifier the period is the window length, and a
 * mean of these grid parameters goes through InterpolatedTimePeriodFloatValue (newbase
 * TimePeriodValue), which skips missing time steps; other parameters use NFmiDataModifierAvg,
 * missing as soon as one step is missing (unless AllowMissing). E.g. a PrecipitationForm missing in
 * the dry hours of the window still gives the form of the wet ones. Applied to a cell part once its
 * parameter(s) and aggregate are known: a multisymbol gets one aggregate per parameter.
 */
// ----------------------------------------------------------------------

void PeriodValueAggregates(Json::Value& thePart)
{
  static const std::set<std::string> periodValueParams = {"PrecipitationForm",
                                                          "Precipitation1h",
                                                          "TotalWindMS",
                                                          "MiddleAndLowCloudCover",
                                                          "WeatherSymbol1",
                                                          "WeatherAndCloudiness"};
  const Json::Value aggregate = thePart.get("aggregate", Json::Value());
  if (!aggregate.isObject() || aggregate.get("function", "").asString() != "mean" ||
      aggregate.isMember("allow_missing"))
    return;
  const Json::Value params = thePart.get("parameters", Json::Value());
  const Json::Value param = thePart.get("parameter", Json::Value());
  if (params.isArray())
  {
    bool any = false;
    Json::Value perParam(Json::arrayValue);
    for (const auto& p : params)
    {
      Json::Value a = aggregate;
      if (p.isString() && periodValueParams.count(p.asString()) > 0)
      {
        a["allow_missing"] = true;
        any = true;
      }
      perParam.append(a);
    }
    if (any)
      thePart["aggregate"] = perParam;
  }
  else if (param.isString() && periodValueParams.count(param.asString()) > 0)
  {
    Json::Value a = aggregate;
    a["allow_missing"] = true;
    thePart["aggregate"] = a;
  }
}

}  // namespace

// ----------------------------------------------------------------------
/*!
 * Common parts of a cell: parameter, aggregate, colour classes
 */
// ----------------------------------------------------------------------

void NFmiDaliWriter::AddAggregate(Block& theBlock, NFmiParamRect* theRect, TableCell& theCell)
{
  auto& r = *theRect;

  // A multisymbol keeps the hour of the cell (Hour = 0 in a cell of a segment at 12): the night
  // variants are chosen by the sun elevation at the cell time, which the window does not move.
  // The window of the local day of the cell time is the window of the segment day only on the
  // same day: with another day a window of absolute hours is moved back by the days (local days
  // of the table: UTC plus 2 hours except in the UTC mode)
  const bool keepHourWanted = (theCell.kind == "multisymbol" && theCell.relHour != 0);
  bool keepHour = keepHourWanted;
  long dayShift = 0;
  if (keepHourWanted && theBlock.object != nullptr)
  {
    const auto* param = static_cast<const NFmiPressParam*>(theBlock.object);
    const bool utcMode = !param->fStationsAreLocalTime && !theBlock.localHour;
    const int base = static_cast<int>(param->itsFirstPlotTime.GetHour()) +
                     (theBlock.localHour ? 2 : 0) + (utcMode ? 0 : 2);
    auto floorDiv = [](int a) { return a >= 0 ? a / 24 : -((-a + 23) / 24); };
    dayShift = floorDiv(base + theCell.relHour) - floorDiv(base);
  }
  std::string function;
  switch (r.itsModifier)
  {
    case kMaximum:
      function = "max";
      theCell.handled.insert("dMaximum");
      break;
    case kMinimum:
      function = "min";
      theCell.handled.insert("dMinimum");
      break;
    case kMean:
      function = "mean";
      theCell.handled.insert("dMean");
      break;
    case kSum:
      function = "sum";
      theCell.handled.insert("dSum");
      break;
    case kWeightedMean:
      // qdpress resets the start/centre/end weights to 1 for every modifier (NFmiParamRect
      // "aina 1"), so InterpolatedTimePeriodFloatValue reduces to newbase TimePeriodValue with
      // equal factors: the plain mean of the time steps from the one nearest the start to the
      // end, missing values skipped
      function = "mean";
      theCell.handled.insert("dWeightedMean");
      break;
    default:
      break;
  }
  if (r.itsIntegrationPeriod.period != kUnsignedLongMissing && r.itsIntegrationPeriod.period > 0)
    theCell.notes.push_back("IntegrationPeriod (weighted mean around the time) is not supported");
  if (function.empty())
    return;
  if (r.itsFirstExtremRelHour < -23 || r.itsFirstExtremRelHour > r.itsLastExtremRelHour)
  {
    theCell.notes.push_back("aggregate hours " + std::to_string(r.itsFirstExtremRelHour) + " " +
                            std::to_string(r.itsLastExtremRelHour) +
                            " are outside the Dali limits; momentary value used");
    theCell.handled.erase("dMaximum");
    theCell.handled.erase("dMinimum");
    theCell.handled.erase("dMean");
    theCell.handled.erase("dSum");
    return;
  }

  Json::Value aggregate(Json::objectValue);
  aggregate["function"] = function;
  Json::Value hours(Json::arrayValue);
  long first = r.itsFirstExtremRelHour;
  long last = r.itsLastExtremRelHour;
  aggregate["hours"] = hours;
  if (keepHour && dayShift != 0 && !r.fGivenHoursAreRelative)
  {
    if (first - 24 * dayShift < -23)
    {
      keepHour = false;  // out of the Dali window limits: the hours are not moved
      theCell.notes.push_back("the cell hour moves the window to another day: the cell hour is not kept");
    }
    else
    {
      first -= 24 * dayShift;
      last -= 24 * dayShift;
    }
  }
  if (r.fGivenHoursAreRelative)
  {
    // qdpress: the hours are relative to the cell's own hour (UpdateModifierTimes)
    if (!keepHour)
    {
      first += theCell.relHour;
      last += theCell.relHour;
    }
    aggregate["relative"] = true;
    theCell.handled.insert("dGivenRelHours");
  }
  aggregate["hours"].append(static_cast<Json::Int>(first));
  aggregate["hours"].append(static_cast<Json::Int>(last));
  if (r.itsFirstExtremYear != kLongMissing)
  {
    Json::Value years(Json::arrayValue);
    years.append(static_cast<Json::Int>(r.itsFirstExtremYear));
    years.append(static_cast<Json::Int>(r.itsLastExtremYear));
    aggregate["years"] = years;
    theCell.handled.insert("dYearPeriod");
  }
  if (r.fAllowMissing || r.itsModifier == kWeightedMean)  // the weighted mean skips missing steps
  {
    aggregate["allow_missing"] = true;
    theCell.handled.insert("dAllowMissing");
  }
  if (r.fTempNotMean)
  {
    aggregate["temp_not_mean"] = true;
    theCell.handled.insert("dTempNotMean");
  }
  if (r.itsEnvironment.UseBackupPreviousDay())
  {
    aggregate["backup_day"] = true;
    theCell.notes.push_back(
        "UseBackupPreviousDay: qdpress moves the window a day back only when the data does not "
        "reach the time yet; Dali backup_day always does");
  }
  for (auto& part : theCell.parts)
  {
    part.json["aggregate"] = aggregate;
    PeriodValueAggregates(part.json);
  }
  // The window is on the local day of the segment time (CalculatePeriodTime); an own Hour of
  // the cell only moves relative hours, which are folded into them above
  if (!keepHour)
    theCell.relHour = 0;
}

void NFmiDaliWriter::AddColourClasses(NFmiParamRect* theRect, TableCell& theCell)
{
  auto* text = dynamic_cast<NFmiTextParamRect*>(theRect);
  if (text == nullptr || text->itsCurrentNumOfColMaps == 0)
    return;
  // NFmiNumberParamRect::MapColor, NFmiLetterParamRect::MapColor: min <= value <= max, the
  // first match; MapColor of the other text cells returns the cell colour
  if (dynamic_cast<NFmiNumberParamRect*>(theRect) == nullptr &&
      dynamic_cast<NFmiLetterParamRect*>(theRect) == nullptr)
  {
    theCell.notes.push_back(
        "CMYKMapping/RGBMapping has no effect on this cell type in qdpress; not converted");
    return;
  }
  Json::Value classes(Json::arrayValue);
  for (unsigned long i = 0; i < text->itsCurrentNumOfColMaps; i++)
  {
    const auto& map = text->itsColorMapping[i];
    Json::Value entry = DaliInclusiveRange(map.minValue, map.maxValue).ToJson();
    entry["class"] = ColourClass(map.color);
    classes.append(entry);
  }
  for (auto& part : theCell.parts)
    part.json["classes"] = classes;
  theCell.handled.insert("dCMYKMapping");
  theCell.handled.insert("dRGBMapping");
}

// ----------------------------------------------------------------------
/*!
 * One param rect -> cell
 */
// ----------------------------------------------------------------------

bool NFmiDaliWriter::MakeCell(Block& theBlock,
                              NFmiPressParam* theParam,
                              NFmiParamRect* theRect,
                              TableCell& theCell,
                              bool theAreaOperation)
{
  auto& r = *theRect;
  theCell.relHour = r.itsFirstPlotHours - theParam->itsFirstPlotHours;
  if (theCell.relHour != 0)
    theCell.handled.insert("dHour");

  // Features no cell type converts
  if (r.IsMaxMinPlotting())
  {
    theCell.notes.push_back(
        "Extremes (local maxima and minima plotted on a map) are converted only for a #Letter of "
        "a map placed segment (a centres layer)");
    return false;
  }
  if (r.itsAreaModifier != kNoneModifier && !theAreaOperation)
  {
    theCell.notes.push_back("area operation outside an area operation segment is not converted");
    return false;
  }
  if (r.fPutInStorage)
  {
    theCell.notes.push_back(
        "PutInStorage: the value is stored for another cell, not drawn; "
        "storage is not supported");
    return false;
  }
  if (r.fUseFromStorage || r.fUseFromStorageInFrontOf || r.fUseFromStorageConditionally)
    theCell.notes.push_back("UseFromStorage is not supported");
  if (r.itsRoundingNumber != kLongMissing)
    theCell.notes.push_back("Rounding is not supported");
  if (r.itsValueIntervalMin != kFloatMissing)
    theCell.notes.push_back("AcceptanceInterval is not supported");
  if (r.itsInterval2NumberMin != kFloatMissing)
    theCell.notes.push_back("Interval2Number is not supported");
  if (r.fRandomModifying)
    theCell.notes.push_back("Random modification is dropped (M3 decision)");
  // NFmiParamRect::JustifyConturPlace: the pointgrid key isoline_label (number, letter and symbol
  // cells); the radius and the step are page units = layer pixels, like the other offsets
  if (r.itsEquiDistance > 0 && (r.IsEquiDistanceAndCorrMode() || r.IsEquiDistanceMode()))
  {
    const bool adjust = r.IsEquiDistanceAndCorrMode();
    if (dynamic_cast<NFmiNumberParamRect*>(theRect) != nullptr ||
        dynamic_cast<NFmiLetterParamRect*>(theRect) != nullptr ||
        dynamic_cast<NFmiSymbolParamRect*>(theRect) != nullptr)
    {
      Json::Value label(Json::objectValue);
      label["step"] = DaliJson::Number(r.itsEquiDistance);
      if (adjust)
      {
        label["mode"] = "adjust";
        label["radius"] = DaliJson::Number(r.itsEquiRadius);
      }
      else
      {
        label["mode"] = "snap";
        label["tolerance"] = DaliJson::Number(r.itsEquiDistanceHalfInterval);
      }
      theCell.isolineLabel = label;
      theCell.handled.insert({"dEquiDistanceMarking", "dEquiDistanceJust"});
      if (adjust && r.IsEquiDistanceMode())
        theCell.notes.push_back(
            "EquidistanceMarking together with EquidistanceAndAdjusting: only the adjusting is "
            "converted");
    }
    else
      theCell.notes.push_back("Equidistance marking is not supported in this cell type");
  }
  if (r.fIsProbability)
    theCell.notes.push_back("Probability is not supported");
  if (r.itsValueOption != kNoneValueOption)
    theCell.notes.push_back("Fahrenheit/DegreeDays is not supported");
  if (r.itsRealPar != 0 || r.fMeanWindToMax)
    theCell.notes.push_back("Parameter " + std::to_string(r.itsRealPar) +
                            " (derived from parameter 21 by qdpress) is not supported");
  if (r.fSupplementForMissing)
    theCell.notes.push_back("SupplementForMissing is not supported");
  if (r.fUseBackupTime)
    theCell.notes.push_back("UseBackupTime is not supported");
  if (r.itsAlternating.X() != 0 || r.itsAlternating.Y() != 0)
    theCell.notes.push_back(
        "PlaceMoveAlternating is not supported (the even stations are not "
        "moved)");
  if (r.IsMoonPhase())
    theCell.notes.push_back("Moon phase symbols are not supported");
  if (r.itsLevel.LevelValue() != 0 && r.itsLevel.LevelValue() != kFloatMissing)
    theCell.notes.push_back("Level is not supported (surface data)");

  // NFmiParamRect::PointOnParam, PointOnMultiParam: a parameter not in the data draws nothing
  // (Dali would throw)
  {
    auto* data = theParam->itsDataIter;
    std::vector<unsigned long> idents;
    if (r.itsMultiMapping != nullptr)
    {
      for (int i = 0; i < r.itsMultiMapping->itsNumOfParams; i++)
        idents.push_back(static_cast<unsigned long>(r.itsMultiParams[i]));
    }
    else if (dynamic_cast<NFmiTimeParamRect*>(theRect) == nullptr &&
             !(dynamic_cast<NFmiSymbolParamRect*>(theRect) != nullptr &&
               dynamic_cast<NFmiSymbolParamRect*>(theRect)->fIsConstSymbol))
    {
      idents.push_back(r.itsIdentPar);
      if (auto* rot = dynamic_cast<NFmiRotatingParamRect*>(theRect))
        idents.push_back(rot->itsSecondDataIdent.GetParamIdent());
    }
    for (auto id : idents)
    {
      if (id == kFmiHourlyMaximumWindSpeed)
      {
        theCell.notes.push_back(
            "parameter HourlyMaximumWindSpeed (466) is converted as HourlyMaximumGust (467)");
        id = kFmiHourlyMaximumGust;
      }
      // Dali computes SolarElevation as qdpress does when the data lacks it
      if (id == kFmiSolarElevation)
        continue;
      if (id == kFmiChillFactor)
      {
        theCell.notes.push_back("parameter " + ParamName(id) +
                                " is computed by qdpress; Dali reads it from the data");
        continue;
      }
      if (data != nullptr && !data->Param(NFmiParam(id)))
      {
        theCell.notes.push_back("parameter " + ParamName(id) + " (" + std::to_string(id) +
                                ") is not in the data: qdpress draws nothing, not converted");
        return false;
      }
    }
  }

  bool ok = false;
  if (dynamic_cast<NFmiExtremeTimeParamRect*>(theRect) != nullptr ||
      dynamic_cast<NFmiExtremePlaceParamRect*>(theRect) != nullptr ||
      dynamic_cast<NFmiSubstituteParamRect*>(theRect) != nullptr ||
      dynamic_cast<NFmiScalingParamRect*>(theRect) != nullptr)
  {
    theCell.notes.push_back(theCell.kind + " is not converted");
    return false;
  }
  if (auto* sun = dynamic_cast<NFmiSunTimeParamRect*>(theRect))
  {
    // NFmiSunTimeParamRect::TimeToWrite: the sun event of the segment time at the station,
    // drawn as a timetext layer per station and time
    ok = MakeTimeCell(theBlock, theRect, theCell);
    theCell.kind = "suntime";
    theCell.sunrise = sun->fIsSunRise;
    theCell.handled.insert({"dSunTime", "dSunRise", "dSunSet"});
  }
  else if (dynamic_cast<NFmiTimeParamRect*>(theRect) != nullptr)
    ok = MakeTimeCell(theBlock, theRect, theCell);
  else if (dynamic_cast<NFmiNumberParamRect*>(theRect) != nullptr)
    ok = MakeNumberCell(theBlock, theRect, theCell);
  else if (dynamic_cast<NFmiLetterParamRect*>(theRect) != nullptr)
    ok = MakeLetterCell(theBlock, theRect, theCell);
  else if (dynamic_cast<NFmiSymbolParamRect*>(theRect) != nullptr)
    ok = MakeSymbolCell(theBlock, theRect, theCell);
  else
    theCell.notes.push_back(theCell.kind + " is not converted");
  if (!ok)
    return false;

  // A multisymbol integrates every parameter over the period of the cell
  if (theCell.kind != "time" && theCell.kind != "suntime" && theCell.kind != "image")
  {
    AddAggregate(theBlock, theRect, theCell);
    // YearData (NFmiPressParam::WritePS): the segment time gets the year of the data
    if (theParam->fYearData && theParam->itsDataIter != nullptr)
    {
      const int year = theParam->itsDataIter->TimeDescriptor().FirstTime().GetYear();
      for (auto& part : theCell.parts)
      {
        if (!part.json.isMember("aggregate"))
        {
          theCell.notes.push_back(
              "YearData: a momentary value of climatology data is not supported (the data "
              "year " +
              std::to_string(year) + ")");
          continue;
        }
        if (part.json["aggregate"].isMember("years"))
          continue;
        Json::Value years(Json::arrayValue);
        years.append(year);
        years.append(year);
        part.json["aggregate"]["years"] = years;
      }
    }
  }
  // ValueFactor: qdpress multiplies the value after reading it (NFmiParamRect::ReadCurrentValue)
  if (r.itsValueFactor != 1.)
  {
    theCell.handled.insert("dValueFactor");
    for (auto& part : theCell.parts)
    {
      const std::string type = part.json.get("type", "").asString();
      if (type != "number" && type != "text" && type != "symbol" && type != "multisymbol")
        continue;
      const double factor = DaliJson::Round(r.itsValueFactor, 6);
      if (factor == std::trunc(factor) && std::fabs(factor) < 1e15)
        part.json["factor"] = Json::Value(static_cast<Json::Int64>(factor));
      else
        part.json["factor"] = Json::Value(factor);
    }
  }
  if (theCell.kind == "number" || theCell.kind == "text")
    AddColourClasses(theRect, theCell);

  theCell.handled.insert({"dPlaceMove", "dRelPlace", "dTimeTableActive"});
  return true;
}

// ----------------------------------------------------------------------
/*!
 * #Number, #WindSpeed
 */
// ----------------------------------------------------------------------

bool NFmiDaliWriter::MakeNumberCell(Block& theBlock, NFmiParamRect* theRect, TableCell& theCell)
{
  auto* number = dynamic_cast<NFmiNumberParamRect*>(theRect);
  auto& r = *number;

  // A Mapping of the missing value only (e.g. "32700 32700 None") changes only the missing text
  bool missingOnly = (r.itsMapping != nullptr && r.itsMapping->GetSize() > 0);
  for (unsigned long i = 0; missingOnly && i < r.itsMapping->GetSize(); i++)
    missingOnly = (r.itsMapping->itsMappingIntervals[i].itsBottomValue >= 32700 - 0.5);

  if (r.itsMapping != nullptr && r.itsMapping->GetSize() > 0 && !missingOnly)
  {
    // A mapped number prints the mapped text; values outside the mapping print as numbers,
    // which a Dali text cell cannot do
    theCell.notes.push_back(
        "Mapping on #Number: converted as a text cell; values outside the mapping (qdpress "
        "prints them as numbers) are not drawn");
    return MakeLetterCell(theBlock, theRect, theCell);
  }

  const std::string format = Str(r.itsFormat);
  DaliNumberFormat f = DaliTranslatePrintf(format);
  for (const auto& gap : f.gaps)
    theCell.notes.push_back(gap);

  Json::Value fmt(Json::objectValue);
  fmt["precision"] = f.precision;
  if (f.plus != "none")
    fmt["plus"] = f.plus;
  if (f.wholeFrom)
    fmt["whole_from"] = 0.95;
  fmt["decimal_separator"] = (r.fDotToComma ? "," : ".");
  if (r.fDotToComma)
    theCell.handled.insert("dDotToComma");

  const bool longMinus = r.itsEnvironment.GetLongNumberMinus();
  const std::string minus = (longMinus ? DaliPostScriptText("\\226") : std::string("-"));
  if (longMinus)
    fmt["minus"] = minus;

  // NFmiTextParamRect::Construct: AddInFront + text + AddAfter, '_' as a space
  std::string prefix = DaliPostScriptText(Str(r.itsAddInFront)) + f.prefix;
  std::string suffix = f.suffix + DaliPostScriptText(Str(r.itsAddAfter));
  if (r.fParenthesis)
  {
    prefix = "(" + prefix;
    suffix += ")";
    theCell.handled.insert("dParenthesis");
  }
  if (!prefix.empty())
    fmt["prefix"] = prefix;
  if (!suffix.empty())
    fmt["suffix"] = suffix;
  if (r.itsAddInFront.IsValue())
    theCell.handled.insert("dAddTextInFront");
  if (r.itsAddAfter.IsValue())
    theCell.handled.insert("dAddTextAfter");

  // The missing value: "-" (or the long minus) through Construct, which does not add some
  // units after a lone "-" (the comparison never matches the four characters of a long minus)
  std::string missing;
  {
    const std::string after = Str(r.itsAddAfter);
    std::string text = (r.fParenthesis ? "(" : "") + std::string(longMinus ? "\\226" : "-") +
                       (r.fParenthesis ? ")" : "");
    text = Str(r.itsAddInFront) + text;
    const bool unit = (after == "m" || after == "_m" || after == "cm" || after == "_cm" ||
                       after == "mm" || after == "_mm" || after == "\260" || after == "m/s");
    if (!after.empty() && !(text == "-" && unit))
      text += after;
    missing = DaliPostScriptText(text);
  }
  if (missingOnly)
  {
    // NFmiNumberParamRect: the mapped text of the missing value (None draws nothing)
    const std::string symbol = Str(r.itsMapping->itsMappingIntervals[0].itsSymbol);
    missing =
        (symbol == "None" ? std::string()
                          : DaliPostScriptText(Str(r.itsAddInFront) + symbol + Str(r.itsAddAfter)));
    theCell.handled.insert("dTextMapping");
  }

  if (r.fZeroMinus)
    theCell.notes.push_back("ZeroWithMinus (zero printed as a dash) is not supported");
  if (r.fDetachSign)
    theCell.notes.push_back("DetachSign (a space after the sign) is not supported");
  if (r.fUpperCase || r.fLowerCase || r.fFirstUpperCase)
    theCell.handled.insert({"dPRUpperCase", "dPRLowerCase", "dPRFirstUpperCase"});
  if (r.fAddStationName)
    theCell.notes.push_back("AddStationName is not supported");
  if (r.itsWidthFactor != 1.)
    theCell.notes.push_back("WidthFactor is not supported");

  theCell.kind = "number";
  theCell.stationActivity = true;
  TableCell::Part part;
  part.json["type"] = "number";
  part.json["parameter"] = ParamName(r.itsIdentPar);
  part.json["format"] = fmt;
  Json::Value miss(Json::objectValue);
  miss["text"] = missing;
  part.json["missing"] = miss;
  theCell.parts.push_back(part);
  theCell.handled.insert({"dNumber",
                          "dWindSpeed",
                          "dParam",
                          "dFormat",
                          "dParamSize",
                          "dFont",
                          "dAlignment",
                          "dColor",
                          "dRGBColor",
                          "dStationTableActive"});
  return true;
}

// ----------------------------------------------------------------------
/*!
 * #Letter (and a mapped #Number): value -> text
 */
// ----------------------------------------------------------------------

bool NFmiDaliWriter::MakeLetterCell(Block& /* theBlock */,
                                    NFmiParamRect* theRect,
                                    TableCell& theCell)
{
  auto* text = dynamic_cast<NFmiTextParamRect*>(theRect);
  auto& r = *text;
  if (r.itsMultiMapping != nullptr)
  {
    theCell.notes.push_back(
        "MultiMapping to texts is not supported (Dali multi-parameter cells draw symbols)");
    return false;
  }
  if (auto* letter = dynamic_cast<NFmiLetterParamRect*>(theRect))
    if (letter->itsColumnText != nullptr)
    {
      theCell.notes.push_back("#ColumnText in a #Letter is not supported");
      return false;
    }
  if (r.itsMapping == nullptr || r.itsMapping->GetSize() == 0)
  {
    theCell.notes.push_back("#Letter without Mapping draws nothing");
    return false;
  }

  const bool longMinus = r.itsEnvironment.GetLongNumberMinus();
  const int textCase = (r.fUpperCase ? 1 : (r.fLowerCase ? -1 : 0));
  if (r.fFirstUpperCase)
    theCell.notes.push_back("Capitalize is not supported");
  auto construct = [&](const std::string& theLatin1)
  {
    std::string s = theLatin1;
    if (longMinus && s == "-")
      s = "\\226";
    return DaliPostScriptText(Str(r.itsAddInFront) + s + Str(r.itsAddAfter), textCase);
  };

  Json::Value texts(Json::arrayValue);
  bool seasonal = false;
  for (unsigned long i = 0; i < r.itsMapping->GetSize(); i++)
  {
    const auto& interval = r.itsMapping->itsMappingIntervals[i];
    Json::Value entry = DaliMappingRange(interval.itsBottomValue, interval.itsTopValue).ToJson();
    const std::string symbol = Str(interval.itsSymbol);
    entry["text"] = (symbol == "None" ? std::string() : construct(symbol));
    const std::string lower = DaliJson::Latin1ToLower(symbol);
    if (lower.find("l\344mmint\344") != std::string::npos ||
        lower.find("varmt") != std::string::npos)
      seasonal = true;
    texts.append(entry);
  }
  if (seasonal)
    theCell.notes.push_back("ModifyTextBySeason (winter words for warm) is not supported");

  Json::Value miss(Json::objectValue);
  miss["text"] = "";
  // A missing value goes through the mapping first (NFmiParamMapping::Map of 32700)
  std::vector<std::pair<double, double>> intervals;
  for (unsigned long i = 0; i < r.itsMapping->GetSize(); i++)
    intervals.emplace_back(r.itsMapping->itsMappingIntervals[i].itsBottomValue,
                           r.itsMapping->itsMappingIntervals[i].itsTopValue);
  const int missingInterval = DaliMissingInterval(intervals);
  if (missingInterval >= 0)
  {
    const std::string symbol = Str(r.itsMapping->itsMappingIntervals[missingInterval].itsSymbol);
    miss["text"] = (symbol == "None" ? std::string() : construct(symbol));
  }
  if (r.itsMissingString != nullptr)
  {
    // NFmiLetterParamRect::WritePS: the Missing text for any value without a mapping
    const std::string m = construct(Str(*r.itsMissingString));
    if (missingInterval < 0)
      miss["text"] = m;
    Json::Value entry(Json::objectValue);
    entry["text"] = m;
    texts.append(entry);
    theCell.handled.insert("dMissingValueString");
  }

  if (r.fAddStationName)
  {
    // NFmiTextParamRect: the mapped text followed by the station name; in practice a mapping
    // over every value is used to write the names on a map: a name cell
    theCell.notes.push_back(
        "AddStationName: converted as a name cell (the mapped text before "
        "the name and drawing only when the value maps are dropped)");
    theCell.kind = "text";
    TableCell::Part part;
    part.json["type"] = "name";
    theCell.parts.push_back(part);
    theCell.handled.insert({"dLetter",
                            "dParam",
                            "dTextMapping",
                            "dParamSize",
                            "dFont",
                            "dAlignment",
                            "dColor",
                            "dRGBColor",
                            "dAddStationName"});
    return true;
  }

  theCell.kind = "text";
  TableCell::Part part;
  part.json["type"] = "text";
  part.json["parameter"] = ParamName(r.itsIdentPar);
  part.json["texts"] = texts;
  part.json["missing"] = miss;
  theCell.parts.push_back(part);
  theCell.handled.insert({"dLetter",
                          "dParam",
                          "dTextMapping",
                          "dParamSize",
                          "dFont",
                          "dAlignment",
                          "dColor",
                          "dRGBColor",
                          "dAddTextInFront",
                          "dAddTextAfter",
                          "dPRUpperCase",
                          "dPRLowerCase"});
  if (dynamic_cast<NFmiNumberParamRect*>(theRect) != nullptr)
    theCell.handled.insert({"dNumber", "dWindSpeed"});
  return true;
}

// ----------------------------------------------------------------------
/*!
 * #Time in #Parameters: a time header (see ConvertTables)
 */
// ----------------------------------------------------------------------

bool NFmiDaliWriter::MakeTimeCell(Block& /* theBlock */, NFmiParamRect* theRect, TableCell& theCell)
{
  auto* time = dynamic_cast<NFmiTimeParamRect*>(theRect);
  std::string language = itsLanguage;
  DaliTimeFormat format;
  std::string code;
  const DaliCase textCase =
      time->fUpperCase ? DaliCase::Upper : (time->fLowerCase ? DaliCase::Lower : DaliCase::None);
  if (time->itsStringNameTimeFormat.IsValue())
  {
    code = Str(time->itsStringNameTimeFormat);
    format = DaliTranslateTimeCode(code, language, textCase);
  }
  else
  {
    code = "mask " + std::to_string(time->itsFormat);
    format = DaliTranslateTimeMask(time->itsFormat, language, textCase);
  }
  for (const auto& gap : format.gaps)
    theCell.notes.push_back("Time format `" + DaliJson::Latin1ToUtf8(code) + "`: " + gap);
  theCell.timeFormat = format.format;
  theCell.kind = "time";
  theCell.stationActivity = true;
  theCell.finnishTimezone = time->fFinnishTimezone;
  if (time->fFinnishTimezone)
    theCell.handled.insert("dFinnishTimezone");
  if (time->fParenthesis)
  {
    theCell.timeFormat = "(" + theCell.timeFormat + ")";
    theCell.handled.insert("dParenthesis");
  }
  // NFmiTextParamRect::Construct: AddInFront + time + AddAfter ('%' is literal in the format)
  auto literal = [](const std::string& theLatin1)
  {
    std::string out;
    for (char c : DaliPostScriptText(theLatin1))
      out += (c == '%' ? std::string("%%") : std::string(1, c));
    return out;
  };
  if (time->itsAddInFront.IsValue() || time->itsAddAfter.IsValue())
  {
    theCell.timeFormat =
        literal(Str(time->itsAddInFront)) + theCell.timeFormat + literal(Str(time->itsAddAfter));
    theCell.handled.insert({"dAddTextInFront", "dAddTextAfter"});
  }
  TableCell::Part part;
  theCell.parts.push_back(part);
  theCell.handled.insert({"dTime",
                          "dTimeFormat",
                          "dParamSize",
                          "dFont",
                          "dAlignment",
                          "dColor",
                          "dRGBColor",
                          "dStationTableActive"});
  return true;
}

// ----------------------------------------------------------------------
/*!
 * #Symbol, #RotatingSymbol, #WindDirection, #FixedSymbol in #Parameters
 */
// ----------------------------------------------------------------------

bool NFmiDaliWriter::MakeSymbolCell(Block& theBlock, NFmiParamRect* theRect, TableCell& theCell)
{
  auto* symbol = dynamic_cast<NFmiSymbolParamRect*>(theRect);
  auto& r = *symbol;
  const std::string set = Str(r.itsSymbolSetName);
  auto* rotating = dynamic_cast<NFmiRotatingParamRect*>(theRect);

  if (r.itsRotatingAngle != kFloatMissing)
    theCell.notes.push_back("RotatingAngle (a fixed rotation) is not supported");
  if (dynamic_cast<NFmi2SymbolParamRect*>(theRect) != nullptr && rotating == nullptr)
  {
    theCell.notes.push_back(theCell.kind + " is not converted");
    return false;
  }

  std::vector<std::string> missingFiles;
  auto name = [&](const std::string& theSymbol)
  {
    bool found = false;
    std::string n = SymbolName(set, theSymbol, found);
    if (!found &&
        std::find(missingFiles.begin(), missingFiles.end(), theSymbol) == missingFiles.end())
      missingFiles.push_back(theSymbol);
    return n;
  };

  if (r.fIsConstSymbol)
  {
    theCell.kind = "image";
    theCell.symbol = Str(r.itsConstSymbol);
    theCell.handled.insert({"dConstSymbol", "dConstSymbolName", "dSymbolDirectory", "dRelSize"});
    return true;
  }

  TableCell::Part part;
  part.json["type"] = "symbol";
  if (r.itsMultiMapping != nullptr)
  {
    part.json = Json::Value(Json::objectValue);
    part.json["type"] = "multisymbol";
    theCell.kind = "multisymbol";
    // filled by ConvertTables (needs the source range)
  }
  else
  {
    theCell.kind = "symbol";
    if (r.itsMapping == nullptr || r.itsMapping->GetSize() == 0)
    {
      theCell.notes.push_back("#Symbol without Mapping draws nothing");
      return false;
    }
    Json::Value symbols(Json::arrayValue);
    bool scaled = false;
    for (unsigned long i = 0; i < r.itsMapping->GetSize(); i++)
    {
      const auto& interval = r.itsMapping->itsMappingIntervals[i];
      Json::Value entry;
      if (interval.fIsScaled)
      {
        scaled = true;
        entry = Json::Value(Json::objectValue);
        entry["lolimit"] = interval.itsBottomValue;
        entry["hilimit"] = interval.itsTopValue + kDaliRangeEpsilon;
      }
      else
        entry = DaliMappingRange(interval.itsBottomValue, interval.itsTopValue).ToJson();
      const std::string s = Str(interval.itsSymbol);
      if (s != "None")
        entry["symbol"] = name(s);
      symbols.append(entry);
    }
    if (scaled)
      theCell.notes.push_back("ScaledSymbol (size by value) is not supported: drawn unscaled");
    // A missing value: the mapping of 32700 first (NFmiParamMapping::Map), else the Missing
    // symbol (NFmiSymbolParamRect::WritePS)
    std::vector<std::pair<double, double>> intervals;
    for (unsigned long i = 0; i < r.itsMapping->GetSize(); i++)
      intervals.emplace_back(r.itsMapping->itsMappingIntervals[i].itsBottomValue,
                             r.itsMapping->itsMappingIntervals[i].itsTopValue);
    const int missingInterval = DaliMissingInterval(intervals);
    if (missingInterval >= 0)
    {
      const std::string s = Str(r.itsMapping->itsMappingIntervals[missingInterval].itsSymbol);
      if (s != "None")
        part.json["missing_symbol"] = name(s);
    }
    else if (r.itsMissingString != nullptr)
    {
      part.json["missing_symbol"] = name(Str(*r.itsMissingString));
      theCell.handled.insert("dMissingValueString");
    }
    part.json["parameter"] = ParamName(r.itsIdentPar);
    part.json["symbols"] = symbols;
    Json::Value miss(Json::objectValue);
    miss["text"] = "";
    part.json["missing"] = miss;
    theCell.handled.insert({"dMapping", "dParam"});
  }

  // Geometry: NFmiSymbolParamRect::WritePS (itsDefToProductScale from the definition box to
  // the cell rectangle) is computed by ConvertTables; here the scale relative to it
  theCell.parts.push_back(part);

  if (rotating != nullptr)
  {
    auto& rot = *rotating;
    // map north correction: "north": "true" in pointgrids (ConvertPointGrids), a note in tables
    theCell.verticalLongitude = rot.itsVerticalLong;
    if (rot.itsVerticalLong != kFloatMissing)
      theCell.handled.insert("dVerticalLong");
    Json::Value rotate(Json::objectValue);
    rotate["parameter"] = ParamName(rot.itsSecondDataIdent.GetParamIdent());
    rotate["offset"] = 90;  // NFmiWritePSConcatRotating: 270 - direction counter-clockwise
    // calm: NotRotatingRange [min, max] of the cell value draws the symbol unrotated
    Json::Value calm = theCell.parts[0].json;
    calm.removeMember("missing_symbol");
    Json::Value rotated = theCell.parts[0].json;
    Json::Value rotSymbols(Json::arrayValue);
    Json::Value skip(Json::objectValue);
    skip["lolimit"] = rot.itsNotRotatingMinValue;
    skip["hilimit"] = rot.itsNotRotatingMaxValue + kDaliRangeEpsilon;
    rotSymbols.append(skip);
    for (const auto& e : rotated["symbols"])
      rotSymbols.append(e);
    rotated["symbols"] = rotSymbols;
    rotated["rotate"] = rotate;
    Json::Value calmSymbols(Json::arrayValue);
    Json::Value below(Json::objectValue);
    below["hilimit"] = rot.itsNotRotatingMinValue;
    calmSymbols.append(below);
    Json::Value above(Json::objectValue);
    above["lolimit"] = rot.itsNotRotatingMaxValue + kDaliRangeEpsilon;
    calmSymbols.append(above);
    for (const auto& e : calm["symbols"])
      calmSymbols.append(e);
    calm["symbols"] = calmSymbols;
    theCell.parts[0].json = rotated;
    TableCell::Part calmPart;
    calmPart.json = calm;
    theCell.parts.push_back(calmPart);
    theCell.handled.insert({"dRotating", "dWindDirection", "dSecondPar", "dNotRotInterval"});
  }

  if (r.fUseDayNightSymbols && theCell.kind != "multisymbol")
    theCell.notes.push_back("IncludeNightSymbols needs a MultiMapping symbol cell");

  for (const auto& m : missingFiles)
    theCell.notes.push_back("symbol `" + DaliJson::Latin1ToUtf8(set + "/" + m) +
                            ".ai` not found (qdpress draws nothing)");
  theCell.handled.insert({"dSymbol", "dSymbolDirectory", "dRelSize"});
  (void)theBlock;
  return true;
}

// ----------------------------------------------------------------------
/*!
 * MultiMapping -> multisymbol rules: a shared rules file per .inc (and
 * symbol set) when the rows come from one, otherwise inline rules
 */
// ----------------------------------------------------------------------

Json::Value NFmiDaliWriter::MultiSymbolRules(Block& /* theBlock */,
                                             NFmiParamRect* theRect,
                                             const std::string& theSet,
                                             std::size_t /* theStart */,
                                             std::size_t /* theEnd */,
                                             TableCell& theCell)
{
  auto& r = *theRect;
  auto& mapping = *r.itsMultiMapping;
  const int params = mapping.itsNumOfParams;
  const auto& variables = Variables();

  Json::Value parameters(Json::arrayValue);
  for (int i = 0; i < params; i++)
    parameters.append(ParamName(r.itsMultiParams[i]));

  std::vector<ParsedRow> parsedRows;
  for (unsigned long j = 0; j < mapping.GetSize(); j++)
  {
    ParsedRow row;
    for (int i = 0; i < params; i++)
    {
      row.lo.push_back(mapping.itsMappingIntervals[j].mappingInterval[i].lowBorder);
      row.hi.push_back(mapping.itsMappingIntervals[j].mappingInterval[i].highBorder);
    }
    row.symbol = Str(mapping.itsMappingIntervals[j].symbol);
    parsedRows.push_back(row);
  }

  // Where the rows come from: an .inc of the include directory, or the product definition
  const std::string inc = NFmiSettings::Optional<std::string>("press::incpath", "");
  std::vector<std::string> rows;
  std::string sourceName;
  bool fromDefinition = false;
  for (const auto& source : MultiSources(inc))
  {
    for (std::size_t first = 0; first + mapping.GetSize() <= source.rows.size(); first++)
      if (SameRows(source.rows, first, parsedRows, params, variables))
      {
        rows.assign(source.rows.begin() + static_cast<long>(first),
                    source.rows.begin() + static_cast<long>(first + mapping.GetSize()));
        sourceName = source.name;
        if (mapping.GetSize() != source.rows.size())
          sourceName += "_" + std::to_string(first + 1);
        break;
      }
    if (!rows.empty())
      break;
  }
  if (rows.empty())
  {
    const auto own = MultiMappingRows(itsDefinitionFile);
    for (std::size_t first = 0; first + mapping.GetSize() <= own.size(); first++)
      if (SameRows(own, first, parsedRows, params, variables))
      {
        rows.assign(own.begin() + static_cast<long>(first),
                    own.begin() + static_cast<long>(first + mapping.GetSize()));
        fromDefinition = true;
        break;
      }
  }

  std::set<std::string> usedVariables;
  std::vector<std::string> missingFiles;
  int never = 0;
  Json::Value rules(Json::arrayValue);
  for (unsigned long j = 0; j < mapping.GetSize(); j++)
  {
    DaliMultiRow row;
    if (!rows.empty())
      row = DaliParseMultiRow(rows[j], variables);
    else
    {
      const auto& parsed = mapping.itsMappingIntervals[j];
      for (int i = 0; i < params; i++)
      {
        DaliMultiBound b;
        if (parsed.mappingInterval[i].lowBorder != kFloatMissing)
          b.lo = FloatToken(parsed.mappingInterval[i].lowBorder);
        if (parsed.mappingInterval[i].highBorder != kFloatMissing)
          b.hi = FloatToken(parsed.mappingInterval[i].highBorder);
        row.bounds.push_back(b);
      }
      row.symbol = Str(parsed.symbol);
    }
    Json::Value when(Json::arrayValue);
    bool rowNever = false;
    for (int i = 0; i < params; i++)
    {
      DaliMultiBound b;
      if (i < static_cast<int>(row.bounds.size()))
        b = row.bounds[i];
      bool n = false;
      when.append(DaliMultiWhen(b, variables, n));
      rowNever = rowNever || n;
      for (const auto& t : {b.lo, b.hi})
        if (variables.count(t) > 0)
          usedVariables.insert(DaliVariableName(t));
    }
    if (rowNever)
      ++never;
    Json::Value rule(Json::objectValue);
    rule["when"] = when;
    if (row.symbol == "None")
      rule["symbol"] = Json::Value(Json::nullValue);
    else
    {
      bool found = false;
      rule["symbol"] = SymbolName(theSet, row.symbol, found);
      if (!found &&
          std::find(missingFiles.begin(), missingFiles.end(), row.symbol) == missingFiles.end())
        missingFiles.push_back(row.symbol);
    }
    rules.append(rule);
  }

  if (never > 0)
    theCell.notes.push_back(std::to_string(never) +
                            " MultiMapping rows use bounds >= 31690 (values qdpress completes "
                            "at run time): converted as never matching ([1, 0])");
  if (!usedVariables.empty())
  {
    std::string list;
    for (const auto& v : usedVariables)
      list += (list.empty() ? "" : ", ") + v;
    theCell.notes.push_back("MultiMapping uses the settings variables " + list +
                            " (settings.json variables, from season_status.txt)");
  }
  if (!missingFiles.empty())
  {
    std::string list;
    for (const auto& m : missingFiles)
      list += (list.empty() ? "" : ", ") + DaliJson::Latin1ToUtf8(m);
    theCell.notes.push_back("MultiMapping symbols not found in `" + DaliJson::Latin1ToUtf8(theSet) +
                            "`: " + list);
  }

  Json::Value result(Json::objectValue);
  result["parameters"] = parameters;
  if (!sourceName.empty())
  {
    const std::string table = "converted/" + Slug(sourceName) + "/" + Slug(theSet);
    Json::Value file(Json::objectValue);
    file["parameters"] = parameters;
    file["rules"] = rules;
    itsMappingFiles[table] = file;
    result["table"] = table;
    theCell.notes.push_back("MultiMapping rows from `" + DaliJson::Latin1ToUtf8(sourceName) +
                            "`: shared rules file mappings/" + table + ".json");
  }
  else
  {
    result["rules"] = rules;
    if (!fromDefinition)
      theCell.notes.push_back(
          "MultiMapping rows not found in the include files or the definition (#if blocks?): "
          "inline rules with the parsed numbers");
  }
  return result;
}

// ----------------------------------------------------------------------
/*!
 * The geometry of a cell relative to the station point: the group rectangle centred on the
 * station point (NFmiSymbolGroup::WritePS), the text anchor and baseline
 * (NFmiTextParamRect::WriteCode) or the symbol transform (NFmiWritePSConcat)
 */
// ----------------------------------------------------------------------

void NFmiDaliWriter::PlaceCell(Block& theBlock,
                               NFmiPressParam* theParam,
                               NFmiParamRect* theRect,
                               std::size_t theStart,
                               std::size_t theEnd,
                               TableCell& theCell)
{
  auto& cell = theCell;
  NFmiParamRect* rect = theRect;
  const NFmiPoint scaling = itsProduct.itsScale.GetScaling();
  const double gw = theParam->itsSymbols.itsRectSize.X() * scaling.X();
  const double gh = theParam->itsSymbols.itsRectSize.Y() * scaling.Y();
  // the group rectangle of a station at the PostScript origin
  const NFmiRect groupRect(-gw / 2, gh / 2, gw / 2, -gh / 2);
  const NFmiRect r = groupRect.ToAbs(NFmiRect(rect->TopLeft(), rect->BottomRight()));
  if (auto* text = dynamic_cast<NFmiTextParamRect*>(rect))
  {
    // NFmiTextParamRect::WriteCode
    const double size = r.Height();
    double x = r.Left() + r.Width() / 2;
    const int alignment = text->GetTextAlignment();
    if (!rect->fNewScaling && alignment == kRight)
      x = r.Right();
    else if (!rect->fNewScaling && alignment == kLeft)
      x = r.Left();
    const double y = r.Top() + 0.147 * size;
    const std::string cls = CellClass(
        theBlock, Str(text->GetFont()), text->GetColor(), size, alignment, text->itsRelCharWidth);
    if (text->itsRelCharWidth != 0)
      cell.handled.insert("dRelCharWidth");
    for (auto& part : cell.parts)
    {
      part.dx = x;
      part.dy = -y;
      if (cell.kind != "time" && cell.kind != "suntime")
        part.json["class"] = cls;
    }
    if (cell.kind == "time" || cell.kind == "suntime")
      cell.timeClass = cls;
  }
  else if (auto* symbol = dynamic_cast<NFmiSymbolParamRect*>(rect))
  {
    // NFmiSymbolParamRect::WritePS: definition box -> cell rectangle
    const NFmiRectScale scale(symbol->itsDefToProductScale.GetStartScales(), r);
    const double xs = scale.GetXScaling();
    const double ys = scale.GetYScaling();
    if (cell.kind != "image" && std::fabs(xs - ys) > 1e-6 * std::max(1.0, std::fabs(xs)))
      cell.notes.push_back("the symbol is scaled " + DaliJson::FormatNumber(xs) + " x " +
                           DaliJson::FormatNumber(ys) +
                           " (SizeFactor with two values): Dali scales uniformly by the width");
    const NFmiPoint origin = scale.Scale(NFmiPoint(0, 0));
    const NFmiPoint centre = scale.GetEndCenter();
    if (cell.kind == "image")
    {
      // the artwork box through the same scale
      const std::string set = Str(symbol->itsSymbolSetName);
      bool found = false;
      const std::string file = NFmiSettings::Optional<std::string>("press::path", "") +
                               "/symbols/" + set + "/" + cell.symbol + ".ai";
      double box[4] = {0, 0, 40, 40};
      {
        std::ifstream in(file, std::ios::in | std::ios::binary);
        std::string line;
        while (in && std::getline(in, line))
          if (line.rfind("%%BoundingBox:", 0) == 0)
          {
            std::istringstream s(line.substr(14));
            if (s >> box[0] >> box[1] >> box[2] >> box[3])
            {
              found = true;
              break;
            }
          }
      }
      const NFmiPoint c1 = scale.Scale(NFmiPoint(box[0], box[1]));
      const NFmiPoint c2 = scale.Scale(NFmiPoint(box[2], box[3]));
      const std::string name =
          DaliJson::Latin1ToUtf8("converted/images/" + set + "/" + cell.symbol);
      std::ostringstream line;
      line << "ai\t" << name << "\t" << DaliJson::Latin1ToUtf8(file) << "\t";
      if (found)
        line << box[0] << " " << box[1] << " " << box[2] << " " << box[3];
      else
        cell.notes.push_back("symbol `" + DaliJson::Latin1ToUtf8(file) +
                             "` not found (qdpress draws nothing)");
      itsAssets.insert(line.str());
      // qdpress draws nothing without the file: no image layer (EmitImageCell)
      cell.symbol = (found ? name : std::string());
      cell.x = std::min(c1.X(), c2.X());
      cell.y = -std::max(c1.Y(), c2.Y());
      cell.width = std::fabs(c2.X() - c1.X());
      cell.height = std::fabs(c2.Y() - c1.Y());
    }
    else
    {
      const bool rotating = (dynamic_cast<NFmiRotatingParamRect*>(rect) != nullptr);
      for (auto& part : cell.parts)
      {
        part.dx = (rotating ? centre.X() : origin.X());
        part.dy = -(rotating ? centre.Y() : origin.Y());
        part.json["scale"] = DaliJson::Round(xs, 6);
      }
      if (cell.kind == "multisymbol")
      {
        Json::Value rules =
            MultiSymbolRules(theBlock, rect, Str(symbol->itsSymbolSetName), theStart, theEnd, cell);
        for (auto& part : cell.parts)
        {
          part.json["parameters"] = rules["parameters"];
          PeriodValueAggregates(part.json);
          if (rules.isMember("table"))
            part.json["table"] = rules["table"];
          else
            part.json["rules"] = rules["rules"];
          if (symbol->itsMissingString != nullptr)
          {
            bool found = false;
            part.json["missing_symbol"] =
                SymbolName(Str(symbol->itsSymbolSetName), Str(*symbol->itsMissingString), found);
            cell.handled.insert("dMissingValueString");
          }
          if (symbol->fUseDayNightSymbols)
          {
            part.json["night"] = Json::Value(Json::objectValue);
            cell.handled.insert("dIncludeNightSymbols");
          }
        }
        cell.handled.insert({"dMultiMapping", "dMultiParams"});
      }
    }
  }
}

// ----------------------------------------------------------------------
/*!
 * A segment -> table layers
 */
// ----------------------------------------------------------------------

void NFmiDaliWriter::ConvertTables(Block& theBlock,
                                   NFmiPressParam* theParam,
                                   const std::vector<SubRange>& theSubs)
{
  auto& param = *theParam;
  auto& group = param.itsSymbols;
  const auto rects = static_cast<std::size_t>(group.GetSize());
  auto stationTexts = [&param]()
  {
    std::vector<NFmiPressStationText*> texts;
    NFmiVoidPtrIterator iter(param.itsStationDepObjects);
    iter.Reset();
    void* item = iter.Next();
    while (item != nullptr)
    {
      texts.push_back(static_cast<NFmiPressStationText*>(item));
      item = iter.Next();
    }
    return texts;
  }();

  // Keyword ranges of the segment's own keywords and of the members
  std::vector<SubRange> members;
  const SubRange* groupRange = nullptr;
  std::vector<const SubRange*> stationTextRanges;
  for (const auto& sub : theSubs)
  {
    if (sub.kind == "member")
      members.push_back(sub);
    else if (sub.kind == "group")
      groupRange = &sub;
    else if (sub.kind == "stationtext")
      stationTextRanges.push_back(&sub);
  }
  // The const texts (#Text in #Parameters) are not param rects
  std::vector<SubRange> rectRanges;
  for (const auto& m : members)
    if (m.member != "dConstText")
      rectRanges.push_back(m);
  const bool rangesOk = (rectRanges.size() == rects);
  if (!rangesOk && rects > 0)
    theBlock.notes.push_back("Found " + std::to_string(rectRanges.size()) +
                             " #Parameters members for " + std::to_string(rects) +
                             " parsed cells: their keywords are not marked handled");

  // The segment's own keywords: everything outside the sub objects
  std::vector<std::pair<std::size_t, std::size_t>> own;
  {
    std::size_t pos = theBlock.start;
    std::vector<std::pair<std::size_t, std::size_t>> subs;
    for (const auto& sub : theSubs)
      if (sub.kind != "member")
        subs.emplace_back(sub.start, sub.end);
    std::sort(subs.begin(), subs.end());
    for (const auto& s : subs)
    {
      if (s.first > pos)
        own.emplace_back(pos, s.first);
      pos = std::max(pos, s.second);
    }
    if (theBlock.end > pos)
      own.emplace_back(pos, theBlock.end);
  }
  auto blockHas = [this, &own](const std::set<std::string>& theNames)
  {
    for (const auto& range : own)
      for (const auto& tok : itsTokens)
      {
        if (tok.offset < range.first || tok.offset >= range.second)
          continue;
        const auto* values = itsAliases.Find(tok.token);
        if (values == nullptr)
          continue;
        for (const auto& v : *values)
          if (v.rfind("NFmiPressParam::", 0) == 0 && theNames.count(v.substr(16)) > 0)
            return true;
      }
    return false;
  };

  std::set<std::string> segmentNames = {"dPressParam",
                                        "dSegmentDataFile",
                                        "dStation",
                                        "dStationNameReplace",
                                        "dStationTable",
                                        "dTimeTableRelative",
                                        "dTimeTable",
                                        "dStationsLocalTime",
                                        "dRelDay",
                                        "dHour",
                                        "dHourStep",
                                        "dLogText",
                                        "dLogTextAdd",
                                        "dStationDefArea",
                                        "dStationPlotArea",
                                        "dStationRelocation",
                                        "dEnd"};
  auto markSegment = [&]()
  {
    const auto* names = HandledSet(segmentNames);
    for (const auto& range : own)
      MarkHandled(range.first, range.second, names);
  };

  // Segments without cells or station names: a container of time dependent objects
  if (rects == 0 && stationTexts.empty())
  {
    segmentNames.insert("dDataNotNeeded");
    markSegment();
    return;
  }

  // Map placed segments are pointgrids, area operations extremes
  const std::set<std::string> mapNames = {"dStationPlaceOnMap",
                                          "dStationNameOnMap",
                                          "dStationLonLatOnMap",
                                          "dStationPlaceMatrixOnMap",
                                          "dStationsFromData",
                                          "dStationsFromDataCropping",
                                          "dSegmentMapArea",
                                          "dCoordinatesFromMainMap"};
  bool pointgrid = blockHas(mapNames);
  bool area = param.fIsAreaOperation;
  for (std::size_t i = 0; i < rects; i++)
    if (group.itsParamRects[i]->itsAreaModifier != kNoneModifier ||
        dynamic_cast<NFmiExtremePlaceParamRect*>(group.itsParamRects[i]) != nullptr)
      area = true;
  if (area)
  {
    ConvertExtremes(theBlock, theParam, rectRanges, rangesOk);
    segmentNames.insert({"dAreaOperation", "dDataNotNeeded"});
    markSegment();
    if (groupRange != nullptr)
    {
      std::size_t end = groupRange->end;
      for (const auto& m : members)
        end = std::min(end, m.start);
      MarkHandled(groupRange->start, end, HandledSet({"dSymbolGroup", "dGroupSize"}));
    }
    return;
  }
  if (param.fIsLevelLoop)
  {
    theBlock.notes.push_back(
        "Level table (LevelTable/Level): Dali tables read surface data "
        "only; not converted");
    return;
  }
  if (param.itsDataIter == nullptr)
  {
    theBlock.notes.push_back("The segment has no data: cells not converted");
    return;
  }
  if (param.itsPrimaryDataName.IsValue())
    theBlock.notes.push_back(
        "PrimaryData (a preferred data with fallback) is not supported: the "
        "segment Data is used");

  // ---- stations (NFmiPressParam::WritePS station loop)
  using Station = SegmentStation;
  std::vector<Station> stations;
  std::vector<std::string> dropped;
  bool alternatingSize = false;
  {
    auto* data = param.itsDataIter;
    param.itsStations.Reset();
    std::size_t index = 0;
    while (param.itsStations.Next())
    {
      ++index;
      NFmiStationPoint sp(*static_cast<const NFmiStationPoint*>(param.itsStations.Location()));
      const std::string defName = Str(sp.GetName());
      if (sp.IsBackup())
      {
        dropped.push_back(DaliJson::Latin1ToUtf8(defName) + " (backup station)");
        continue;
      }
      if (sp.GetAlternatingSizeFactor() > 0)
        alternatingSize = true;
      NFmiPoint lonLat = sp.GetLocation();
      bool ok = true;
      if (lonLat.X() == kFloatMissing)
      {
        if (data->IsGrid())
          ok = param.SetLonLat(sp);
        else if (data->Location(NFmiStation(*sp.Station()).GetName()) ||
                 data->Location(NFmiStation(*sp.Station()).GetIdent()))
        {
          sp.SetLongitude(data->Location()->GetLongitude());
          sp.SetLatitude(data->Location()->GetLatitude());
        }
      }
      ok = ok && (param.FindQDStationName(sp) || param.fStationNotNeeded);
      if (!ok)
      {
        if (defName != "Tyhj\344" && defName != "None")
          dropped.push_back(DaliJson::Latin1ToUtf8(defName) + " (not in the data)");
        continue;
      }
      // A station whose coordinates could not be resolved (point data without the station)
      // has qdpress's missing value as its position: drop it like a station not in the data
      if (sp.GetLongitude() == kFloatMissing || sp.GetLatitude() == kFloatMissing ||
          std::abs(sp.GetLongitude()) > 360 || std::abs(sp.GetLatitude()) > 90)
      {
        if (defName != "Tyhj\344" && defName != "None")
          dropped.push_back(DaliJson::Latin1ToUtf8(defName) + " (no coordinates)");
        continue;
      }
      Station s;
      s.index = index;
      s.ident = sp.GetIdent();
      s.defName = defName;
      s.X = itsPage.X(sp.Point().X());
      s.Y = itsPage.Y(sp.Point().Y());
      s.lon = sp.GetLongitude();
      s.lat = sp.GetLatitude();
      std::string name = defName;
      if (!data->IsGrid() && data->Location() != nullptr)
        name = Str(data->Location()->GetName());
      // renaming (NFmiPressStationText::StationName)
      if (param.itsNewNames != nullptr)
      {
        NFmiVoidPtrIterator iter(param.itsNewNames);
        iter.Reset();
        auto* renaming = static_cast<NFmiRenaming*>(iter.Next());
        while (renaming != nullptr)
        {
          if (Str(renaming->originalName) == name)
          {
            name = Str(renaming->newName);
            break;
          }
          renaming = static_cast<NFmiRenaming*>(iter.Next());
        }
      }
      s.name = DaliPostScriptText(name);
      stations.push_back(s);
    }
  }
  if (!dropped.empty())
  {
    std::string list;
    for (const auto& d : dropped)
      list += (list.empty() ? "" : ", ") + d;
    theBlock.notes.push_back("Stations not drawn by qdpress and left out of the tables: " + list);
  }
  if (alternatingSize)
    theBlock.notes.push_back("AlternatingSizeFactor is not supported");
  if (stations.empty())
  {
    theBlock.notes.push_back("No station of the segment is in the data: no table");
    return;
  }

  // ---- time steps (NFmiPressParam::WritePS time loop)
  using Step = SegmentStep;
  std::vector<Step> steps;
  {
    NFmiPoint movement(0, 0);
    NFmiMetTime time = param.itsFirstPlotTime;
    const int n = std::max<int>(1, static_cast<int>(param.itsNumberOfSteps));
    for (int s = 1; s <= n; s++)
    {
      const int ind = std::min<int>(s, kMaxNumOfTableElements - 1);
      Step step;
      step.index = s;
      step.dX = movement.X();
      step.dY = -movement.Y();
      step.time = time;
      steps.push_back(step);
      movement += param.itsSteps[ind];
      time.ChangeByHours(param.fIsPureRegTimeLoop ? param.itsHourStep : param.itsTimeSteps[ind]);
    }
  }

  // ---- the table geometry
  // time axis
  enum class Axis
  {
    None,
    Vertical,
    Horizontal
  };
  Axis timeAxis = Axis::None;
  bool diagonal = false;
  if (steps.size() > 1)
  {
    bool vertical = true;
    bool horizontal = true;
    for (const auto& s : steps)
    {
      if (std::fabs(s.dX) > kTolerance)
        vertical = false;
      if (std::fabs(s.dY) > kTolerance)
        horizontal = false;
    }
    if (vertical && !horizontal)
      timeAxis = Axis::Vertical;
    else if (horizontal && !vertical)
      timeAxis = Axis::Horizontal;
    else if (!vertical && !horizontal)
      diagonal = true;
  }

  // station runs along the other axis
  std::vector<std::vector<Station>> runs;
  bool locationsAreColumns = false;
  {
    auto byKey = [&](bool horizontalRuns)
    {
      // horizontal runs: same Y, ordered by X
      std::vector<std::vector<Station>> result;
      std::vector<Station> rest = stations;
      while (!rest.empty())
      {
        const double key = horizontalRuns ? rest.front().Y : rest.front().X;
        std::vector<Station> same;
        std::vector<Station> other;
        for (const auto& s : rest)
          if (std::fabs((horizontalRuns ? s.Y : s.X) - key) <= kTolerance)
            same.push_back(s);
          else
            other.push_back(s);
        std::function<double(const Station&)> pos = [horizontalRuns](const Station& s)
        { return horizontalRuns ? s.X : s.Y; };
        for (auto& run : Progressions<Station>(same, pos))
          result.push_back(run);
        rest = other;
      }
      return result;
    };
    if (timeAxis == Axis::Vertical)
    {
      runs = byKey(true);
      locationsAreColumns = true;
    }
    else if (timeAxis == Axis::Horizontal)
      runs = byKey(false);
    else
    {
      auto rows = byKey(false);
      auto cols = byKey(true);
      if (cols.size() < rows.size())
      {
        runs = cols;
        locationsAreColumns = true;
      }
      else
        runs = rows;
    }
  }

  // Stations placed one by one (most runs of one station) are a map, not a table
  if (!pointgrid && runs.size() > 1 && 2 * stations.size() < 3 * runs.size())
  {
    theBlock.notes.push_back("Stations placed one by one (" + std::to_string(stations.size()) +
                             " stations in " + std::to_string(runs.size()) +
                             " rows/columns): pointgrid");
    pointgrid = true;
  }

  // One table: the lines one after another, the spacing of the longest line; a station off the
  // regular position gets locations[].dx/dy
  std::sort(runs.begin(),
            runs.end(),
            [&](const std::vector<Station>& a, const std::vector<Station>& b)
            {
              const double ka = locationsAreColumns ? a.front().Y : a.front().X;
              const double kb = locationsAreColumns ? b.front().Y : b.front().X;
              if (std::fabs(ka - kb) > kTolerance)
                return ka < kb;
              return (locationsAreColumns ? a.front().X : a.front().Y) <
                     (locationsAreColumns ? b.front().X : b.front().Y);
            });
  double locationSpacing = 1;
  {
    std::size_t longest = 0;
    for (const auto& run : runs)
      if (run.size() > longest)
      {
        longest = run.size();
        std::vector<double> pos;
        for (const auto& st : run)
          pos.push_back(locationsAreColumns ? st.X : st.Y);
        locationSpacing = Spacing(pos);
      }
  }
  const std::size_t lineCount = runs.size();
  {
    std::vector<Station> all;
    for (const auto& run : runs)
      for (const auto& st : run)
        all.push_back(st);
    for (std::size_t i = 0; i < all.size(); i++)
    {
      const double bx = all.front().X + (locationsAreColumns ? i * locationSpacing : 0);
      const double by = all.front().Y + (locationsAreColumns ? 0 : i * locationSpacing);
      all[i].offX = DaliJson::Round(all[i].X - bx);
      all[i].offY = DaliJson::Round(all[i].Y - by);
    }
    runs = {all};
  }

  // ---- cells
  std::vector<TableCell> cells(rects);
  std::vector<bool> made(rects, false);
  std::vector<std::size_t> centreRects;  // Extremes letters on a map: centres layers
  for (std::size_t i = 0; i < rects; i++)
  {
    NFmiParamRect* rect = group.itsParamRects[i];
    auto& cell = cells[i];
    const std::string member = (rangesOk ? rectRanges[i].member : std::string());
    cell.kind = (member.empty() ? std::string("cell") : member.substr(1));
    std::transform(cell.kind.begin(), cell.kind.end(), cell.kind.begin(), ::tolower);
    cell.qid = theBlock.qid + "_cell_" + std::to_string(i + 1);
    // Extremes = K M in a #Letter of a map placed segment: the letters of the pressure centres
    // (NFmiPressParam::SetMaxMinPoints) become a centres layer; the cell gives the letters, the
    // class and the offset of the letter from the centre
    if (rect->IsMaxMinPlotting() && pointgrid &&
        dynamic_cast<NFmiLetterParamRect*>(rect) != nullptr)
    {
      cell.kind = "text";
      cell.relHour = rect->itsFirstPlotHours - param.itsFirstPlotHours;
      TableCell::Part part;
      part.json["type"] = "text";
      cell.parts.push_back(part);
      PlaceCell(theBlock,
                theParam,
                rect,
                (rangesOk ? rectRanges[i].start : 0),
                (rangesOk ? rectRanges[i].end : 0),
                cell);
      cell.handled.insert({"dLetter",
                           "dParam",
                           "dExtremePlotting",
                           "dParamSize",
                           "dFont",
                           "dAlignment",
                           "dColor",
                           "dRGBColor",
                           "dPlaceMove",
                           "dRelPlace",
                           "dHour"});
      centreRects.push_back(i);
      continue;
    }
    made[i] = MakeCell(theBlock, theParam, rect, cell);
    if (!made[i])
    {
      for (const auto& note : cell.notes)
        theBlock.notes.push_back(cell.qid + " (" + cell.kind + "): " + note);
      continue;
    }

    PlaceCell(theBlock,
              theParam,
              rect,
              (rangesOk ? rectRanges[i].start : 0),
              (rangesOk ? rectRanges[i].end : 0),
              cell);
    for (const auto& note : cell.notes)
      theBlock.notes.push_back(cell.qid + " (" + cell.kind + "): " + note);
  }

  // ---- station names (#StationName): offset of the text from the station point
  std::vector<NameText> names;
  for (auto* text : stationTexts)
  {
    // NFmiPressParam::WritePS: Place(UnScale(station) + move), Set(itsScale), as AddText
    const NFmiPoint m = text->GetMovePlace();
    const NFmiPoint p0 = param.itsScale.Scale(NFmiPoint(0, 0));
    const NFmiPoint p1 = param.itsScale.Scale(m);
    const NFmiPoint sc = param.itsScale.GetScaling();
    const double w = text->itsRectSize.X() * sc.X();
    const double h = text->itsRectSize.Y() * sc.Y();
    const NFmiPoint d = p1 - p0;  // the move scaled
    const NFmiRect abs(d.X() - w / 2, d.Y() + h / 2, d.X() + w / 2, d.Y() - h / 2);
    const NFmiRect rect = abs.ToAbs(text->itsRelArea);
    const double size = rect.Height();
    NameText name;
    name.dx = rect.Left() + rect.Width() / 2;
    name.dy = -(rect.Top() + size / 2) + DaliTextBaseline(size);
    name.cls = CellClass(
        theBlock, Str(text->GetFont()), text->GetColor(), size, text->GetTextAlignment(), 0);
    if (text->fStationNumberMode)
      theBlock.notes.push_back("#StationNumber is converted as the station name");
    if (text->fAddLocalTime)
      theBlock.notes.push_back("#StationName AddLocalTime is not supported");
    // NFmiPressText::Construct: the sub texts follow the name; a #SubTimeText shows the segment
    // time ("Kokkola 21.11. klo 14"), which a name cell does as the time of its cell
    for (auto* sub = text->itsSubText; sub != nullptr; sub = sub->itsSubText)
    {
      auto* timeText = dynamic_cast<NFmiPressTimeText*>(sub);
      if (timeText == nullptr || !name.suffix.isNull())
      {
        theBlock.notes.push_back("A sub text of #StationName is not converted");
        continue;
      }
      std::string language = itsLanguage;
      switch (sub->itsLanguage)
      {
        case kFinnish:
          language = "fi";
          break;
        case kSwedish:
          language = "sv";
          break;
        case kEnglish:
          language = "en";
          break;
        default:
          break;
      }
      const DaliCase textCase =
          sub->fUpperCase ? DaliCase::Upper : (sub->fLowerCase ? DaliCase::Lower : DaliCase::None);
      std::string code;
      DaliTimeFormat format;
      if (timeText->itsStringNameTimeFormat.IsValue())
      {
        code = Str(timeText->itsStringNameTimeFormat);
        format = DaliTranslateTimeCode(code, language, textCase);
      }
      else
      {
        code = "mask " + std::to_string(timeText->itsFormat);
        format = DaliTranslateTimeMask(timeText->itsFormat, language, textCase);
      }
      for (const auto& gap : format.gaps)
        theBlock.notes.push_back("#StationName time format `" + DaliJson::Latin1ToUtf8(code) +
                                 "`: " + gap);
      // '_' is a space (NFmiPressText::WriteString after the formatting)
      name.suffix = Json::Value(Json::objectValue);
      name.suffix["format"] = format.format;
      if (timeText->fWriteAsUtc)
        name.suffix["tz"] = "UTC";
      // the Hour of the sub time text against the segment time (the first step)
      const long shift = timeText->itsFirstPlotTime.DifferenceInHours(param.itsFirstPlotTime);
      if (shift != 0)
        name.suffix["hours"] = static_cast<Json::Int>(shift);
      if (language != itsLanguage)
        name.suffix["language"] = language;
    }
    names.push_back(name);
  }
  if (param.itsDayChangeText != nullptr)
    theBlock.notes.push_back("DayChangeText is not supported");

  // ---- #Text inside #Parameters: a constant text at every station and time (NFmiSymbolGroup::
  // WritePS: the text is drawn at the station point, not scaled again)
  std::vector<Json::Value> constants;
  {
    NFmiVoidPtrIterator iter(param.itsSymbols.itsPressScalingObjects);
    iter.Reset();
    for (void* item = iter.Next(); item != nullptr; item = iter.Next())
    {
      auto* text = dynamic_cast<NFmiPressText*>(static_cast<NFmiPressScaling*>(item));
      if (text == nullptr || text->itsText == nullptr || dynamic_cast<NFmiPressTimeText*>(text))
      {
        theBlock.notes.push_back("An object other than a #Text inside #Parameters is not converted");
        continue;
      }
      if (text->itsSubText != nullptr || text->itsAddInFront.IsValue() ||
          text->itsAddAfter.IsValue())
        theBlock.notes.push_back("Sub texts and AddText of a #Text inside #Parameters are not converted");
      const NFmiPoint sc = param.itsScale.GetScaling();
      const double w = text->itsRectSize.X() * sc.X();
      const double h = text->itsRectSize.Y() * sc.Y();
      const NFmiRect abs(-w / 2, h / 2, w / 2, -h / 2);
      const NFmiRect rect = abs.ToAbs(text->itsRelArea);
      const double size = rect.Height();
      Json::Value json(Json::objectValue);
      json["type"] = "constant";
      json["class"] = CellClass(
          theBlock, Str(text->GetFont()), text->GetColor(), size, text->GetTextAlignment(), 0);
      json["dx"] = DaliJson::Number(rect.Left() + rect.Width() / 2);
      json["dy"] = DaliJson::Number(-(rect.Top() + size / 2) + DaliTextBaseline(size));
      json["text"] = DaliPostScriptText(
          Str(*text->itsText), text->fUpperCase ? 1 : (text->fLowerCase ? -1 : 0));
      constants.push_back(json);
    }
  }

  // time groups: positions along the time axis an arithmetic progression (times.hours gives
  // every column its own hour)
  auto timeGroups = [&](int theRelHour)
  {
    struct Item
    {
      Step step;
      int day = 0;
      int hour = 0;
    };
    std::vector<Item> items;
    for (const auto& s : steps)
    {
      Item item;
      item.step = s;
      NFmiMetTime t = s.time;
      // the winter time UTC hour of the #ifWinterTime Hour idiom as local time
      t.ChangeByHours(theRelHour + (theBlock.localHour ? 2 : 0));
      DayAndHour(t, item.day, item.hour);
      items.push_back(item);
    }
    std::vector<std::vector<Item>> result;
    if (diagonal || timeAxis == Axis::None)
    {
      for (const auto& item : items)
        result.push_back({item});
    }
    else
    {
      std::function<double(const Item&)> pos = [&](const Item& i)
      { return timeAxis == Axis::Vertical ? i.step.dY : i.step.dX; };
      // equal positions (an hour step of 0 with offsets 0) cannot share a table
      for (auto& run : Progressions<Item>(items, pos))
        result.push_back(run);
    }
    std::sort(result.begin(),
              result.end(),
              [](const std::vector<Item>& a, const std::vector<Item>& b)
              { return a.front().step.index < b.front().step.index; });
    return result;
  };

  // the relative hours of the cells: 0 (the segment hour) first
  std::set<int> relHours = {0};
  for (std::size_t i = 0; i < rects; i++)
    if (made[i] && cells[i].kind != "image")
      relHours.insert(cells[i].relHour);

  std::string producer = itsDataDirs.empty() ? "" : itsProducers.Producer(itsDataDirs.front());
  if (param.itsDataName.IsValue())
    producer = itsProducers.Producer(Str(param.itsDataName));

  const double gx = DaliJson::Round(theBlock.x);
  const double gy = DaliJson::Round(theBlock.y);
  int tableCount = 0;
  int imageCount = 0;
  int sunCount = 0;
  std::size_t namesDrawn = 0;
  bool timeHeaderNoteGiven = false;

  if (!pointgrid)
    for (std::size_t i = 0; i < rects; i++)
      if (made[i] && cells[i].verticalLongitude != kFloatMissing)
        theBlock.notes.push_back(cells[i].qid +
                                 " (rotatingsymbol): VerticalLongitude (map north correction) "
                                 "is not supported in a table");

  if (!pointgrid)
    for (const auto& cell : cells)
      if (!cell.isolineLabel.isNull())
        theBlock.notes.push_back(
            "EquidistanceMarking/EquidistanceAndAdjusting is only converted for map placed "
            "stations (pointgrid)");

  if (!pointgrid && param.IsDistanceCheck())
    theBlock.notes.push_back("DistanceCheck is only converted for map placed stations (pointgrid)");

  if (pointgrid)
  {
    if (!centreRects.empty())
    {
      EmitCentres(theBlock, theParam, steps, cells, centreRects, producer);
      segmentNames.insert("dDistanceCheck");
      if (param.IsDistanceCheck())
        theBlock.notes.push_back(
            "DistanceCheck of the Extremes (qdpress merges extrema closer than it) is replaced by "
            "the persistence analysis of the centres layer");
    }
    // Only the extremes (the grid points as stations draw nothing else): no pointgrids. Other
    // segments always go through EmitPointgrids (its notes, e.g. DistanceCheck not converted).
    const bool others = std::find(made.begin(), made.end(), true) != made.end();
    if (centreRects.empty() || others || !names.empty())
      EmitPointgrids(theBlock, theParam, stations, steps, cells, made, names, relHours, producer);
    namesDrawn = stations.size();
    segmentNames.insert(mapNames.begin(), mapNames.end());
    // a segment #Map (NFmiPressArea)
    segmentNames.insert({"dDataNotNeeded",
                         "dProjection",
                         "dLonLatCornerNames",
                         "dLonLatCorners",
                         "dXYCorners",
                         "dWorldXYCorners",
                         "dOrientation",
                         "dTrueLat"});
    relHours.clear();  // no tables
  }

  for (int relHour : relHours)
  {
    const auto groups = timeGroups(relHour);
    for (const auto& tg : groups)
    {
      for (const auto& run : runs)
      {
        // positions in the table
        std::vector<double> locPos;
        for (const auto& s : run)
          locPos.push_back(locationsAreColumns ? s.X : s.Y);
        std::vector<double> stepPos;
        for (const auto& item : tg)
          stepPos.push_back(locationsAreColumns ? item.step.dY : item.step.dX);
        const double locSpacing = locationSpacing;
        const double stepSpacing = Spacing(stepPos);
        const double ox = run.front().X + tg.front().step.dX;
        const double oy = run.front().Y + tg.front().step.dY;

        Json::Value cellsJson(Json::arrayValue);
        auto activeKeys = [&](Json::Value& theJson,
                              const std::vector<int>& theLocs,
                              const std::vector<int>& theSteps)
        {
          Json::Value locs(Json::arrayValue);
          Json::Value stps(Json::arrayValue);
          for (int l : theLocs)
            locs.append(l);
          for (int s : theSteps)
            stps.append(s);
          if (theLocs.size() < run.size())
            theJson[locationsAreColumns ? "active_columns" : "active_rows"] = locs;
          if (theSteps.size() < tg.size())
            theJson[locationsAreColumns ? "active_rows" : "active_columns"] = stps;
        };

        Json::Value rowHeader;
        Json::Value columnHeader;
        const bool hasFirstStep =
            (relHour == 0 &&
             std::any_of(
                 tg.begin(), tg.end(), [](const auto& item) { return item.step.index == 1; }));
        std::size_t firstStepPos = 0;
        for (std::size_t k = 0; k < tg.size(); k++)
          if (tg[k].step.index == 1)
            firstStepPos = k;

        for (std::size_t i = 0; i < rects; i++)
        {
          if (!made[i])
            continue;
          const auto& cell = cells[i];
          NFmiParamRect* rect = group.itsParamRects[i];
          if (cell.kind != "image" && cell.kind != "suntime" && cell.relHour != relHour)
            continue;
          if ((cell.kind == "image" || cell.kind == "suntime") && relHour != 0)
            continue;
          std::vector<int> locs;
          std::vector<int> stps;
          for (std::size_t l = 0; l < run.size(); l++)
            if (!cell.stationActivity || rect->ActiveStationIndex(static_cast<int>(run[l].index)))
              locs.push_back(static_cast<int>(l));
          for (std::size_t k = 0; k < tg.size(); k++)
            if (rect->ActiveTimeIndex(tg[k].step.index))
              stps.push_back(static_cast<int>(k));
          if (locs.empty() || stps.empty())
            continue;

          if (cell.kind == "image")
          {
            for (int l : locs)
              for (int k : stps)
                EmitImageCell(
                    theBlock, cell, run[l].X + tg[k].step.dX, run[l].Y + tg[k].step.dY, imageCount);
            continue;
          }
          if (cell.kind == "suntime")
          {
            for (int l : locs)
              for (int k : stps)
              {
                SegmentStep step = tg[k].step;
                EmitSunTime(theBlock, cell, run[l], step, sunCount);
              }
            continue;
          }

          if (cell.kind == "time" && !(locationsAreColumns ? rowHeader : columnHeader).isNull())
          {
            // a further time cell (the first one is the time header): a Dali time cell
            const auto& part = cell.parts.front();
            Json::Value json = TimeCell(theBlock, cell, run[locs.front()], part.dx, part.dy);
            activeKeys(json, locs, stps);
            cellsJson.append(json);
            continue;
          }
          if (cell.kind == "time")
          {
            // a time header in the location's row (column) offset
            Json::Value header(Json::objectValue);
            header["format"] = cell.timeFormat;
            header["class"] = cell.timeClass;
            const int l = locs.front();
            const auto& part = cell.parts.front();
            const auto& st = run[l];
            // NFmiTimeParamRect::WritePS: the time in the station's local time
            // (NFmiStationPoint::LocalTime), or Finnish time with FinnishTimezone
            auto* timeRect = dynamic_cast<NFmiTimeParamRect*>(rect);
            header["tz"] =
                (timeRect != nullptr && timeRect->fFinnishTimezone) ? "Europe/Helsinki" : "legacy";
            if (l != 0)
              header["tz_location"] = l;
            if (timeRect != nullptr && !timeRect->fFinnishTimezone)
            {
              long wmo = static_cast<long>(st.ident);
              if (wmo < 1000 && itsProduct.itsNameToLonLat != nullptr)
                wmo = itsProduct.itsNameToLonLat->FindWmo(NFmiString(st.defName));
              if (wmo > 1000)
                theBlock.notes.push_back(
                    cell.qid + " (time): qdpress takes the local time of " +
                    DaliJson::Latin1ToUtf8(st.defName) + " from its WMO number " +
                    std::to_string(wmo) +
                    "; the header uses the qdpress Finland box / longitude rule (approximation)");
            }
            if (locationsAreColumns)
            {
              header["dx"] = DaliJson::Number(l * locSpacing + st.offX + part.dx);
              header["dy"] = DaliJson::Number(st.offY + part.dy);
              rowHeader = header;
            }
            else
            {
              header["dx"] = DaliJson::Number(st.offX + part.dx);
              header["dy"] = DaliJson::Number(l * locSpacing + st.offY + part.dy);
              columnHeader = header;
            }
            if ((locs.size() > 1 || stps.size() < tg.size()) && !timeHeaderNoteGiven)
            {
              theBlock.notes.push_back(cell.qid +
                                       " (time): a time cell becomes the time header, drawn "
                                       "once per time for one location; other locations or "
                                       "inactive times are not reproduced");
              timeHeaderNoteGiven = true;
            }
            continue;
          }

          for (const auto& part : cell.parts)
          {
            Json::Value json = part.json;
            json["dx"] = DaliJson::Number(part.dx);
            json["dy"] = DaliJson::Number(part.dy);
            activeKeys(json, locs, stps);
            cellsJson.append(json);
          }
        }

        for (const auto& constant : constants)
          cellsJson.append(constant);

        // station names: in the table of the first time step
        if (hasFirstStep && !names.empty())
        {
          for (std::size_t n = 0; n < names.size(); n++)
          {
            const auto& name = names[n];
            const double along = static_cast<double>(firstStepPos) * stepSpacing;
            if (n == 0 && name.suffix.isNull())
            {
              Json::Value header(Json::objectValue);
              header["class"] = name.cls;
              header["dx"] = DaliJson::Number(name.dx + (locationsAreColumns ? 0 : along));
              header["dy"] = DaliJson::Number(name.dy + (locationsAreColumns ? along : 0));
              if (locationsAreColumns)
                columnHeader = header;
              else
                rowHeader = header;
            }
            else
            {
              // a name with the time of the cell is a name cell, also the first
              if (n == 0)
              {
                Json::Value header(Json::objectValue);
                header["draw"] = false;
                if (locationsAreColumns)
                  columnHeader = header;
                else
                  rowHeader = header;
              }
              Json::Value json(Json::objectValue);
              json["type"] = "name";
              json["class"] = name.cls;
              // the cell sits in the column of the first step (active_*): no offset of its own
              json["dx"] = DaliJson::Number(name.dx);
              json["dy"] = DaliJson::Number(name.dy);
              if (!name.suffix.isNull())
                json["time_suffix"] = name.suffix;
              Json::Value only(Json::arrayValue);
              only.append(static_cast<Json::Int>(firstStepPos));
              json[locationsAreColumns ? "active_rows" : "active_columns"] = only;
              cellsJson.append(json);
            }
          }
          namesDrawn += run.size();
        }

        if (cellsJson.empty() && rowHeader.isNull() && columnHeader.isNull())
          continue;

        // a header qdpress does not draw
        if (rowHeader.isNull() || columnHeader.isNull())
        {
          Json::Value off(Json::objectValue);
          off["draw"] = false;
          if (rowHeader.isNull())
            rowHeader = off;
          if (columnHeader.isNull())
            columnHeader = off;
        }

        Json::Value table(Json::objectValue);
        table["qid"] = theBlock.qid + "_table_" + std::to_string(++tableCount);
        table["layer_type"] = "table";
        table["producer"] = producer;
        table["x"] = DaliJson::Number(ox - gx);
        table["y"] = DaliJson::Number(oy - gy);
        Json::Value locations(Json::arrayValue);
        for (const auto& s : run)
        {
          Json::Value loc(Json::objectValue);
          loc["name"] = s.name;
          loc["longitude"] = DaliJson::Round(s.lon, 5);
          loc["latitude"] = DaliJson::Round(s.lat, 5);
          if (s.offX != 0)
            loc["dx"] = s.offX;
          if (s.offY != 0)
            loc["dy"] = s.offY;
          locations.append(loc);
        }
        table["locations"] = locations;
        Json::Value times(Json::objectValue);
        Json::Value days(Json::arrayValue);
        for (const auto& item : tg)
          days.append(item.day);
        times["days"] = days;
        bool oneHour = true;
        for (const auto& item : tg)
          oneHour = oneHour && item.hour == tg.front().hour;
        if (oneHour)
          times["hour"] = tg.front().hour;
        else
        {
          Json::Value hours(Json::arrayValue);
          for (const auto& item : tg)
            hours.append(item.hour);
          times["hours"] = hours;
        }
        times["localtime"] = (param.fStationsAreLocalTime ? "legacy"
                              : theBlock.localHour        ? "product"
                                                          : "utc");
        table["times"] = times;
        Json::Value geometry(Json::objectValue);
        geometry["row_height"] = DaliJson::Round(locationsAreColumns ? stepSpacing : locSpacing, 4);
        geometry["column_width"] =
            DaliJson::Round(locationsAreColumns ? locSpacing : stepSpacing, 4);
        geometry["transpose"] = locationsAreColumns;
        table["geometry"] = geometry;
        if (!rowHeader.isNull())
          table["row_header"] = rowHeader;
        if (!columnHeader.isNull())
          table["column_header"] = columnHeader;
        table["cells"] = cellsJson;
        theBlock.layers.append(table);
        ++itsLayerCount;
      }
    }
  }

  if (tableCount > 1)
  {
    std::string why;
    if (diagonal)
      why += "the time step moves diagonally (each time its own table)";
    else if (timeGroups(0).size() > 1)
      why += "irregular time steps (the column positions are not equally spaced)";
    if (relHours.size() > 1)
      why += std::string(why.empty() ? "" : "; ") + "cells with their own Hour (a table per hour)";
    theBlock.notes.push_back("The segment needs " + std::to_string(tableCount) +
                             " table layers instead of one: " + why);
  }
  {
    bool dataDependent = false;
    for (const auto& d : dropped)
      dataDependent = dataDependent || d.find("(not in the data)") != std::string::npos;
    for (std::size_t i = 0; i < rects; i++)
      for (const auto& note : cells[i].notes)
        dataDependent = dataDependent || note.find("is not in the data") != std::string::npos;
    if (dataDependent)
      theBlock.notes.push_back(
          "Stations or parameters absent from the data at conversion time are omitted from the "
          "table (qdpress draws nothing for them); convert again with complete data");
  }
  if (lineCount > 1 && !pointgrid)
    theBlock.notes.push_back("Stations on " + std::to_string(lineCount) +
                             " lines (blocks or gaps): one table with locations[].dx/dy");
  if (!names.empty() && namesDrawn < stations.size())
    theBlock.notes.push_back("Station names not placed (no table with the first time step)");

  // ---- handled keywords
  markSegment();
  if (rangesOk)
    for (std::size_t i = 0; i < rects; i++)
      if (made[i] || std::find(centreRects.begin(), centreRects.end(), i) != centreRects.end())
        MarkHandled(rectRanges[i].start, rectRanges[i].end, HandledSet(cells[i].handled));
  if (groupRange != nullptr)
  {
    const std::set<std::string> groupNames = {"dSymbolGroup", "dGroupSize"};
    // only the group's own keywords (before its first member)
    std::size_t end = groupRange->end;
    for (const auto& m : members)
      end = std::min(end, m.start);
    MarkHandled(groupRange->start, end, HandledSet(groupNames));
  }
  for (std::size_t n = 0; n < stationTextRanges.size() && n < names.size(); n++)
  {
    std::set<std::string> textNames = {"dStationTextObject",
                                       "dSymbolSize",
                                       "dDescTextSize",
                                       "dDescFont",
                                       "dDescTextAlignment",
                                       "dPsPlaceMove",
                                       "dColor",
                                       "dRGBColor"};
    if (!names[n].suffix.isNull())
      textNames.insert({"dSubTimeTextObject", "dTimeFormat", "dHour"});
    MarkHandled(stationTextRanges[n]->start, stationTextRanges[n]->end, HandledSet(textNames));
  }
}

// ======================================================================
