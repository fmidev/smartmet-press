// ======================================================================
/*!
 * \file
 * \brief NFmiDaliWriter: texts, time texts and images (qdpress -J)
 *
 * The geometry repeats what the classes compute at write time
 * (NFmiPressScaling::ScalePlotting, NFmiPressText::WriteString,
 * NFmiPsWriting::WriteEPSConcat, NFmiPressParam::DoTimeDependent) with the
 * parsed values, without writing anything.
 */
// ======================================================================

#include "NFmiDaliWriter.h"

#include "DaliJson.h"
#include "DaliText.h"
#include "DaliTimeFormat.h"
#include "NFmiPressComputerTimeText.h"
#include "NFmiPressDataTimeText.h"
#include "NFmiPressGivenTimeText.h"
#include "NFmiPressImage.h"
#include "NFmiPressNameDay.h"
#include "NFmiPressParam.h"
#include "NFmiPressProduct.h"
#include "NFmiPressSameSymbols.h"
#include "NFmiPressStationText.h"
#include "NFmiPressText.h"
#include "NFmiPressTimeText.h"
#include "NFmiPsSymbol.h"
#include "NFmiSettings.h"

#include <newbase/NFmiEnumConverter.h>
#include <newbase/NFmiFileSystem.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <regex>
#include <sstream>

namespace
{
// Enum names (without the class) of the keywords the conversion of each object kind handles
// #Map (NFmiPressArea) keywords
const std::set<std::string> kMapNames = {"dMapArea",
                                         "dSegmentMapArea",
                                         "dProjection",
                                         "dLonLatCornerNames",
                                         "dLonLatCorners",
                                         "dXYCorners",
                                         "dWorldXYCorners",
                                         "dOrientation",
                                         "dTrueLat",
                                         "dEnd"};

const std::set<std::string> kTextNames = {"dTextObject",
                                          "dColumnTextObject",
                                          "dTextString",
                                          "dSymbolPlace",
                                          "dPsPlaceMove",
                                          "dSymbolSize",
                                          "dDescTextSize",
                                          "dDescFont",
                                          "dDescTextAlignment",
                                          "dColor",
                                          "dRGBColor",
                                          "dUpperCase",
                                          "dLowerCase",
                                          "dAddInFront",
                                          "dAddAfter",
                                          "dParagraphBorders",
                                          "dParagraphMove",
                                          "dInParagraph",
                                          "dLeftMargin",
                                          "dRightMargin",
                                          "dTopMargin",
                                          "dLF",
                                          "dLFFactor",
                                          "dNotRightJustification",
                                          "dFile",
                                          "dTextDir",
                                          "dTextPath",
                                          "dTextLanguage",
                                          "dLanguage",
                                          "dSubTextObject",
                                          "dSubTimeTextObject",
                                          "dSubComputerTimeTextObject",
                                          "dCharSpace",
                                          "dRotate",
                                          "dPrintOnce",
                                          "dTimeTableActive"};

const std::set<std::string> kTimeTextNames = []
{
  std::set<std::string> names = kTextNames;
  names.insert({"dTimeTextObject",
                "dOrigTimeObject",
                "dComputerTimeTextObject",
                "dTimeTextFormat",
                "dRelDay",
                "dHour",
                "dTimeTextDays",
                "dTimeTextHours",
                "dWriteTimeAsUtc",
                "dUseOriginTime"});
  return names;
}();

const std::set<std::string> kImageNames = {"dSubImage",
                                           "dImageFile",
                                           "dImageDir",
                                           "dImagePath",
                                           "dImageDefSize",
                                           "dImagePlottingView",
                                           "dImagePlaceMove",
                                           "dImageSizeFactor",
                                           "dImagePlottingAndClipping",
                                           "dImageClippingRectangle",
                                           "dNewImage",
                                           "dNewImageName",
                                           "dNewImageRel",
                                           "dRotate",
                                           "dRotateFirst",
                                           "dSymbolPlace"};

// #FixedSymbolLocations (NFmiPressSameSymbols) with its #FixedSymbol
const std::set<std::string> kSameSymbolNames = {"dSymbolPlaces",
                                                "dPlace",
                                                "dPlaceSymbol",
                                                "dPlaceDefArea",
                                                "dPlacePlotArea",
                                                "dPlaceSubViews",
                                                "dPlaceStepSize",
                                                "dPlaceTable",
                                                "dImageObject",
                                                "dSymbolDir",
                                                "dConstantSymbol",
                                                "dPsRelSize",
                                                "dSymbolPlace",
                                                "dPsPlaceMove",
                                                "dSymbolSize",
                                                "dRelSymbolSize"};

const std::set<std::string> kSymbolNames = {"dImageObject",
                                            "dSymbolDir",
                                            "dConstantSymbol",
                                            "dPsRelSize",
                                            "dSymbolPlace",
                                            "dPsPlaceMove",
                                            "dSymbolSize",
                                            "dRelSymbolSize",
                                            "dTimeTableActive",
                                            "dPrintOnce"};

std::vector<void*> ListItems(NFmiVoidPtrList& theList)
{
  std::vector<void*> items;
  NFmiVoidPtrIterator iter(theList);
  iter.Reset();
  void* item = iter.Next();
  while (item != nullptr)
  {
    items.push_back(item);
    item = iter.Next();
  }
  return items;
}

std::string Str(const NFmiString& theString)
{
  return static_cast<std::string>(theString);
}

std::string Language(FmiLanguage theLanguage)
{
  switch (theLanguage)
  {
    case kFinnish:
      return "fi";
    case kSwedish:
      return "sv";
    case kEnglish:
      return "en";
    case kSpanish:
      return "es";
    case kGermany:
      return "de";
    case kFrench:
      return "fr";
    case kSaame:
      return "se";
    case kLatvian:
      return "lv";
    default:
      return "";
  }
}

std::string Px(double theValue)
{
  return DaliJson::FormatNumber(theValue) + "px";
}

// The shown text of a literal piece (DaliPostScriptText) with the qdpress case conversion
std::string PlainText(const std::string& theLatin1, DaliCase theCase)
{
  return DaliPostScriptText(theLatin1,
                            theCase == DaliCase::Upper ? 1 : (theCase == DaliCase::Lower ? -1 : 0));
}

// A literal piece inside a Dali time format
std::string FormatText(const std::string& theLatin1, DaliCase theCase)
{
  std::string out;
  for (char c : PlainText(theLatin1, theCase))
    out += (c == '%' ? std::string("%%") : std::string(1, c));
  return out;
}

// Does a Dali time format print a date (then two times must have the same day)
bool HasDate(const std::string& theFormat)
{
  for (std::size_t i = 0; i + 1 < theFormat.size(); i++)
  {
    if (theFormat[i] != '%')
      continue;
    std::size_t j = i + 1;
    while (j < theFormat.size() && std::string("-^~#").find(theFormat[j]) != std::string::npos)
      ++j;
    if (j < theFormat.size() && std::string("AaBbdmYy").find(theFormat[j]) != std::string::npos)
      return true;
    if (j < theFormat.size() && theFormat[j] == '%')
      i = j;
  }
  return false;
}

bool ReadBoundingBox(const std::string& theFile, double theBox[4])
{
  std::ifstream in(theFile, std::ios::in | std::ios::binary);
  if (!in)
    return false;
  std::string line;
  while (std::getline(in, line))
  {
    if (line.rfind("%%BoundingBox:", 0) == 0)
    {
      std::istringstream s(line.substr(14));
      if (s >> theBox[0] >> theBox[1] >> theBox[2] >> theBox[3])
        return true;  // "(atend)" fails and the search continues
    }
  }
  return false;
}

// The time fields a Dali time format prints: the date (day, month, year, names) and/or the hour
// (hour, minute); a %{skeleton} by its pattern letters
void FormatFields(const std::string& theFormat, bool& theDate, bool& theHour)
{
  theDate = false;
  theHour = false;
  for (std::size_t i = 0; i + 1 < theFormat.size(); i++)
  {
    if (theFormat[i] != '%')
      continue;
    std::size_t j = i + 1;
    while (j < theFormat.size() && std::string("2-^~#").find(theFormat[j]) != std::string::npos)
      ++j;
    if (j >= theFormat.size())
      break;
    const char c = theFormat[j];
    if (std::string("AaBbdmYy").find(c) != std::string::npos)
      theDate = true;
    else if (std::string("HMIklp").find(c) != std::string::npos)
      theHour = true;
    else if (c == '{')
    {
      const auto end = theFormat.find('}', j);
      const auto skeleton =
          theFormat.substr(j + 1, end == std::string::npos ? std::string::npos : end - j - 1);
      for (char k : skeleton)
      {
        if (std::string("GyYuUrQqMLlwWdDFgEecC").find(k) != std::string::npos)
          theDate = true;
        else if (std::string("aBbhHKkjJms").find(k) != std::string::npos)
          theHour = true;
      }
      j = (end == std::string::npos ? theFormat.size() : end);
    }
    i = j;
  }
}

// The tokens of a Dali time format show the second time of the timetext (the flag 2)
std::string SecondTimeFormat(const std::string& theFormat)
{
  std::string out;
  for (std::size_t i = 0; i < theFormat.size(); i++)
  {
    out += theFormat[i];
    if (theFormat[i] != '%' || i + 1 >= theFormat.size())
      continue;
    if (theFormat[i + 1] == '%')
    {
      out += '%';
      ++i;
      continue;
    }
    out += '2';
  }
  return out;
}

// One part of a (time) text: qdpress builds the text as AddInFront + text + AddAfter + sub text
struct Piece
{
  bool time = false;
  std::string literal;  // ISO-8859-1
  DaliCase textCase = DaliCase::None;
  DaliTimeFormat format;
  std::string code;  // the qdpress format, for the report
  std::string kind;  // valid, now, origintime
  int day = 0;
  int hour = 12;
  bool utc = false;
  bool clockHour = false;  // a given time text without Hour: the hour of the run
  std::string language;
  int group = 0;  // the time of the timetext the piece shows: 0 the first, 1 the second

  // The same time as far as the format of this piece shows it
  bool SameTime(const Piece& other) const
  {
    if (kind != other.kind || utc != other.utc)
      return false;
    if (kind != "valid")
      return true;
    return hour == other.hour && (day == other.day || !HasDate(format.format));
  }
};

}  // namespace

const std::map<std::string, std::set<std::string>>& NFmiDaliWriter::HandledKeywords()
{
  static const std::map<std::string, std::set<std::string>> names = {{"text", kTextNames},
                                                                     {"timetext", kTimeTextNames},
                                                                     {"subimage", kImageNames},
                                                                     {"fixedsymbol", kSymbolNames}};
  return names;
}

void NFmiDaliWriter::MarkHandled(std::size_t theStart,
                                 std::size_t theEnd,
                                 const std::set<std::string>* theNames)
{
  HandledRange range;
  range.start = theStart;
  range.end = theEnd;
  range.names = theNames;
  itsHandled.push_back(range);
}

void NFmiDaliWriter::DayAndHour(const NFmiMetTime& theTime, int& theDay, int& theHour) const
{
  // The product day of Dali is the local date of the run time in press.tz (Europe/Helsinki)
  const NFmiMetTime now(1);
  theDay = DaliDayOffset(theTime.GetYear(),
                         theTime.GetMonth(),
                         theTime.GetDay(),
                         now.GetYear(),
                         now.GetMonth(),
                         now.GetDay(),
                         now.GetHour(),
                         now.GetMin(),
                         "Europe/Helsinki") -
           static_cast<int>(itsProduct.itsEnvironment.GetDayAdvance());
  theHour = theTime.GetHour();
}

Json::Value NFmiDaliWriter::DataCondition(NFmiPressParam& theParam,
                                          const Block& theBlock,
                                          const NFmiMetTime& theTime) const
{
  // NFmiPressParam::WritePS: the segment is drawn when its data has the segment time (not for
  // DataNotNeeded; a YearData segment moves the time to the year of the data; a level loop sets
  // the level first)
  if (theParam.itsDataIter == nullptr || theParam.fYearData || theParam.fIsLevelLoop)
    return Json::Value();
  std::string producer = itsDataDirs.empty() ? "" : itsProducers.Producer(itsDataDirs.front());
  if (theParam.itsDataName.IsValue())
    producer = itsProducers.Producer(Str(theParam.itsDataName));
  if (producer.empty() || producer.rfind("unmapped:", 0) == 0)
    return Json::Value();

  // The segment time as the hour of a UTC day, which does not move with daylight saving time
  // between the conversion and the run (the table times of the other layers are the same). The
  // winter time idiom (localHour) is the local hour 0 of the Finnish day in every season.
  int day = 0;
  int hour = 0;
  if (theBlock.localHour)
  {
    NFmiMetTime t = theTime;
    t.ChangeByHours(2);
    DayAndHour(t, day, hour);
  }
  else
    DayAndHour(theTime, day, hour);
  Json::Value data(Json::objectValue);
  data["producer"] = producer;
  data["day"] = day;
  data["hour"] = hour;
  data["require"] = "time";
  if (!theBlock.localHour)
    data["hour_tz"] = "UTC";
  Json::Value condition(Json::objectValue);
  condition["data"] = data;
  return condition;
}

// The value after '=' of the first keyword in [start, end) with one of the enum names
std::string NFmiDaliWriter::BlockValue(const Block& /* theBlock */,
                                       std::size_t theStart,
                                       std::size_t theEnd,
                                       const std::set<std::string>& theNames) const
{
  for (const auto& tok : itsTokens)
  {
    if (tok.offset < theStart || tok.offset >= theEnd || !tok.beforeEqual)
      continue;
    const auto* values = itsAliases.Find(tok.token);
    if (values == nullptr)
      continue;
    bool match = false;
    for (const auto& v : *values)
      if (theNames.count(v.substr(v.find("::") + 2)) > 0)
        match = true;
    if (!match)
      continue;
    auto pos = itsText.find('=', tok.offset + tok.token.size());
    if (pos == std::string::npos)
      return "";
    ++pos;
    while (pos < itsText.size() && (itsText[pos] == ' ' || itsText[pos] == '\t'))
      ++pos;
    if (pos < itsText.size() && itsText[pos] == '"')
    {
      auto end = itsText.find('"', pos + 1);
      return itsText.substr(pos + 1, end == std::string::npos ? std::string::npos : end - pos - 1);
    }
    auto end = pos;
    while (end < itsText.size() && std::isspace(static_cast<unsigned char>(itsText[end])) == 0)
      ++end;
    return itsText.substr(pos, end - pos);
  }
  return "";
}

// ----------------------------------------------------------------------
/*!
 * Dispatch a top level block
 */
// ----------------------------------------------------------------------

void NFmiDaliWriter::Convert(Block& theBlock)
{
  const auto& kind = theBlock.kind;
  if (theBlock.object == nullptr && kind != "background")
    return;

  Group group;
  group.x = DaliJson::Round(theBlock.x);
  group.y = DaliJson::Round(theBlock.y);
  group.qid = theBlock.qid;
  group.start = theBlock.start;
  group.end = theBlock.end;

  auto* object = static_cast<NFmiPressScaling*>(const_cast<void*>(theBlock.object));

  if (kind == "text" || kind == "columntext")
  {
    AddObject(theBlock, group, object, itsProduct.itsScale, object->itsPlace, nullptr);
    MarkHandled(theBlock.start, theBlock.end, &kTextNames);
  }
  else if (kind == "timetext" || kind == "analysistime" || kind == "computertime")
  {
    AddObject(theBlock, group, object, itsProduct.itsScale, object->itsPlace, nullptr);
    MarkHandled(theBlock.start, theBlock.end, &kTimeTextNames);
  }
  else if (kind == "subimage")
  {
    AddObject(theBlock, group, object, itsProduct.itsScale, object->itsPlace, nullptr);
    for (std::size_t i = 0; i < theBlock.extras.size(); i++)
    {
      group.qid = theBlock.qid + "_" + std::to_string(i + 2);
      auto* extra = static_cast<NFmiPressScaling*>(const_cast<void*>(theBlock.extras[i]));
      AddObject(theBlock, group, extra, itsProduct.itsScale, extra->itsPlace, nullptr);
    }
    MarkHandled(theBlock.start, theBlock.end, &kImageNames);
  }
  else if (kind == "fixedsymbol")
  {
    AddObject(theBlock, group, object, itsProduct.itsScale, object->itsPlace, nullptr);
    MarkHandled(theBlock.start, theBlock.end, &kSymbolNames);
  }
  else if (kind == "fixedsymbollocations")
  {
    // NFmiPressSameSymbols::WritePS: the symbol at every place (already through the
    // PlaceDefArea -> PlacePlotArea scale), each as #FixedSymbol (MakeAndWritePS)
    auto* same = static_cast<NFmiPressSameSymbols*>(const_cast<void*>(theBlock.object));
    const auto places = ListItems(same->itsPlaces);
    for (std::size_t i = 0; i < places.size(); i++)
    {
      group.qid = theBlock.qid + "_" + std::to_string(i + 1);
      AddSymbol(
          theBlock, group, &same->itsPsSymbol, same->itsScale, *static_cast<NFmiPoint*>(places[i]));
    }
    if (same->itsNumberOfSteps > 1)
      theBlock.notes.push_back("SubViews " + std::to_string(same->itsNumberOfSteps) +
                               ": qdpress draws every place again at the same point (the step "
                               "movement is not applied); drawn once");
    MarkHandled(theBlock.start, theBlock.end, &kSameSymbolNames);
  }
  else if (kind == "background")
  {
    std::size_t index = 0;
    for (const auto& block : itsBlocks)
    {
      if (&block == &theBlock)
        break;
      if (block.kind == "background")
        ++index;
    }
    AddBackground(theBlock, group, index);
  }
  else if (kind == "segment")
    ConvertSegment(theBlock);
  else if (kind == "map")
  {
    // The map is used for the places of map placed stations (pointgrid locations)
    theBlock.notes.push_back(
        "#Map: used for the station places of map placed segments (pointgrid locations); no "
        "layer");
    MarkHandled(theBlock.start, theBlock.end, &kMapNames);
  }
  else if (kind == "nameday")
    theBlock.notes.push_back(
        "#NameDay is not converted: Dali has no name day source (report item of milestone 4)");
}

// ----------------------------------------------------------------------
/*!
 * The time dependent objects of a segment (#Text, #TimeText, #FixedSymbol on the segment
 * level): drawn once per time step, moved by the table step (DoTimeDependent).
 */
// ----------------------------------------------------------------------

void NFmiDaliWriter::ConvertSegment(Block& theBlock)
{
  auto* param = static_cast<NFmiPressParam*>(const_cast<void*>(theBlock.object));

  // Source ranges of the segment level objects: a #Parameters group lasts while its own
  // keywords follow; the sub objects of a text (#SubTimeText) stay in the text
  struct Sub
  {
    std::size_t start;
    std::size_t end;
    std::string kind;
  };
  std::vector<Sub> subs;
  bool inGroup = false;
  bool first = true;
  auto close = [&subs](std::size_t offset)
  {
    if (!subs.empty() && subs.back().end == 0)
      subs.back().end = offset;
  };
  // All sub object ranges for the tables: station texts, the #Parameters group, its members
  std::vector<SubRange> ranges;
  auto closeRange = [&ranges](std::size_t offset, const std::string& theKind)
  {
    for (auto& r : ranges)
      if (r.end == 0 && (theKind.empty() || r.kind == theKind))
        r.end = offset;
  };
  for (const auto& tok : itsTokens)
  {
    if (tok.offset < theBlock.start || tok.offset >= theBlock.end || tok.token.front() != '#')
      continue;
    if (first)
    {
      first = false;  // #Segment itself
      continue;
    }
    if (DaliIsEndMarker(tok.token))
    {
      close(tok.offset);
      closeRange(tok.offset, "");
      inGroup = false;
      continue;
    }
    const auto* values = itsAliases.Find(tok.token);
    if (values == nullptr)
      continue;
    auto has = [values](const std::string& theValue)
    { return std::find(values->begin(), values->end(), theValue) != values->end(); };
    auto hasClass = [values](const std::string& theClass)
    {
      for (const auto& v : *values)
        if (v.rfind(theClass + "::", 0) == 0)
          return true;
      return false;
    };
    if (inGroup && hasClass("NFmiSymbolGroup"))
    {
      closeRange(tok.offset, "member");
      SubRange member;
      member.kind = "member";
      member.start = tok.offset;
      // NFmiSymbolGroup::ConvertDefText: "#text" is a constant text before a #Letter
      for (const auto& v : *values)
        if (v.rfind("NFmiSymbolGroup::", 0) == 0 &&
            (member.member.empty() || v == "NFmiSymbolGroup::dConstText"))
          member.member = v.substr(17);
      ranges.push_back(member);
      continue;
    }
    if (!subs.empty() && subs.back().end == 0 && hasClass("NFmiPressText") &&
        !has("NFmiPressParam::dTextObject"))
      continue;  // #SubText, #SubTimeText, #SubComputerTime inside the text
    close(tok.offset);
    closeRange(tok.offset, "");
    inGroup = has("NFmiPressParam::dSymbolGroup");
    if (inGroup)
    {
      SubRange group;
      group.kind = "group";
      group.start = tok.offset;
      ranges.push_back(group);
      continue;
    }
    if (has("NFmiPressParam::dStationTextObject") || has("NFmiPressParam::dStationNumberObject"))
    {
      SubRange text;
      text.kind = "stationtext";
      text.start = tok.offset;
      ranges.push_back(text);
      continue;
    }
    if (has("NFmiPressParam::dTextObject"))
      subs.push_back(Sub{tok.offset, 0, "text"});
    else if (has("NFmiPressParam::dTimeTextObject"))
      subs.push_back(Sub{tok.offset, 0, "timetext"});
    else if (has("NFmiPressParam::dImageObject"))
      subs.push_back(Sub{tok.offset, 0, "fixedsymbol"});
    else if (has("NFmiPressParam::dSegmentNameDay"))
      subs.push_back(Sub{tok.offset, 0, "nameday"});
  }
  close(theBlock.end);
  closeRange(theBlock.end, "");
  for (const auto& sub : subs)
  {
    SubRange r;
    r.kind = sub.kind;
    r.start = sub.start;
    r.end = sub.end;
    ranges.push_back(r);
  }

  // A one step segment is drawn only when its data has the segment time (all of it: the time
  // dependent objects, the tables, the extremes); a segment with several steps drops the time
  // dependent objects of the steps whose time is missing (a table shows missing values, the
  // time columns cannot be dropped one by one)
  const int segmentSteps = std::max<int>(1, static_cast<int>(param->itsNumberOfSteps));
  if (segmentSteps == 1 && !param->fStationNotNeeded)
  {
    const auto condition = DataCondition(*param, theBlock, param->itsFirstPlotTime);
    if (!condition.isNull())
      theBlock.dataConditions.push_back(condition);
  }

  ConvertTables(theBlock, param, ranges);

  auto objects = ListItems(param->itsTimeDepObjects);
  if (objects.empty())
    return;
  if (subs.size() != objects.size())
  {
    theBlock.notes.push_back("Found " + std::to_string(subs.size()) +
                             " segment level text/time text/symbol definitions for " +
                             std::to_string(objects.size()) +
                             " parsed objects: their keywords are not marked handled");
    subs.clear();
  }
  for (const auto& sub : subs)
  {
    if (sub.kind == "text")
      MarkHandled(sub.start, sub.end, &kTextNames);
    else if (sub.kind == "timetext")
      MarkHandled(sub.start, sub.end, &kTimeTextNames);
    else if (sub.kind == "fixedsymbol")
      MarkHandled(sub.start, sub.end, &kSymbolNames);
  }

  // Time steps as in NFmiPressParam::WritePS
  const int steps = std::max<int>(1, static_cast<int>(param->itsNumberOfSteps));
  std::vector<NFmiPoint> offsets(objects.size(), NFmiPoint(0, 0));
  NFmiMetTime time = param->itsFirstPlotTime;
  std::map<std::string, int> counters;
  std::vector<std::string> names;
  for (std::size_t i = 0; i < objects.size(); i++)
  {
    auto* object = static_cast<NFmiPressScaling*>(objects[i]);
    std::string name = "text";
    if (dynamic_cast<NFmiPressTimeText*>(object) != nullptr)
      name = "timetext";
    else if (dynamic_cast<NFmiPsSymbol*>(object) != nullptr)
      name = "fixedsymbol";
    else if (dynamic_cast<NFmiPressNameDay*>(object) != nullptr)
      name = "nameday";
    names.push_back(name + "_" + std::to_string(++counters[name]));
  }

  StepTime stepTime;
  stepTime.time = &time;
  stepTime.producer = itsDataDirs.empty() ? "" : itsProducers.Producer(itsDataDirs.front());
  if (param->itsDataName.IsValue())
    stepTime.producer = itsProducers.Producer(Str(param->itsDataName));

  for (int step = 1; step <= steps; step++)
  {
    const int index = std::min<int>(step, kMaxNumOfTableElements - 1);
    for (std::size_t i = 0; i < objects.size(); i++)
    {
      auto* object = static_cast<NFmiPressScaling*>(objects[i]);
      if (object->ActiveTimeIndex(step) && (step == 1 || !object->GetPrintOnce()))
      {
        Group group;
        group.x = DaliJson::Round(theBlock.x);
        group.y = DaliJson::Round(theBlock.y);
        group.qid = theBlock.qid + "_" + names[i] + (steps > 1 ? "_" + std::to_string(step) : "");
        if (i < subs.size())
        {
          group.start = subs[i].start;
          group.end = subs[i].end;
        }
        NFmiPoint place = object->itsPlace + offsets[i];
        const auto before = theBlock.layers.size();
        AddObject(theBlock, group, object, param->itsScale, place, &stepTime);
        if (param->fStationNotNeeded ? !object->IsToWriteLast() : segmentSteps > 1)
        {
          // NFmiPressParam::WritePS: DoTimeDependent(false) only when the data has the segment
          // time (the objects written last are drawn when the segment is, DataNotNeeded or not)
          const auto condition = DataCondition(*param, theBlock, time);
          if (!condition.isNull())
            for (auto k = before; k < theBlock.layers.size(); k++)
            {
              auto& layer = theBlock.layers[k];
              if (!layer.isMember("condition"))
                layer["condition"] = condition;
              else if (!layer["condition"].isMember("data") && !layer["condition"].get("not", false).asBool())
                layer["condition"]["data"] = condition["data"];  // the keys of a condition are ANDed
              else
              {
                // a negated condition or an own data condition: a group holds the data condition
                Json::Value group(Json::objectValue);
                group["layer_type"] = "group";
                group["qid"] = layer["qid"].asString() + "_data_condition";
                group["condition"] = condition;
                Json::Value inner(Json::arrayValue);
                inner.append(layer);
                group["layers"] = inner;
                layer = group;
              }
            }
        }
      }
      offsets[i] += param->itsUnscaledSteps[index];
    }
    if (!param->fIsLevelLoop)
      time.ChangeByHours(param->fIsPureRegTimeLoop ? param->itsHourStep
                                                   : param->itsTimeSteps[index]);
  }
}

// ----------------------------------------------------------------------
/*!
 * One placed object
 */
// ----------------------------------------------------------------------

void NFmiDaliWriter::AddObject(Block& theBlock,
                               const Group& theGroup,
                               NFmiPressScaling* theObject,
                               const NFmiRectScale& theScale,
                               const NFmiPoint& thePlace,
                               const StepTime* theStepTime)
{
  if (auto* image = dynamic_cast<NFmiPressImage*>(theObject))
    AddImage(theBlock, theGroup, image, theScale);
  else if (auto* symbol = dynamic_cast<NFmiPsSymbol*>(theObject))
    AddSymbol(theBlock, theGroup, symbol, theScale, thePlace);
  else if (dynamic_cast<NFmiPressNameDay*>(theObject) != nullptr)
    theBlock.notes.push_back(theGroup.qid +
                             ": #NameDay is not converted (Dali has no name day source)");
  else if (dynamic_cast<NFmiPressStationText*>(theObject) != nullptr)
    theBlock.notes.push_back(theGroup.qid + ": station texts are converted with the tables");
  else if (auto* text = dynamic_cast<NFmiPressText*>(theObject))
    AddText(theBlock, theGroup, text, theScale, thePlace, theStepTime);
  else
    theBlock.notes.push_back(theGroup.qid + ": unknown object type, not converted");
}

Json::Value NFmiDaliWriter::FontAttributes(Block& theBlock,
                                           NFmiPressText* theText,
                                           double theSize) const
{
  Json::Value attributes(Json::objectValue);
  const std::string psFont = Str(theText->GetFont());
  const DaliFont font = itsFonts.Find(psFont);
  if (!font.known)
  {
    std::string note = "Font `" + DaliJson::Latin1ToUtf8(psFont) +
                       "` is not in fonts.json; its PostScript name is used as the family";
    if (std::find(theBlock.notes.begin(), theBlock.notes.end(), note) == theBlock.notes.end())
      theBlock.notes.push_back(note);
  }
  attributes["font-family"] = font.family;
  if (!font.weight.empty())
    attributes["font-weight"] = font.weight;
  if (!font.style.empty())
    attributes["font-style"] = font.style;
  attributes["font-size"] = Px(theSize);

  const FmiGenericColor color = theText->GetColor();
  const std::string fill =
      color.isRgb ? DaliRgbColor(color.color.rgb.red, color.color.rgb.green, color.color.rgb.blue)
                  : DaliCmykColor(color.color.cmyk.cyan,
                                  color.color.cmyk.magenta,
                                  color.color.cmyk.yellow,
                                  color.color.cmyk.black);
  if (fill != "#000000")
    attributes["fill"] = fill;
  return attributes;
}

// ----------------------------------------------------------------------
/*!
 * #Text, #TimeText, #ComputerTime, #AnalysisTime and their sub texts
 */
// ----------------------------------------------------------------------

void NFmiDaliWriter::AddText(Block& theBlock,
                             const Group& theGroup,
                             NFmiPressText* theText,
                             const NFmiRectScale& theScale,
                             const NFmiPoint& thePlace,
                             const StepTime* theStepTime)
{
  // Geometry: NFmiPressScaling::ScalePlotting and NFmiPressText::WriteString
  const NFmiPoint p = theText->fScaleNotPlace ? thePlace : theScale.Scale(thePlace);
  const NFmiPoint scaling = theScale.GetScaling();
  const double w = theText->itsRectSize.X() * scaling.X();
  const double h = theText->itsRectSize.Y() * scaling.Y();
  const NFmiRect abs(p.X() - w / 2, p.Y() + h / 2, p.X() + w / 2, p.Y() - h / 2);
  const NFmiRect rect = abs.ToAbs(theText->itsRelArea);
  const double size = rect.Height();
  const double cx = rect.Left() + rect.Width() / 2;
  const double cy = rect.Top() + size / 2;  // NFmiRect::Top is the smaller y

  std::vector<std::string> notes;

  // The text pieces (NFmiPressText::Construct)
  std::vector<Piece> pieces;
  // inherited: the time a #TimeText of a segment passes to its sub time text
  // (NFmiPressDataTimeText::WritePSUpdatingSubText sets the data time to the sub text)
  std::function<void(NFmiPressText*, bool, const Piece*)> collect =
      [&](NFmiPressText* text, bool top, const Piece* inherited)
  {
    const DaliCase textCase =
        text->fUpperCase ? DaliCase::Upper : (text->fLowerCase ? DaliCase::Lower : DaliCase::None);
    std::string language = Language(text->itsLanguage);
    if (language.empty())
      language = itsLanguage;

    if (text->itsAddInFront.IsValue())
    {
      Piece piece;
      piece.literal = Str(text->itsAddInFront);
      pieces.push_back(piece);
    }

    if (auto* timeText = dynamic_cast<NFmiPressTimeText*>(text))
    {
      Piece piece;
      piece.time = true;
      if (timeText->itsStringNameTimeFormat.IsValue())
      {
        piece.code = Str(timeText->itsStringNameTimeFormat);
        piece.format = DaliTranslateTimeCode(piece.code, language, textCase);
      }
      else
      {
        piece.code = "mask " + std::to_string(timeText->itsFormat);
        piece.format = DaliTranslateTimeMask(timeText->itsFormat, language, textCase);
      }
      piece.utc = timeText->fWriteAsUtc;
      piece.language = language;

      if (auto* dataTime = dynamic_cast<NFmiPressDataTimeText*>(text))
      {
        if (dataTime->fUseOriginTime)
          piece.kind = "origintime";
        else
        {
          piece.kind = "valid";
          NFmiMetTime t =
              (theStepTime != nullptr && theStepTime->time != nullptr ? *theStepTime->time
                                                                      : dataTime->itsFirstPlotTime);
          if (theBlock.localHour)
            t.ChangeByHours(2);  // the winter time UTC hour of the idiom as local time
          DayAndHour(t, piece.day, piece.hour);
        }
      }
      else if (auto* computerTime = dynamic_cast<NFmiPressComputerTimeText*>(text))
      {
        piece.kind = "now";
        if (computerTime->itsDeltaDays != 0 || computerTime->itsDeltaHours != 0)
          notes.push_back("#ComputerTime Day/HourDifference " +
                          std::to_string(computerTime->itsDeltaDays) + "/" +
                          std::to_string(computerTime->itsDeltaHours) +
                          " is not supported by timetext kind now");
      }
      else if (top && theBlock.kind == "analysistime")
        piece.kind = "origintime";
      else if (inherited != nullptr)
      {
        piece.kind = inherited->kind;
        piece.day = inherited->day;
        piece.hour = inherited->hour;
      }
      else
      {
        piece.kind = "valid";
        DayAndHour(timeText->itsFirstPlotTime, piece.day, piece.hour);
        // Without Hour qdpress uses the hour of the run (NFmiPressGivenTimeText: Day sets
        // the time from the wall clock): decided for the whole text after collecting
        piece.clockHour = !BlockHasKeyword(theBlock, "dHour");
      }
      pieces.push_back(piece);
    }
    else if (dynamic_cast<NFmiPressNameDay*>(text) != nullptr)
      notes.push_back("#NameDay as a sub text is not converted");
    else if (text->itsText != nullptr)
    {
      if (Str(*text->itsText) == "ERROR" && text->itsNextTexts.empty())
        notes.push_back("The text has no Text (qdpress prints ERROR)");
      Piece piece;
      piece.literal = Str(*text->itsText);
      piece.textCase = textCase;
      pieces.push_back(piece);
    }

    if (text->itsAddAfter.IsValue())
    {
      Piece piece;
      piece.literal = Str(text->itsAddAfter);
      pieces.push_back(piece);
    }
    if (text->itsSubText != nullptr)
    {
      const Piece* passed = nullptr;
      if (dynamic_cast<NFmiPressDataTimeText*>(text) != nullptr)
        for (const auto& piece : pieces)
          if (piece.time)
            passed = &piece;  // copied below before the recursion appends to pieces
      Piece copy;
      if (passed != nullptr)
        copy = *passed;
      collect(text->itsSubText, false, passed != nullptr ? &copy : nullptr);
    }
  };
  collect(theText, true, nullptr);

  // Time pieces without Hour: a text showing only the date gets the default hour 12, so the
  // conversion does not depend on the clock; a text showing the hour keeps the hour of the
  // conversion clock (qdpress shows the hour of its run)
  {
    bool showsHour = false;
    for (const auto& piece : pieces)
      if (piece.clockHour && std::regex_search(piece.format.format, std::regex("%-?[HIklMp]")))
        showsHour = true;
    for (auto& piece : pieces)
      if (piece.clockHour && !showsHour)
        piece.hour = 12;
    if (showsHour)
      notes.push_back(
          "#TimeText without Hour showing the hour: qdpress shows the hour of its "
          "run, the hour of the conversion clock is used");
  }

  const Piece* firstTime = nullptr;
  for (const auto& piece : pieces)
    if (piece.time)
    {
      firstTime = &piece;
      break;
    }

  // The times of the pieces of a valid time text: the first, and a second one for the pieces that
  // cannot show the first (a day or an hour the first time lacks: a piece prints only the fields
  // of its format, the others are free). More than two times in one text cannot be one timetext.
  // Only a text whose first time piece is a valid time is grouped; other kinds keep one time.
  std::optional<int> day0;
  std::optional<int> hour0;
  std::optional<int> day1;
  std::optional<int> hour1;
  std::optional<int> dateHour0;  // the UTC hour of the date pieces of the group
  std::optional<int> dateHour1;
  bool hasSecond = false;
  bool tooMany = false;
  // The local date of a piece depends on its UTC hour near midnight (21-23 UTC is the next
  // Finnish day): such date pieces share a time only with the same hour
  auto sensitive = [](int theHour) { return theHour >= 21; };
  if (firstTime != nullptr && firstTime->kind == "valid")
    for (auto& piece : pieces)
    {
      if (!piece.time || piece.kind != "valid" || piece.utc != firstTime->utc)
        continue;
      bool date = false;
      bool hourUsed = false;
      FormatFields(piece.format.format, date, hourUsed);
      auto fits = [&](const std::optional<int>& d,
                      const std::optional<int>& h,
                      const std::optional<int>& dh)
      {
        if (date && d && *d != piece.day)
          return false;
        if (date && dh && *dh != piece.hour && (sensitive(*dh) || sensitive(piece.hour)))
          return false;
        if (hourUsed && h && *h != piece.hour)
          return false;
        return true;
      };
      if (fits(day0, hour0, dateHour0))
      {
        piece.group = 0;
        if (date && !day0)
          day0 = piece.day;
        if (date && !dateHour0)
          dateHour0 = piece.hour;
        if (hourUsed && !hour0)
          hour0 = piece.hour;
      }
      else if (!hasSecond || fits(day1, hour1, dateHour1))
      {
        piece.group = 1;
        hasSecond = true;
        if (date && !day1)
          day1 = piece.day;
        if (date && !dateHour1)
          dateHour1 = piece.hour;
        if (hourUsed && !hour1)
          hour1 = piece.hour;
      }
      else
      {
        tooMany = true;
        piece.group = 0;
      }
    }
  if (tooMany)
    notes.push_back(
        "More than two different times in one text cannot be one timetext: the third is printed "
        "with the first time");
  if (hasSecond)
    for (auto& piece : pieces)
      if (piece.time && piece.kind == "valid" && piece.group == 1)
        piece.format.format = SecondTimeFormat(piece.format.format);

  bool firstSeen = false;
  for (const auto& piece : pieces)
  {
    if (!piece.time)
      continue;
    if (!firstSeen)
      firstSeen = true;
    else
    {
      // a piece of another kind, or a valid piece with another zone mode, or a valid time the
      // grouping did not make a second one: printed with the first time
      const bool grouped = firstTime->kind == "valid" && piece.kind == "valid" &&
                           piece.utc == firstTime->utc;
      if (!grouped && !piece.SameTime(*firstTime))
        notes.push_back(
            "Two times of different kinds or zones in one text (text after text) cannot be one "
            "timetext: the second is printed with the time of the first");
      if (piece.language != firstTime->language)
        notes.push_back("A sub time text in language " + piece.language +
                        " cannot be in the same timetext: it is printed in " + firstTime->language);
    }
    for (const auto& gap : piece.format.gaps)
      notes.push_back("Time format `" + DaliJson::Latin1ToUtf8(piece.code) + "`: " + gap);
  }

  const bool paragraph = theText->fInParagraph || theText->fInFreeArea;
  const std::string file =
      (theGroup.end > theGroup.start ? BlockValue(theBlock, theGroup.start, theGroup.end, {"dFile"})
                                     : std::string());
  if (!theText->itsNextTexts.empty() && file.empty())
    notes.push_back("Further texts of the object are not converted");

  Json::Value attributes = FontAttributes(theBlock, theText, size);
  const FmiDirection alignment = theText->GetTextAlignment();
  if (theText->itsWidthFactor != 1.)
    notes.push_back("WidthFactor " + DaliJson::FormatNumber(theText->itsWidthFactor) +
                    " (horizontal text scaling) is not converted");

  Json::Value layer(Json::objectValue);
  layer["qid"] = theGroup.qid + (firstTime != nullptr ? "_time" : "_text");

  if (firstTime == nullptr && (paragraph || !file.empty()))
  {
    // textblock
    double lineStep = theText->itsLineStep;
    if (lineStep <= 0)
      lineStep = size * (theText->itsLineStepFactor > 0 ? theText->itsLineStepFactor : 1.2);
    double x = itsPage.X(cx);
    double y = itsPage.Y(cy) + DaliTextBaseline(size);
    double width = 1000;
    Json::Value shape;  // the polygon of an AreaPath text
    if (theText->fInParagraph)
    {
      const double left = theScale.ScaleX(theText->itsLeftMargin);
      const double right = theScale.ScaleX(theText->itsRightMargin);
      width = right - left;
      x = itsPage.X(left);  // qdpress ignores ParagraphMove X (Paragraph starts at the margin)
      if (theText->itsTopMargin > -100.)
      {
        // SetFirstText: the first baseline is Leading/2 below the top of the column
        const double top = theScale.ScaleY(theText->itsTopMargin);
        y = itsPage.Y(top - lineStep / 2 + theText->itsParagraphMove.Y());
      }
      else
      {
        y = theGroup.y;
        notes.push_back("The paragraph continues the previous one: placed at the group origin");
      }
    }
    else if (theText->fInFreeArea)
    {
      double left = 1e9;
      double right = -1e9;
      double top = -1e9;
      for (const auto& point : theText->itsFreePath)
      {
        left = std::min(left, point.X());
        right = std::max(right, point.X());
        top = std::max(top, point.Y());
      }
      if (right > left)
      {
        width = right - left;
        x = itsPage.X(left);
        y = itsPage.Y(top - lineStep / 2);
      }

      // The area is the polygon: each line spans it at its baseline (SetNewMargins), the first
      // baseline is half a line below its top (SetFirstText)
      if (theText->itsFreePath.size() >= 3)
      {
        shape = Json::Value(Json::arrayValue);
        for (const auto& point : theText->itsFreePath)
        {
          Json::Value corner(Json::arrayValue);
          corner.append(DaliJson::Number(itsPage.X(point.X()) - theGroup.x));
          corner.append(DaliJson::Number(itsPage.Y(point.Y()) - theGroup.y));
          shape.append(corner);
        }
      }
      else
        notes.push_back("AreaPath with fewer than 3 points is converted as a rectangular textblock");
    }
    else if (alignment != kLeft)
      notes.push_back("A single line text from a file is left aligned in a textblock");

    // qdpress justifies paragraphs unless NoJustification (the last line of a paragraph left)
    if (theText->fInParagraph && theText->fRightJustification)
      layer["align"] = "justify";

    layer["layer_type"] = "textblock";
    if (shape.isNull())
    {
      layer["x"] = DaliJson::Number(x - theGroup.x);
      layer["y"] = DaliJson::Number(y - theGroup.y);
      layer["width"] = DaliJson::Number(width);
    }
    else
      layer["shape"] = shape;
    layer["line_height"] = DaliJson::Number(lineStep);

    // Paragraph and area texts are hyphenated as qdpress does (Paragraph of the start EPS): its
    // own rules for the hyphenation points, the Tolerance of the start EPS and the Indent of the
    // text, both in the units of the page as the line step is
    //
    // The unicode layout measures with pango, unhinted and unrounded as the PostScript
    // stringwidth is; the classic layout measures with hinted toy font widths that break lines
    // differently at small sizes (about half of the lines of the paragraphs of the products)
    if (paragraph)
    {
      layer["layout"] = "unicode";
      layer["hyphenate"] = "qdpress";
      layer["tolerance"] = DaliJson::Number(ParagraphTolerance());
      if (theText->itsIndent != 0)
        layer["indent"] = DaliJson::Number(theText->itsIndent);
      if (theText->itsEnvironment.AvoidOrphanSyllables())
        layer["avoid_orphans"] = true;
    }
    if (!file.empty())
    {
      const std::string dir = BlockValue(theBlock, theGroup.start, theGroup.end, {"dTextDir"});
      const std::string path = (dir.empty() ? file : dir + "/" + file) + ".txt";
      const std::string name =
          DaliJson::Latin1ToUtf8(std::filesystem::path(file).filename().string());
      layer["source"] = name;
      // NFmiPressText::Construct: AddInFront before the text of the file ("Bottenviken: ")
      if (theText->itsAddInFront.IsValue())
      {
        const DaliCase prefixCase = theText->fUpperCase
                                        ? DaliCase::Upper
                                        : (theText->fLowerCase ? DaliCase::Lower : DaliCase::None);
        layer["prefix"] = PlainText(Str(theText->itsAddInFront), prefixCase);
      }
      itsAssets.insert("text\t" + name + "\t" + DaliJson::Latin1ToUtf8(path) + "\t");
      if (!theText->itsNextTexts.empty())
        notes.push_back("Text file `" + name +
                        "`: header lines (<b>, <h>) with HeaderFont/MainHeaderFont are not "
                        "converted");
    }
    else
    {
      std::string text;
      for (const auto& piece : pieces)
        text += PlainText(piece.literal, piece.textCase);
      layer["text"] = text;
    }
    attributes.removeMember("text-anchor");
    layer["attributes"] = attributes;
  }
  else
  {
    if (paragraph)
      notes.push_back("A time text in a paragraph is converted as a single line");

    double x = itsPage.X(cx);
    double y = itsPage.Y(cy) + DaliTextBaseline(size);
    if (theText->itsRotatingAngle == 90.)
    {
      // NFmiPressText::WriteString: x = centre + 0.345 h, y = top + 0.5 h, glyphs rotated
      x = itsPage.X(cx + .345 * size);
      y = itsPage.Y(rect.Top() + .5 * size);
    }
    x -= theGroup.x;
    y -= theGroup.y;

    if (alignment == kCenter)
      attributes["text-anchor"] = "middle";
    else if (alignment == kRight)
      attributes["text-anchor"] = "end";
    if (theText->itsCharSpace != 0)
    {
      // CharSpaceJustification: the "0. ashow" of NFmiPressText::WriteString adds it after every
      // character. A length with a unit: librsvg and the browsers read it the same way (a plain
      // number only as an SVG presentation attribute)
      attributes["letter-spacing"] = DaliJson::FormatNumber(theText->itsCharSpace) + "px";
      if (alignment != kLeft)
        notes.push_back(
            "CharSpaceJustification with a centred or right aligned text: qdpress aligns by the "
            "width without the spacing, the SVG text-anchor includes it (a shift of the spacing "
            "times the number of characters, half of it centred)");
    }
    if (theText->itsRotatingAngle == 90.)
      attributes["transform"] =
          "rotate(-90 " + DaliJson::FormatNumber(x) + " " + DaliJson::FormatNumber(y) + ")";

    if (firstTime == nullptr)
    {
      std::string text;
      for (const auto& piece : pieces)
        text += PlainText(piece.literal, piece.textCase);
      Json::Value element(Json::objectValue);
      element["tag"] = "text";
      Json::Value elementAttributes = attributes;
      elementAttributes["x"] = DaliJson::FormatNumber(x);
      elementAttributes["y"] = DaliJson::FormatNumber(y);
      element["attributes"] = elementAttributes;
      element["cdata"] = text;
      Json::Value tags(Json::arrayValue);
      tags.append(element);
      layer["layer_type"] = "tag";
      layer["tags"] = tags;
    }
    else
    {
      std::string format;
      for (const auto& piece : pieces)
        format += (piece.time ? piece.format.format : FormatText(piece.literal, piece.textCase));
      layer["layer_type"] = "timetext";
      layer["kind"] = firstTime->kind;
      layer["format"] = format;
      layer["x"] = DaliJson::Number(x);
      layer["y"] = DaliJson::Number(y);
      if (firstTime->kind == "valid")
      {
        // the first time: the fields its pieces print, else those of the first piece
        const int day = day0.value_or(firstTime->day);
        const int hour = hour0.value_or(firstTime->hour);
        layer["day"] = day;
        layer["hour"] = hour;
        layer["hour_tz"] = (theBlock.localHour ? "Europe/Helsinki" : "UTC");
        if (hasSecond)
        {
          Json::Value second(Json::objectValue);
          second["day"] = day1.value_or(day);
          second["hour"] = hour1.value_or(dateHour1.value_or(hour));
          layer["second"] = second;
        }
      }
      if (firstTime->utc)
        layer["tz"] = "UTC";
      if (firstTime->kind == "origintime" && theStepTime != nullptr &&
          !theStepTime->producer.empty())
        layer["producer"] = theStepTime->producer;
      layer["attributes"] = attributes;
    }
  }

  const std::string language =
      (firstTime != nullptr ? firstTime->language : Language(theText->itsLanguage));
  if (!language.empty() && language != itsLanguage)
    layer["language"] = language;

  theBlock.layers.append(layer);
  ++itsLayerCount;
  for (const auto& note : notes)
    theBlock.notes.push_back(layer["qid"].asString() + ": " + note);
}

// ----------------------------------------------------------------------
/*!
 * EPS images
 */
// ----------------------------------------------------------------------

// The Dali symbol name of an EPS file and the asset kind (eps: product artwork, partial:
// generated elsewhere)
std::string NFmiDaliWriter::EpsSymbol(const std::string& theFile, std::string& theKind) const
{
  const std::string cnf = NFmiSettings::Optional<std::string>("press::cnfpath", "");
  const auto path = std::filesystem::path(theFile).lexically_normal();
  const std::string stem = DaliJson::Latin1ToUtf8(path.stem().string());
  const std::string normal = path.string();
  if (!cnf.empty() && normal.rfind(cnf + "/", 0) == 0)
  {
    const auto rel = std::filesystem::path(normal.substr(cnf.size() + 1));
    theKind = "eps";
    return "converted/" + DaliJson::Latin1ToUtf8(rel.begin()->string()) + "/" + stem;
  }
  // static artwork elsewhere in the press tree (inc/...): named by its path in the tree, the
  // same file name exists in several include directories
  const std::string home = NFmiSettings::Optional<std::string>("press::path", "");
  if (!home.empty() && normal.rfind(home + "/", 0) == 0)
  {
    auto rel = std::filesystem::path(normal.substr(home.size() + 1));
    rel.replace_extension();
    theKind = "eps";
    return "converted/" + DaliJson::Latin1ToUtf8(rel.string());
  }
  // generated by the partial scripts (data tree)
  theKind = "partial";
  return "converted/partials/" + stem;
}

// %%BoundingBox of an EPS file; tries the other data prefixes (production / snapshot) too
bool NFmiDaliWriter::EpsBoundingBox(std::string& theFile, double theBox[4]) const
{
  if (ReadBoundingBox(theFile, theBox))
    return true;
  const auto& prefixes = itsProducers.Prefixes();
  for (const auto& from : prefixes)
  {
    if (theFile.rfind(from, 0) != 0)
      continue;
    for (const auto& to : prefixes)
    {
      if (to == from)
        continue;
      std::string other = to + theFile.substr(from.size());
      if (ReadBoundingBox(other, theBox))
      {
        theFile = other;
        return true;
      }
    }
  }
  return false;
}

void NFmiDaliWriter::AddImage(Block& theBlock,
                              const Group& theGroup,
                              NFmiPressImage* theImage,
                              const NFmiRectScale& theScale)
{
  std::vector<std::string> notes;
  const std::string qid = theGroup.qid + "_image";

  if (theImage->itsPath.Header() == NFmiString("None"))
  {
    theBlock.notes.push_back(qid + ": the image is marked None (qdpress skips it)");
    return;
  }

  // NFmiPressImage::WritePS: a bare name (or ../name) is in Directory or cnfpath/<product>
  std::string file = Str(theImage->itsTempImageFile);
  if (file.find('/') == std::string::npos || file.rfind("../", 0) == 0)
  {
    std::string dir = Str(theImage->itsTempImageDir);
    if (dir.empty())
      dir = NFmiSettings::Optional<std::string>("press::cnfpath", "") + "/" +
            NFmiSettings::Optional<std::string>("press::product", itsProductName);
    file = dir + "/" + file;
  }

  // NFmiPsWriting::WriteEPSConcat: EPS point p -> ws.Scale(p); the image gets the product
  // scale at write time (NFmiPressProduct::WriteScalingObjects, NFmiPressImage::ScalePlotting)
  const NFmiRectScale ws = theScale.Scale(theImage->itsImageScale);

  double box[4] = {0, 0, 0, 0};
  std::string kind;
  const bool found = EpsBoundingBox(file, box);
  const std::string symbol = EpsSymbol(file, kind);
  NFmiPoint c1;
  NFmiPoint c2;
  if (found)
  {
    c1 = ws.Scale(NFmiPoint(box[0], box[1]));
    c2 = ws.Scale(NFmiPoint(box[2], box[3]));
    if (c2.X() < c1.X() || c2.Y() < c1.Y())
      notes.push_back("The image is mirrored by its scaling points; Dali cannot flip an image");
  }
  else
  {
    const NFmiRect end = ws.GetEndScales();
    c1 = NFmiPoint(end.Left(), end.Top());
    c2 = NFmiPoint(end.Right(), end.Bottom());
    notes.push_back("EPS file `" + DaliJson::Latin1ToUtf8(file) +
                    "` not found: the image fills its plotting area and the asset has no "
                    "bounding box");
  }
  const double left = std::min(c1.X(), c2.X());
  const double right = std::max(c1.X(), c2.X());
  const double bottom = std::min(c1.Y(), c2.Y());
  const double top = std::max(c1.Y(), c2.Y());

  // A matplotlib graph partial: a chart layer instead of the image
  if (found && theImage->itsRotatingAngle == 0 && theImage->itsClippingRect.IsEmpty() &&
      AddChart(theBlock, theGroup, file, box, left, top, right - left, top - bottom))
    return;

  // A live partial with a Dali view: the map drawn from data at the image rectangle
  const std::string partialPrefix = "converted/partials/";
  if (kind == "partial" && symbol.rfind(partialPrefix, 0) == 0 &&
      AddPartialView(theBlock, theImage, ws, symbol.substr(partialPrefix.size()), qid))
  {
    std::ostringstream line;
    line << kind << "\t" << symbol << "\t" << DaliJson::Latin1ToUtf8(file) << "\t";
    if (found)
      line << box[0] << " " << box[1] << " " << box[2] << " " << box[3];
    itsAssets.insert(line.str());
    return;
  }

  // Top left corner of the artwork on the page, rotated about the rotating point
  NFmiPoint corner(left, top);
  double rotate = 0;
  if (theImage->itsRotatingAngle != 0)
  {
    const double a = theImage->itsRotatingAngle * std::acos(-1.0) / 180;
    const NFmiPoint r = ws.Scale(theImage->itsRotatingPoint);
    const double dx = corner.X() - r.X();
    const double dy = corner.Y() - r.Y();
    corner = NFmiPoint(r.X() + dx * std::cos(a) - dy * std::sin(a),
                       r.Y() + dx * std::sin(a) + dy * std::cos(a));
    rotate = -theImage->itsRotatingAngle;  // PostScript counterclockwise, SVG clockwise
    if (theImage->fRotBeforeScale && std::fabs(ws.GetXScaling() - ws.GetYScaling()) > 1e-9)
      notes.push_back("RotateFirst with unequal x/y scaling (a shear) is converted as a rotation");
  }
  if (theImage->itsShear != 0)
    notes.push_back("Shear is not converted");
  if (!theImage->itsClippingPoints.empty())
    notes.push_back("ClippingPath (a polygon) is not converted");

  Json::Value layer(Json::objectValue);
  layer["qid"] = qid;
  layer["layer_type"] = "image";
  layer["symbol"] = symbol;
  layer["x"] = DaliJson::Number(itsPage.X(corner.X()) - theGroup.x);
  layer["y"] = DaliJson::Number(itsPage.Y(corner.Y()) - theGroup.y);
  layer["width"] = DaliJson::Number(right - left);
  layer["height"] = DaliJson::Number(top - bottom);
  if (rotate != 0)
    layer["rotate"] = DaliJson::Number(rotate);
  if (!theImage->itsClippingRect.IsEmpty())
  {
    // page coordinates, not scaled (NFmiPsWriting::WriteEPSConcatClipping)
    const NFmiRect& clip = theImage->itsClippingRect;
    Json::Value c(Json::objectValue);
    c["x"] = DaliJson::Number(itsPage.X(clip.Left()) - theGroup.x);
    c["y"] = DaliJson::Number(itsPage.Y(clip.Bottom()) - theGroup.y);
    c["width"] = DaliJson::Number(clip.Width());
    c["height"] = DaliJson::Number(clip.Height());
    layer["clip"] = c;
  }
  if (file.find("YYYYMMDDHH") != std::string::npos)
    notes.push_back("Time stamped image file");

  std::ostringstream line;
  line << kind << "\t" << symbol << "\t" << DaliJson::Latin1ToUtf8(file) << "\t";
  if (found)
    line << box[0] << " " << box[1] << " " << box[2] << " " << box[3];
  itsAssets.insert(line.str());

  theBlock.layers.append(layer);
  ++itsLayerCount;
  for (const auto& note : notes)
    theBlock.notes.push_back(qid + ": " + note);
}

// ----------------------------------------------------------------------
/*!
 * Live partials (partials.json of the private converter data, written by the converter
 * tool partials.py): the EPS a production script writes is drawn from data by a Dali
 * view. The view file (customer layers/<view>.json: producer, projection with its own size,
 * layers) is included with refs/json:, the page view gets the image transform of the EPS.
 */
// ----------------------------------------------------------------------

const Json::Value& NFmiDaliWriter::Contours()
{
  if (!itsContoursRead)
  {
    itsContoursRead = true;
    std::error_code ec;
    const std::string file = itsDataDir + "/contourmaps.json";
    if (std::filesystem::exists(file, ec))
      itsContours = DaliJson::ReadFile(file);
    const std::string areas = itsDataDir + "/areas.json";
    if (std::filesystem::exists(areas, ec))
      itsAreas = DaliJson::ReadFile(areas);
  }
  return itsContours;
}

// ----------------------------------------------------------------------
/*!
 * A live partial as a weathermap block with one contour entry: the contour layers, the area, the isobands include
 * files and the smoothing come from data/converter/contourmaps.json and areas.json; the block
 * has the size of the partial and the image transform of the EPS. The page space clip of the
 * image is a group around the block.
 */
// ----------------------------------------------------------------------

void NFmiDaliWriter::AddContourMap(Block& theBlock,
                                   const std::string& theKey,
                                   const std::string& theQid,
                                   const Json::Value& theAt,
                                   const std::string& theTransform,
                                   double theXsize,
                                   double theYsize,
                                   NFmiPressImage* theImage)
{
  const Json::Value& spec = Contours()[theKey];
  const std::string area = spec["area"].asString();
  if (!itsAreas.isMember(area))
    throw std::runtime_error("area `" + area + "` of the contour map `" + theKey +
                             "` is not in areas.json");
  itsExtraFiles["areas/" + area + ".json"] = itsAreas[area];

  Json::Value map(Json::objectValue);
  map["qid"] = theQid;
  map["layer_type"] = "weathermap";
  map["width"] = DaliJson::Number(theXsize);
  map["height"] = DaliJson::Number(theYsize);
  map["clip"] = false;
  map["attributes"]["transform"] = theTransform;
  map["area"] = area;

  Json::Value contour(Json::objectValue);
  contour["qid"] = "contour";
  contour["parameter"] = spec["parameter"];
  contour["producer"] = spec["producer"];
  if (!theAt.isNull())
    contour["at"] = theAt;
  if (spec.isMember("isobands"))
  {
    itsExtraFiles["layers/isobands/converted/" + theKey + ".json"] = spec["isobands"];
    contour["isobands"] = "json:isobands/converted/" + theKey + ".json";
  }
  if (spec.isMember("isolines"))
  {
    itsExtraFiles["layers/isolines/converted/" + theKey + ".json"] = spec["isolines"];
    contour["isolines"] = "json:isolines/converted/" + theKey + ".json";
  }
  for (const char* name : {"isoband_attributes", "isoline_attributes", "labels", "time_aggregate",
                           "smoothing"})
    if (spec.isMember(name))
      contour[name] = spec[name];
  map["contours"] = Json::Value(Json::arrayValue);
  map["contours"].append(contour);

  Json::Value layer = map;
  if (!theImage->itsClippingRect.IsEmpty())
  {
    // page coordinates, not scaled (NFmiPsWriting::WriteEPSConcatClipping); the clip path is
    // outside the transform of the map, in the coordinates of the block group
    const NFmiRect& clip = theImage->itsClippingRect;
    const std::string id = theQid + "_clip";
    Json::Value rect(Json::objectValue);
    rect["layer_type"] = "tag";
    rect["tag"] = "rect";
    rect["attributes"]["x"] = DaliJson::FormatNumber(itsPage.X(clip.Left()) - theBlock.x);
    rect["attributes"]["y"] = DaliJson::FormatNumber(itsPage.Y(clip.Bottom()) - theBlock.y);
    rect["attributes"]["width"] = DaliJson::FormatNumber(clip.Width());
    rect["attributes"]["height"] = DaliJson::FormatNumber(clip.Height());
    Json::Value path(Json::objectValue);
    path["layer_type"] = "tag";
    path["tag"] = "clipPath";
    path["attributes"]["id"] = id;
    path["layers"] = Json::Value(Json::arrayValue);
    path["layers"].append(rect);
    itsDefsLayers.append(path);

    layer = Json::Value(Json::objectValue);
    layer["qid"] = theQid + "_clip_group";
    layer["layer_type"] = "group";
    layer["attributes"]["clip-path"] = "url(#" + id + ")";
    layer["layers"] = Json::Value(Json::arrayValue);
    layer["layers"].append(map);
  }
  theBlock.layers.append(layer);
  ++itsLayerCount;
}

const Json::Value& NFmiDaliWriter::Partials()
{
  if (!itsPartialsRead)
  {
    itsPartialsRead = true;
    const std::string file = itsDataDir + "/partials.json";
    std::error_code ec;
    if (std::filesystem::exists(file, ec))
      itsPartials = DaliJson::ReadFile(file);
    else
      itsNotes.push_back("`" + file + "` not found: live partials are converted as images");
  }
  return itsPartials;
}

namespace
{
// A transform coefficient: the scale needs more digits than the two decimals of coordinates
std::string Coefficient(double theValue)
{
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "%.6f", theValue);
  std::string s = buffer;
  while (!s.empty() && s.back() == '0')
    s.pop_back();
  if (!s.empty() && s.back() == '.')
    s.pop_back();
  if (s == "-0")
    s = "0";
  return s;
}

// Days from the date theFrom to the date theTo
long DayDifference(int y1, int m1, int d1, int y2, int m2, int d2)
{
  auto days = [](int y, int m, int d)
  {
    // days from civil (Howard Hinnant)
    y -= (m <= 2 ? 1 : 0);
    const long era = (y >= 0 ? y : y - 399) / 400;
    const long yoe = y - era * 400;
    const long doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const long doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe;
  };
  return days(y2, m2, d2) - days(y1, m1, d1);
}
}  // namespace

bool NFmiDaliWriter::AddPartialView(Block& theBlock,
                                    NFmiPressImage* theImage,
                                    const NFmiRectScale& theScale,
                                    const std::string& theStem,
                                    const std::string& theQid)
{
  const auto& partials = Partials();
  Json::Value entry;
  Json::Value at;
  std::string timeNote;
  if (partials["views"].isMember(theStem))
  {
    entry = partials["views"][theStem];
    at = entry["at"];
  }
  else
  {
    // A time stamped copy YYYYMMDDHHMI_<name> (FileWithTimeStamp): the stamp is the first plot
    // time of the product (it follows the day shift), counted from the conversion day
    static const std::regex stamped(R"(^(\d{4})(\d\d)(\d\d)(\d\d)\d\d_(.+)$)");
    std::smatch m;
    if (!std::regex_match(theStem, m, stamped) || !partials["stamped"].isMember(m[5].str()))
      return false;
    entry = partials["stamped"][m[5].str()];
    const NFmiTime now;
    at = Json::Value(Json::objectValue);
    at["day"] = static_cast<Json::Int>(DayDifference(now.GetYear(),
                                                     now.GetMonth(),
                                                     now.GetDay(),
                                                     std::stoi(m[1].str()),
                                                     std::stoi(m[2].str()),
                                                     std::stoi(m[3].str())));
    at["hour"] = std::stoi(m[4].str());
    at["localtime"] = "utc";
    timeNote = " (time from the file name stamp, counted from the conversion day)";
  }

  const std::string view = entry["view"].asString();
  const double xsize = entry["xsize"].asDouble();
  const double ysize = entry["ysize"].asDouble();
  if (view.empty() || xsize <= 0 || ysize <= 0)
    return false;
  const std::string key = view.substr(view.rfind('/') + 1);

  // View pixel (px, py) -> EPS point (px, ysize - py) -> page (the image scale and rotation) ->
  // Dali page coordinates: an affine map, written as translate/scale or matrix
  const double angle = theImage->itsRotatingAngle * std::acos(-1.0) / 180;
  const NFmiPoint r = theScale.Scale(theImage->itsRotatingPoint);
  auto map = [&](double px, double py)
  {
    NFmiPoint p = theScale.Scale(NFmiPoint(px, ysize - py));
    if (theImage->itsRotatingAngle != 0)
    {
      const double dx = p.X() - r.X();
      const double dy = p.Y() - r.Y();
      p = NFmiPoint(r.X() + dx * std::cos(angle) - dy * std::sin(angle),
                    r.Y() + dx * std::sin(angle) + dy * std::cos(angle));
    }
    return NFmiPoint(itsPage.X(p.X()), itsPage.Y(p.Y()));
  };
  const NFmiPoint p0 = map(0, 0);
  const NFmiPoint px = map(xsize, 0);
  const NFmiPoint py = map(0, ysize);
  const double a = (px.X() - p0.X()) / xsize;
  const double b = (px.Y() - p0.Y()) / xsize;
  const double c = (py.X() - p0.X()) / ysize;
  const double d = (py.Y() - p0.Y()) / ysize;
  std::string transform;
  if (std::fabs(b) < 1e-9 && std::fabs(c) < 1e-9)
    transform = DaliJson::Translate(p0.X(), p0.Y()) + " scale(" + Coefficient(a) + "," +
                Coefficient(d) + ")";
  else
    transform = "matrix(" + Coefficient(a) + "," + Coefficient(b) + "," + Coefficient(c) + "," +
                Coefficient(d) + "," + Coefficient(p0.X()) + "," + Coefficient(p0.Y()) + ")";
  if (a < 0 || d < 0)
    theBlock.notes.push_back(theQid + ": the partial is mirrored by its scaling points");
  if (theImage->itsRotatingAngle != 0 && theImage->fRotBeforeScale &&
      std::fabs(theScale.GetXScaling() - theScale.GetYScaling()) > 1e-9)
    theBlock.notes.push_back(theQid +
                             ": RotateFirst with unequal x/y scaling is converted as scale, "
                             "then rotation");
  if (theImage->itsShear != 0)
    theBlock.notes.push_back(theQid + ": Shear is not converted");
  if (!theImage->itsClippingPoints.empty())
    theBlock.notes.push_back(theQid + ": ClippingPath (a polygon) is not converted");

  if (Contours().isMember(key))
  {
    // a contourmap block in the group of the object (group coordinates: the partial's
    // placement is in page coordinates, the group is translated by the block origin)
    std::string t = transform;
    if (theBlock.x != 0 || theBlock.y != 0)
    {
      // shift the translation part of the matrix by the group origin
      const auto open = t.find('(');
      std::vector<double> c;
      std::stringstream in(t.substr(open + 1, t.rfind(')') - open - 1));
      std::string item;
      while (std::getline(in, item, ','))
        c.push_back(std::stod(item));
      if (t.rfind("matrix", 0) == 0 && c.size() == 6)
        t = "matrix(" + Coefficient(c[0]) + "," + Coefficient(c[1]) + "," + Coefficient(c[2]) +
            "," + Coefficient(c[3]) + "," + Coefficient(c[4] - theBlock.x) + "," +
            Coefficient(c[5] - theBlock.y) + ")";
      else if (t.rfind("translate", 0) == 0 && c.size() == 2)
      {
        const auto sc = t.find("scale");
        t = DaliJson::Translate(c[0] - theBlock.x, c[1] - theBlock.y) +
            (sc == std::string::npos ? "" : " " + t.substr(sc));
      }
    }
    AddContourMap(theBlock, key, theQid, at, t, xsize, ysize, theImage);
    theBlock.notes.push_back(theQid + ": live partial `" + theStem +
                             "` drawn from data by a contourmap block" + timeNote);
    return true;
  }
  itsRefs[key] = "json:" + view + ".json";

  Json::Value inner(Json::objectValue);
  inner["qid"] = theQid + "_map";
  inner["layer_type"] = "tag";
  inner["tag"] = "g";
  inner["attributes"]["transform"] = transform;
  inner["layers"] = "ref:refs." + key + ".layers";

  // the block conditions: the first on the view, the others on nested groups
  const auto conditions = DaliConditionJson(theBlock.conditions);
  for (std::size_t i = conditions.size(); i > 1; i--)
  {
    Json::Value group(Json::objectValue);
    group["layer_type"] = "tag";
    group["tag"] = "g";
    group["qid"] = theQid + "_condition_" + std::to_string(i - 1);
    group["condition"] = conditions[i - 1];
    group["layers"] = Json::Value(Json::arrayValue);
    group["layers"].append(inner);
    inner = group;
  }

  Json::Value v(Json::objectValue);
  v["qid"] = theQid;
  if (!conditions.empty())
    v["condition"] = conditions.front();
  v["at"] = at;
  v["producer"] = "ref:refs." + key + ".producer";
  v["projection"] = "ref:refs." + key + ".projection";
  if (!theImage->itsClippingRect.IsEmpty())
  {
    // page coordinates, not scaled (NFmiPsWriting::WriteEPSConcatClipping); the clip path is on
    // the view, outside the transform of the map
    const NFmiRect& clip = theImage->itsClippingRect;
    const std::string id = theQid + "_clip";
    Json::Value rect(Json::objectValue);
    rect["layer_type"] = "tag";
    rect["tag"] = "rect";
    rect["attributes"]["x"] = DaliJson::FormatNumber(itsPage.X(clip.Left()));
    rect["attributes"]["y"] = DaliJson::FormatNumber(itsPage.Y(clip.Bottom()));
    rect["attributes"]["width"] = DaliJson::FormatNumber(clip.Width());
    rect["attributes"]["height"] = DaliJson::FormatNumber(clip.Height());
    Json::Value path(Json::objectValue);
    path["layer_type"] = "tag";
    path["tag"] = "clipPath";
    path["attributes"]["id"] = id;
    path["layers"] = Json::Value(Json::arrayValue);
    path["layers"].append(rect);
    itsDefsLayers.append(path);
    v["attributes"]["clip-path"] = "url(#" + id + ")";
  }
  v["layers"] = Json::Value(Json::arrayValue);
  v["layers"].append(inner);

  theBlock.views.emplace_back(theBlock.layers.size(), v);
  ++itsLayerCount;
  theBlock.notes.push_back(theQid + ": live partial `" + theStem +
                           "` drawn from data by the view `" + view + "` at the image rectangle" +
                           timeNote);
  return true;
}

// ----------------------------------------------------------------------
/*!
 * #FixedSymbol: the symbol's definition box (symbolikoko.txt or Scale) is mapped onto the
 * scaled place +- size/2 (NFmiPsSymbol::WritePS, NFmiPsWriting::WritePSConcat); the artwork
 * keeps its own coordinates inside that mapping
 */
// ----------------------------------------------------------------------

void NFmiDaliWriter::AddSymbol(Block& theBlock,
                               const Group& theGroup,
                               NFmiPsSymbol* theSymbol,
                               const NFmiRectScale& theScale,
                               const NFmiPoint& thePlace)
{
  const NFmiPoint p = theSymbol->fScaleNotPlace ? thePlace : theScale.Scale(thePlace);
  const NFmiPoint scaling = theScale.GetScaling();
  const double w = theSymbol->itsRectSize.X() * scaling.X();
  const double h = theSymbol->itsRectSize.Y() * scaling.Y();
  const NFmiRect abs(p.X() - w / 2, p.Y() + h / 2, p.X() + w / 2, p.Y() - h / 2);
  const NFmiRect end = abs.ToAbs(theSymbol->itsRelArea);
  const NFmiRect start = theSymbol->itsWriteScale.GetStartScales();

  const std::string home = NFmiSettings::Optional<std::string>("press::path", "");
  std::string set = Str(theSymbol->itsOrigDir);
  const std::string prefix = home + "/symbols/";
  if (set.rfind(prefix, 0) == 0)
    set = set.substr(prefix.size());
  const std::string name = Str(theSymbol->itsSymbol);
  // an image needs a viewBox, a cell symbol none: own names for the two conversions
  const std::string symbol = DaliJson::Latin1ToUtf8("converted/images/" + set + "/" + name);

  // The artwork box (%%BoundingBox of the .ai, the viewBox of the converted symbol) through
  // the definition box -> drawing box mapping
  const std::string file = Str(theSymbol->itsOrigDir) + "/" + name + ".ai";
  double box[4] = {start.Left(), start.Top(), start.Right(), start.Bottom()};
  const bool found = ReadBoundingBox(file, box);
  const NFmiRectScale mapping(start, end);
  const NFmiPoint c1 = mapping.Scale(NFmiPoint(box[0], box[1]));
  const NFmiPoint c2 = mapping.Scale(NFmiPoint(box[2], box[3]));

  const std::string qid = theGroup.qid + "_symbol";
  if (!NFmiFileSystem::FileExists(file))
  {
    // qdpress draws nothing ("Short symbol not found")
    theBlock.notes.push_back(qid + ": symbol `" + DaliJson::Latin1ToUtf8(file) +
                             "` not found (qdpress draws nothing), not converted");
    return;
  }
  if (!found)
    theBlock.notes.push_back(qid + ": symbol `" + DaliJson::Latin1ToUtf8(file) +
                             "` has no %%BoundingBox: its definition box is used");
  Json::Value layer(Json::objectValue);
  layer["qid"] = qid;
  layer["layer_type"] = "image";
  layer["symbol"] = symbol;
  layer["x"] = DaliJson::Number(itsPage.X(std::min(c1.X(), c2.X())) - theGroup.x);
  layer["y"] = DaliJson::Number(itsPage.Y(std::max(c1.Y(), c2.Y())) - theGroup.y);
  layer["width"] = DaliJson::Number(std::fabs(c2.X() - c1.X()));
  layer["height"] = DaliJson::Number(std::fabs(c2.Y() - c1.Y()));

  std::ostringstream line;
  line << "ai\t" << symbol << "\t" << DaliJson::Latin1ToUtf8(file) << "\t";
  if (found)
    line << box[0] << " " << box[1] << " " << box[2] << " " << box[3];
  itsAssets.insert(line.str());

  theBlock.layers.append(layer);
  ++itsLayerCount;
}

// ----------------------------------------------------------------------
/*!
 * Background: <cnfpath>/<product>/<name>.eps through the product scale
 * (NFmiPressProduct::WritePS, NFmiWriteEPSConcat)
 */
// ----------------------------------------------------------------------

void NFmiDaliWriter::AddBackground(Block& theBlock, const Group& theGroup, std::size_t theIndex)
{
  auto names = ListItems(itsProduct.itsEpsFileNames);
  if (theIndex >= names.size())
  {
    theBlock.notes.push_back("Background file name not found");
    return;
  }
  const std::string name = Str(*static_cast<NFmiString*>(names[theIndex]));
  std::string cnf = Str(itsProduct.getCnfPath());
  if (cnf.empty())
    cnf = NFmiSettings::Optional<std::string>("press::cnfpath", "");
  std::string product = Str(itsProduct.getProductName());
  if (product.empty())
    product = NFmiSettings::Optional<std::string>("press::product", itsProductName);
  std::string file = cnf + "/" + product + "/" + name + ".eps";
  if (!itsProduct.fMapIsEps)
    theBlock.notes.push_back("The background is plain PostScript (not EPS)");

  const std::string qid = theGroup.qid + "_image";
  double box[4] = {0, 0, 0, 0};
  std::string kind;
  const bool found = EpsBoundingBox(file, box);
  const std::string symbol = EpsSymbol(file, kind);
  if (!found)
  {
    theBlock.notes.push_back(qid + ": background `" + DaliJson::Latin1ToUtf8(file) +
                             "` not found, not converted");
    itsAssets.insert(kind + "\t" + symbol + "\t" + DaliJson::Latin1ToUtf8(file) + "\t");
    return;
  }
  const NFmiPoint c1 = itsProduct.itsScale.Scale(NFmiPoint(box[0], box[1]));
  const NFmiPoint c2 = itsProduct.itsScale.Scale(NFmiPoint(box[2], box[3]));

  Json::Value layer(Json::objectValue);
  layer["qid"] = qid;
  layer["layer_type"] = "image";
  layer["symbol"] = symbol;
  layer["x"] = DaliJson::Number(itsPage.X(std::min(c1.X(), c2.X())) - theGroup.x);
  layer["y"] = DaliJson::Number(itsPage.Y(std::max(c1.Y(), c2.Y())) - theGroup.y);
  layer["width"] = DaliJson::Number(std::fabs(c2.X() - c1.X()));
  layer["height"] = DaliJson::Number(std::fabs(c2.Y() - c1.Y()));
  if (!itsProduct.itsClippingRect.IsEmpty())
  {
    const NFmiRect& clip = itsProduct.itsClippingRect;
    Json::Value c(Json::objectValue);
    c["x"] = DaliJson::Number(itsPage.X(clip.Left()) - theGroup.x);
    c["y"] = DaliJson::Number(itsPage.Y(clip.Bottom()) - theGroup.y);
    c["width"] = DaliJson::Number(clip.Width());
    c["height"] = DaliJson::Number(clip.Height());
    layer["clip"] = c;
  }

  std::ostringstream line;
  line << kind << "\t" << symbol << "\t" << DaliJson::Latin1ToUtf8(file) << "\t" << box[0] << " "
       << box[1] << " " << box[2] << " " << box[3];
  itsAssets.insert(line.str());

  theBlock.layers.append(layer);
  ++itsLayerCount;
}

// ======================================================================
