// ======================================================================
/*!
 * \file
 * \brief Folding of repeated layers into `repeat` layers (qdpress -J converter)
 *
 * Sibling layers (or runs of a few sibling layers) that are copies of each other, apart from a
 * time step, a page offset and a few leaf values, become one `repeat` layer of the Dali press
 * layers (docs/press-layers.md 8.9 of smartmet-plugin-wms): its `layers` are the first copy, the
 * times of the copies are written as generators, the offsets as a grid (or per copy x/y), the
 * differing leaves as `set` overrides. The time shift of the plugin is reproduced here, so a fold
 * is made only if every copy is exactly what the plugin makes of the first one.
 */
// ======================================================================

#include "DaliBlocks.h"
#include <cmath>
#include <optional>
#include <set>
#include <sstream>

namespace DaliBlocks
{
namespace
{
const std::size_t MaxPeriod = 16;  // the most layers in one copy
const std::size_t MaxVarying = 3;  // the most leaves set per copy
const double Tol = 0.005;          // position tolerance in points
const std::string Mark = "\x01pos";
const std::string QidMark = "\x01qid";

bool Has(const Json::Value& theJson, const char* theKey, Json::ValueType theType)
{
  return theJson.isObject() && theJson.isMember(theKey) && theJson[theKey].type() == theType;
}

std::string KindOf(const Json::Value& theLayer)
{
  if (!theLayer.isObject())
    return {};
  return theLayer.get("layer_type", "tag").asString();
}

int FloorDiv(long theValue, int theDivisor)
{
  long q = theValue / theDivisor;
  if (theValue % theDivisor != 0 && ((theValue < 0) != (theDivisor < 0)))
    --q;
  return static_cast<int>(q);
}

// ----------------------------------------------------------------------
// times (the rules of the plugin, Repeat.cpp)
// ----------------------------------------------------------------------

struct Time
{
  int day = 0;
  int hour = 12;
  std::string zone;  // "utc", "product" or "tz:<name>"
};

int IntKey(const Json::Value& theJson, const char* theKey, int theDefault)
{
  if (Has(theJson, theKey, Json::intValue) || Has(theJson, theKey, Json::uintValue))
    return theJson[theKey].asInt();
  return theDefault;
}

// The plugin writes both keys; here a key the layer did not have is left out when the shifted
// value is its default, so that the copies of the converter compare equal
void ShiftDayHour(Json::Value& theJson, int theHours)
{
  const bool had_day = theJson.isMember("day");
  const bool had_hour = theJson.isMember("hour");
  const long total = 24L * IntKey(theJson, "day", 0) + IntKey(theJson, "hour", 12) + theHours;
  const int day = FloorDiv(total, 24);
  const int hour = static_cast<int>(total - 24L * day);
  if (had_day || day != 0)
    theJson["day"] = day;
  if (had_hour || hour != 12)
    theJson["hour"] = hour;
}

void ShiftAt(Json::Value& theAt, int theHours)
{
  if (!theAt.isObject())
    return;
  if (Has(theAt, "latest", Json::booleanValue) && theAt["latest"].asBool())
    return;
  ShiftDayHour(theAt, theHours);
}

void ShiftTableTimes(Json::Value& theTimes, int theHours)
{
  if (!Has(theTimes, "days", Json::arrayValue))
    return;
  auto& days = theTimes["days"];
  if (theHours % 24 == 0 && !theTimes.isMember("hours"))
  {
    for (auto& d : days)
      if (d.isInt())
        d = d.asInt() + theHours / 24;
    return;
  }
  const int hour = IntKey(theTimes, "hour", 12);
  const bool has_hours = Has(theTimes, "hours", Json::arrayValue);
  Json::Value new_days(Json::arrayValue);
  Json::Value new_hours(Json::arrayValue);
  for (Json::ArrayIndex i = 0; i < days.size(); i++)
  {
    if (!days[i].isInt())
      return;
    int h = hour;
    if (has_hours)
    {
      if (i >= theTimes["hours"].size() || !theTimes["hours"][i].isInt())
        return;
      h = theTimes["hours"][i].asInt();
    }
    const long total = 24L * days[i].asInt() + h + theHours;
    const int day = FloorDiv(total, 24);
    new_days.append(day);
    new_hours.append(static_cast<int>(total - 24L * day));
  }
  theTimes["days"] = new_days;
  theTimes.removeMember("hour");
  theTimes["hours"] = new_hours;
}

void ShiftPeriod(Json::Value& thePeriod, int theDays)
{
  if (!thePeriod.isObject() || theDays == 0)
    return;
  if (Has(thePeriod, "from", Json::objectValue))
    thePeriod["from"]["day"] = IntKey(thePeriod["from"], "day", 0) + theDays;
  if (Has(thePeriod, "to", Json::objectValue))
    thePeriod["to"]["day"] = IntKey(thePeriod["to"], "day", 0) + theDays;
  else if (!thePeriod.isMember("to"))
  {
    Json::Value to(Json::objectValue);
    to["day"] = theDays;
    thePeriod["to"] = to;
  }
}

// A weathermap times entry with a time of its own (else only dx/dy: the block's at)
bool TimeEntry(const Json::Value& theEntry)
{
  if (!theEntry.isObject())
    return false;
  for (const char* key : {"at", "day", "hour", "localtime", "on", "latest"})
    if (theEntry.isMember(key))
      return true;
  return false;
}

// False if the layer has something the plugin would not shift as the converter expects (an
// absolute time, a repeat)
bool ShiftLayer(Json::Value& theLayer, int theHours, int theDays)
{
  if (!theLayer.isObject())
    return true;
  const auto type = KindOf(theLayer);
  if (type == "repeat")
    return false;
  if (theLayer.isMember("time") && theHours != 0)
    return false;
  // The plugin writes the default times out before the shift (a key left out here when it keeps
  // its default value, as in ShiftDayHour)
  if ((type == "pointgrid" || type == "extreme" || type == "centres") &&
      !theLayer.isMember("at") && theHours != 0)
    theLayer["at"] = Json::Value(Json::objectValue);
  if (type == "weathermap" && !theLayer.isMember("at") && theLayer.isMember("towns") &&
      theHours != 0)
  {
    bool own_times = false;
    if (Has(theLayer, "times", Json::arrayValue))
      for (const auto& entry : theLayer["times"])
        own_times = own_times || TimeEntry(entry);
    if (!own_times)
    {
      if (Has(theLayer, "contours", Json::arrayValue))
        for (const auto& entry : theLayer["contours"])
          if (entry.isObject() && !entry.isMember("at") && !entry.isMember("time"))
            return false;  // the plugin throws
      theLayer["at"] = Json::Value(Json::objectValue);
    }
  }
  if (Has(theLayer, "condition", Json::objectValue) &&
      Has(theLayer["condition"], "data", Json::objectValue))
  {
    auto& data = theLayer["condition"]["data"];
    if (data.isMember("day") && data.isMember("hour"))
      ShiftDayHour(data, theHours);
  }
  if (theLayer.isMember("at"))
    ShiftAt(theLayer["at"], theHours);
  if (type == "timetext")
  {
    const int day = IntKey(theLayer, "day", 0);
    const int hour = IntKey(theLayer, "hour", 12);
    if (Has(theLayer, "second", Json::objectValue))
    {
      auto& second = theLayer["second"];
      second["day"] = IntKey(second, "day", day);
      second["hour"] = IntKey(second, "hour", hour);
      ShiftDayHour(second, theHours);
    }
    ShiftDayHour(theLayer, theHours);
  }
  else if (type == "table")
  {
    if (theLayer.isMember("times"))
      ShiftTableTimes(theLayer["times"], theHours);
  }
  else if (type == "chart")
  {
    if (theLayer.isMember("period"))
      ShiftPeriod(theLayer["period"], theDays);
    else if (theDays != 0)
    {
      Json::Value period(Json::objectValue);
      period["from"] = "month_start";
      ShiftPeriod(period, theDays);
      theLayer["period"] = period;
    }
  }
  else if (type == "weathermap")
  {
    if (Has(theLayer, "times", Json::arrayValue))
      for (auto& entry : theLayer["times"])
      {
        if (!entry.isObject())
          continue;
        if (entry.isMember("at"))
          ShiftAt(entry["at"], theHours);
        else if (TimeEntry(entry))
          ShiftAt(entry, theHours);
      }
    if (Has(theLayer, "contours", Json::arrayValue))
      for (auto& entry : theLayer["contours"])
      {
        if (!entry.isObject())
          continue;
        if (entry.isMember("time") && theHours != 0)
          return false;
        if (entry.isMember("at"))
          ShiftAt(entry["at"], theHours);
      }
  }
  if (Has(theLayer, "layers", Json::arrayValue))
    for (auto& layer : theLayer["layers"])
      if (!ShiftLayer(layer, theHours, theDays))
        return false;
  return true;
}

std::string LocalZone(const Json::Value& theJson)
{
  if (Has(theJson, "localtime", Json::stringValue))
    return theJson["localtime"].asString();
  return "product";
}

std::string HourZone(const Json::Value& theJson)
{
  if (Has(theJson, "hour_tz", Json::stringValue))
    return "tz:" + theJson["hour_tz"].asString();
  return "product";
}

std::optional<Time> AtTime(const Json::Value& theAt)
{
  if (!theAt.isObject() || (!theAt.isMember("day") && !theAt.isMember("hour")))
    return {};
  if (Has(theAt, "latest", Json::booleanValue) && theAt["latest"].asBool())
    return {};
  return Time{IntKey(theAt, "day", 0), IntKey(theAt, "hour", 12), LocalZone(theAt)};
}

// The first relative time of the layer, in the order of the shift
std::optional<Time> PrimaryTime(const Json::Value& theLayer)
{
  if (!theLayer.isObject())
    return {};
  const auto type = KindOf(theLayer);
  if (theLayer.isMember("at"))
    if (auto t = AtTime(theLayer["at"]))
      return t;
  if (type == "timetext" && (theLayer.isMember("day") || theLayer.isMember("hour")))
    return Time{IntKey(theLayer, "day", 0), IntKey(theLayer, "hour", 12), HourZone(theLayer)};
  if (type == "table" && Has(theLayer, "times", Json::objectValue))
  {
    const auto& times = theLayer["times"];
    if (Has(times, "days", Json::arrayValue) && !times["days"].empty() && times["days"][0].isInt())
    {
      int hour = IntKey(times, "hour", 12);
      if (Has(times, "hours", Json::arrayValue) && !times["hours"].empty())
        hour = times["hours"][0].asInt();
      return Time{times["days"][0].asInt(), hour, LocalZone(times)};
    }
  }
  if (type == "weathermap")
  {
    if (Has(theLayer, "times", Json::arrayValue) && !theLayer["times"].empty())
    {
      const auto& entry = theLayer["times"][0];
      if (auto t = AtTime(entry.isMember("at") ? entry["at"] : entry))
        return t;
    }
    if (Has(theLayer, "contours", Json::arrayValue))
      for (const auto& entry : theLayer["contours"])
        if (entry.isObject() && entry.isMember("at"))
          if (auto t = AtTime(entry["at"]))
            return t;
  }
  if (Has(theLayer, "condition", Json::objectValue) &&
      Has(theLayer["condition"], "data", Json::objectValue))
  {
    const auto& data = theLayer["condition"]["data"];
    if (data.isMember("day") && data.isMember("hour"))
      return Time{IntKey(data, "day", 0), IntKey(data, "hour", 12), HourZone(data)};
  }
  if (Has(theLayer, "layers", Json::arrayValue))
    for (const auto& layer : theLayer["layers"])
      if (auto t = PrimaryTime(layer))
        return t;
  return {};
}

// ----------------------------------------------------------------------
// positions
// ----------------------------------------------------------------------

struct Rect
{
  double x, y, w, h;
};
using Clips = std::map<std::string, Rect>;

bool NumberText(const Json::Value& theJson, double& theValue)
{
  if (theJson.isNumeric())
  {
    theValue = theJson.asDouble();
    return true;
  }
  if (!theJson.isString())
    return false;
  const auto s = theJson.asString();
  if (s.empty())
    return false;
  char* end = nullptr;
  theValue = std::strtod(s.c_str(), &end);
  return end != nullptr && *end == '\0';
}

std::string Num(double theValue)
{
  std::ostringstream out;
  out.precision(10);
  out << (std::fabs(theValue) < 1e-9 ? 0.0 : theValue);
  return out.str();
}

struct Positions
{
  std::vector<std::pair<double, double>> points;  // the absolute positions, in order
  bool ok = true;
  // content in the coordinates of the repeat that does not move with a translation: projected
  // places and maps, isoline labels, path data; a copy with such content cannot be moved
  bool fixed = false;
};

// Replace the pair (x, y) of keys of an object (numbers or number texts) by marks
bool TakePair(Json::Value& theJson,
              Positions& thePositions,
              const char* theX = "x",
              const char* theY = "y")
{
  if (!theJson.isObject())
    return false;
  double x = 0;
  double y = 0;
  const bool hx = theJson.isMember(theX) && NumberText(theJson[theX], x);
  const bool hy = theJson.isMember(theY) && NumberText(theJson[theY], y);
  if (!hx && !hy)
    return false;
  thePositions.points.emplace_back(x, y);
  if (hx)
    theJson[theX] = Mark;
  if (hy)
    theJson[theY] = Mark;
  return true;
}

// The positions of the SVG attributes of a tag: x/y, cx/cy, x1/y1, x2/y2; path data is fixed
bool TakeTagAttributes(Json::Value& theAttributes, Positions& thePositions)
{
  bool any = false;
  any = TakePair(theAttributes, thePositions) || any;
  any = TakePair(theAttributes, thePositions, "cx", "cy") || any;
  any = TakePair(theAttributes, thePositions, "x1", "y1") || any;
  any = TakePair(theAttributes, thePositions, "x2", "y2") || any;
  if (theAttributes.isMember("d") || theAttributes.isMember("points"))
    thePositions.fixed = true;
  return any;
}

// "translate(a,b) rest": the pair and the rest
bool TakeTranslate(Json::Value& theAttributes, Positions& thePositions)
{
  if (!Has(theAttributes, "transform", Json::stringValue))
    return false;
  const auto s = theAttributes["transform"].asString();
  if (s.rfind("matrix(", 0) == 0)
  {
    // matrix(a,b,c,d,e,f): the translation e, f
    const auto close = s.find(')');
    if (close == std::string::npos)
      return false;
    std::vector<double> v;
    std::string args = s.substr(7, close - 7);
    for (auto& ch : args)
      if (ch == ',')
        ch = ' ';
    std::istringstream in(args);
    double d = 0;
    while (in >> d)
      v.push_back(d);
    if (v.size() != 6)
      return false;
    thePositions.points.emplace_back(v[4], v[5]);
    theAttributes["transform"] = Mark + "matrix " + Num(v[0]) + " " + Num(v[1]) + " " + Num(v[2]) +
                                 " " + Num(v[3]) + s.substr(close + 1);
    return true;
  }
  if (s.rfind("translate(", 0) != 0)
    return false;
  const auto close = s.find(')');
  if (close == std::string::npos)
    return false;
  const auto args = s.substr(10, close - 10);
  double a = 0;
  double b = 0;
  std::istringstream in(args);
  char sep = 0;
  in >> a;
  if (!in)
    return false;
  if (in >> sep)
  {
    if (sep != ',')
      in.putback(sep);
    if (!(in >> b))
      b = 0;
  }
  thePositions.points.emplace_back(a, b);
  theAttributes["transform"] = Mark + s.substr(close + 1);
  return true;
}

void MarkClip(Json::Value& theAttributes,
              bool theAbsolute,
              const Clips& theClips,
              Positions& thePositions)
{
  if (!Has(theAttributes, "clip-path", Json::stringValue))
    return;
  const auto s = theAttributes["clip-path"].asString();
  if (s.rfind("url(#", 0) != 0 || s.back() != ')')
    return;
  const auto id = s.substr(5, s.size() - 6);
  const auto it = theClips.find(id);
  if (it == theClips.end())
    return;  // compared as is
  const auto& r = it->second;
  if (theAbsolute)
  {
    thePositions.points.emplace_back(r.x, r.y);
    theAttributes["clip-path"] = Mark + "clip " + Num(r.w) + " " + Num(r.h);
  }
  else
    theAttributes["clip-path"] =
        "\x01"
        "clip " +
        Num(r.x) + " " + Num(r.y) + " " + Num(r.w) + " " + Num(r.h);
}

// Mark the positions of a layer that move with the copy (theAbsolute: the layer is in the
// coordinates of the repeat) and the qids
void MarkLayer(Json::Value& theLayer,
               bool theAbsolute,
               const Clips& theClips,
               Positions& thePositions)
{
  if (!theLayer.isObject())
    return;
  const auto type = KindOf(theLayer);
  if (theLayer.isMember("qid"))
    theLayer["qid"] = QidMark;

  bool own = false;         // the layer translates its content
  bool translated = false;  // its own element is transformed (clip-path relative)
  if (theAbsolute)
  {
    bool positioned = false;
    if (TakePair(theLayer, thePositions))
    {
      positioned = true;
      own = (type == "group" || type == "weathermap" || type == "superblock" || type == "table");
    }
    else if (Has(theLayer, "attributes", Json::objectValue) &&
             TakeTranslate(theLayer["attributes"], thePositions))
      positioned = own = translated = true;
    else if (type == "tag" && Has(theLayer, "attributes", Json::objectValue))
      TakeTagAttributes(theLayer["attributes"], thePositions);
    // Layers drawn through a projection in the coordinates of the repeat do not move with it
    static const std::set<std::string> movable = {"group", "tag", "timetext", "image",
                                                  "textblock", "table", "extreme", "chart",
                                                  "pointgrid"};
    if (!positioned && movable.count(type) == 0)
      thePositions.fixed = true;  // weathermap, superblock without x/y, centres, maps, ...
    if (own && (type == "group" || type == "weathermap" || type == "superblock"))
      translated = true;
    if (!own)
    {
      if (Has(theLayer, "tags", Json::arrayValue))
        for (auto& tag : theLayer["tags"])
          if (Has(tag, "attributes", Json::objectValue))
            TakeTagAttributes(tag["attributes"], thePositions);
      if (Has(theLayer, "locations", Json::arrayValue))
      {
        // Isoline labels are placed on the isolines near the place in the projection of the
        // layer: such places do not move with the copy
        const bool fixed =
            (Has(theLayer, "cells", Json::arrayValue) &&
             theLayer["cells"].toStyledString().find("\"isoline_label\"") != std::string::npos);
        if (fixed)
          thePositions.fixed = true;
        for (auto& location : theLayer["locations"])
        {
          // a place projected from longitude and latitude (also one with only dx/dy)
          if (!Has(location, "place", Json::objectValue) || !location["place"].isMember("x"))
            thePositions.fixed = true;
          if (Has(location, "place", Json::objectValue))
          {
            if (!fixed)
              TakePair(location["place"], thePositions);
            else
              for (const char* key : {"x", "y"})
                if (location["place"].isMember(key))
                  location["place"][key] = "\x01fixed " + location["place"][key].toStyledString();
          }
        }
      }
    }
    if (Has(theLayer, "clip", Json::objectValue))
      TakePair(theLayer["clip"], thePositions);
  }
  if (Has(theLayer, "attributes", Json::objectValue))
    MarkClip(theLayer["attributes"], theAbsolute && !translated, theClips, thePositions);
  if (Has(theLayer, "layers", Json::arrayValue))
    for (auto& layer : theLayer["layers"])
      MarkLayer(layer, theAbsolute && !own, theClips, thePositions);
}

// ----------------------------------------------------------------------
// comparison
// ----------------------------------------------------------------------

using Path = std::vector<std::string>;

bool ContainsMark(const Json::Value& theJson)
{
  if (theJson.isString())
    return !theJson.asString().empty() && theJson.asString()[0] == '\x01';
  return false;
}

// The differing leaves of a and b; false if they differ in structure
bool Diff(const Json::Value& a, const Json::Value& b, Path& thePath, std::vector<Path>& theOut)
{
  if (a.isObject() && b.isObject())
  {
    if (a.getMemberNames() != b.getMemberNames())
      return false;
    for (const auto& name : a.getMemberNames())
    {
      thePath.push_back(name);
      const bool ok = Diff(a[name], b[name], thePath, theOut);
      thePath.pop_back();
      if (!ok)
        return false;
    }
    return true;
  }
  if (a.isArray() && b.isArray())
  {
    if (a.size() != b.size())
      return false;
    for (Json::ArrayIndex i = 0; i < a.size(); i++)
    {
      thePath.push_back(std::to_string(i));
      const bool ok = Diff(a[i], b[i], thePath, theOut);
      thePath.pop_back();
      if (!ok)
        return false;
    }
    return true;
  }
  if (a.isObject() || a.isArray() || b.isObject() || b.isArray())
    return false;
  if (a == b)
    return true;
  // numbers of different JSON types (1 and 1.0)
  if (a.isNumeric() && b.isNumeric() && a.asDouble() == b.asDouble())
    return true;
  if (ContainsMark(a) || ContainsMark(b))
    return false;  // a position or a clip that does not move with the copy
  theOut.push_back(thePath);
  return true;
}

std::string Join(const Path& thePath)
{
  std::string out;
  for (const auto& p : thePath)
    out += (out.empty() ? "" : ".") + p;
  return out;
}

// The set key of a differing path of a copy (path from the block: <index>, key, ...): the qid of
// the deepest layer on the path and the rest of it. Empty if that layer has no qid or a key has
// a dot.
std::string SetKey(const Json::Value& theBlock, const Path& thePath)
{
  const Json::Value* layer = &theBlock[static_cast<Json::ArrayIndex>(std::stoul(thePath[0]))];
  std::size_t start = 1;
  const Json::Value* json = layer;
  for (std::size_t i = 1; i < thePath.size(); i++)
  {
    const auto& p = thePath[i];
    if (json->isArray())
      json = &(*json)[static_cast<Json::ArrayIndex>(std::stoul(p))];
    else
      json = &(*json)[p];
    // an element of a layers array is a layer
    if (i >= 2 && thePath[i - 1] == "layers" && json->isObject())
    {
      layer = json;
      start = i + 1;
    }
  }
  if (!Has(*layer, "qid", Json::stringValue) || start >= thePath.size())
    return {};
  std::string key = (*layer)["qid"].asString();
  for (std::size_t i = start; i < thePath.size(); i++)
  {
    if (thePath[i].find('.') != std::string::npos || thePath[i].empty())
      return {};
    key += "." + thePath[i];
  }
  return key;
}

const Json::Value& At(const Json::Value& theBlock, const Path& thePath)
{
  const Json::Value* json = &theBlock;
  for (const auto& p : thePath)
  {
    if (json->isArray())
      json = &(*json)[static_cast<Json::ArrayIndex>(std::stoul(p))];
    else
      json = &(*json)[p];
  }
  return *json;
}

// ----------------------------------------------------------------------
// candidates
// ----------------------------------------------------------------------

struct Copy
{
  Time time;
  int hours = 0;
  int days = 0;
  double dx = 0;
  double dy = 0;
  std::map<std::string, Json::Value> sets;
};

struct Candidate
{
  std::size_t start = 0;
  std::size_t period = 0;
  bool timed = false;
  std::vector<Copy> copies;
  std::set<std::string> varying;  // set keys
  std::size_t covered() const { return period * copies.size(); }
};

Json::Value Block(const Json::Value& theLayers, std::size_t theStart, std::size_t thePeriod)
{
  Json::Value block(Json::arrayValue);
  for (std::size_t i = 0; i < thePeriod; i++)
    block.append(theLayers[static_cast<Json::ArrayIndex>(theStart + i)]);
  return block;
}

std::optional<Time> BlockTime(const Json::Value& theBlock)
{
  for (const auto& layer : theBlock)
    if (auto t = PrimaryTime(layer))
      return t;
  return {};
}

bool Foldable(const Json::Value& theLayer)
{
  if (!theLayer.isObject())
    return false;
  const auto type = KindOf(theLayer);
  return type != "repeat";
}

// Block j as a copy of block 0, or nothing
std::optional<Copy> MatchCopy(const Json::Value& theFirst,
                              const Json::Value& theBlock,
                              const Clips& theClips,
                              bool theTimed,
                              const Time& theFirstTime)
{
  Copy copy;
  if (theTimed)
  {
    const auto t = BlockTime(theBlock);
    if (!t || t->zone != theFirstTime.zone)
      return {};
    copy.time = *t;
    copy.hours = 24 * (t->day - theFirstTime.day) + (t->hour - theFirstTime.hour);
    copy.days = t->day - theFirstTime.day;
  }
  else if (BlockTime(theBlock))
    return {};

  Json::Value expected = theFirst;
  for (auto& layer : expected)
    if (!ShiftLayer(layer, copy.hours, copy.days))
      return {};

  Positions pa;
  Positions pb;
  Json::Value actual = theBlock;
  for (auto& layer : expected)
    MarkLayer(layer, true, theClips, pa);
  for (auto& layer : actual)
    MarkLayer(layer, true, theClips, pb);
  if (pa.points.size() != pb.points.size())
    return {};
  if (!pa.points.empty())
  {
    copy.dx = pb.points[0].first - pa.points[0].first;
    copy.dy = pb.points[0].second - pa.points[0].second;
    for (std::size_t i = 1; i < pa.points.size(); i++)
      if (std::fabs(pb.points[i].first - pa.points[i].first - copy.dx) > Tol ||
          std::fabs(pb.points[i].second - pa.points[i].second - copy.dy) > Tol)
        return {};
  }

  // A moved copy must move all of its drawing
  const bool moved = (copy.dx != 0 || copy.dy != 0);
  if (moved && (pa.fixed || pb.fixed))
    return {};

  Path path;
  std::vector<Path> diffs;
  if (!Diff(expected, actual, path, diffs))
    return {};
  if (moved)
    for (const auto& d : diffs)
      if (d.back() == "d" || d.back() == "points")
        return {};
  for (const auto& d : diffs)
  {
    const auto key = SetKey(theFirst, d);
    if (key.empty() || d.back() == "transform")
      return {};
    copy.sets[key] = At(theBlock, d);
  }
  return copy;
}

Candidate Find(const Json::Value& theLayers,
               std::size_t theStart,
               std::size_t thePeriod,
               const Clips& theClips)
{
  Candidate c;
  c.start = theStart;
  c.period = thePeriod;
  const auto n = theLayers.size();
  if (theStart + 2 * thePeriod > n)
    return c;
  for (std::size_t i = 0; i < thePeriod; i++)
    if (!Foldable(theLayers[static_cast<Json::ArrayIndex>(theStart + i)]))
      return c;

  const auto first = Block(theLayers, theStart, thePeriod);
  const auto t0 = BlockTime(first);
  c.timed = t0.has_value();
  Copy copy0;
  if (t0)
    copy0.time = *t0;
  c.copies.push_back(copy0);

  for (std::size_t s = theStart + thePeriod; s + thePeriod <= n; s += thePeriod)
  {
    bool foldable = true;
    for (std::size_t i = 0; i < thePeriod; i++)
      foldable = foldable && Foldable(theLayers[static_cast<Json::ArrayIndex>(s + i)]);
    if (!foldable)
      break;
    auto copy =
        MatchCopy(first, Block(theLayers, s, thePeriod), theClips, c.timed, t0 ? *t0 : Time());
    if (!copy)
      break;
    auto varying = c.varying;
    for (const auto& kv : copy->sets)
      varying.insert(kv.first);
    if (varying.size() > MaxVarying)
      break;
    c.varying = varying;
    c.copies.push_back(*copy);
  }
  return c;
}

// ----------------------------------------------------------------------
// the repeat layer
// ----------------------------------------------------------------------

Json::Value Rounded4(double theValue)
{
  const double r = std::round(theValue * 10000.0) / 10000.0;
  if (r == std::floor(r) && std::fabs(r) < 1e9)
    return Json::Value(static_cast<Json::Int64>(r));
  return Json::Value(r);
}

bool Near(double a, double b)
{
  return std::fabs(a - b) <= Tol;
}

// The grid of the offsets, or false (then per copy x/y)
bool FitGrid(const std::vector<Copy>& theCopies, Json::Value& theGrid)
{
  const auto k = theCopies.size();
  for (std::size_t columns = k; columns >= 1; columns--)
  {
    const double sx = (columns > 1 ? theCopies[1].dx : 0);
    const double sy = (k > columns ? theCopies[columns].dy : 0);
    bool ok = true;
    for (std::size_t i = 0; i < k && ok; i++)
      ok = Near(theCopies[i].dx, static_cast<double>(i % columns) * sx) &&
           Near(theCopies[i].dy, static_cast<double>(i / columns) * sy);
    if (!ok)
      continue;
    theGrid = Json::Value(Json::objectValue);
    if (columns != k)
      theGrid["columns"] = static_cast<Json::UInt>(columns);
    if (sx != 0)
      theGrid["dx"] = Rounded4(sx);
    if (sy != 0)
      theGrid["dy"] = Rounded4(sy);
    if (theGrid.empty())
      theGrid = Json::Value();  // all at the origin
    return true;
  }
  return false;
}

Json::Value TimesOf(const std::vector<Copy>& theCopies, const std::string& theZone)
{
  auto zoned = [&theZone](Json::Value theEntry)
  {
    if (theZone == "utc")
      theEntry["localtime"] = "utc";
    else if (theZone.rfind("tz:", 0) == 0)
      theEntry["hour_tz"] = theZone.substr(3);
    return theEntry;
  };
  Json::Value times(Json::arrayValue);
  const auto k = theCopies.size();
  // one hour: days
  bool one_hour = true;
  for (const auto& c : theCopies)
    one_hour = one_hour && c.time.hour == theCopies[0].time.hour;
  if (one_hour)
  {
    Json::Value entry(Json::objectValue);
    Json::Value days(Json::arrayValue);
    for (const auto& c : theCopies)
      days.append(c.time.day);
    entry["days"] = days;
    entry["hour"] = theCopies[0].time.hour;
    times.append(zoned(entry));
    return times;
  }
  // equal steps
  const int step = theCopies[1].hours - theCopies[0].hours;
  bool equal = step > 0;
  for (std::size_t i = 1; i < k && equal; i++)
    equal = (theCopies[i].hours - theCopies[i - 1].hours == step);
  if (equal)
  {
    Json::Value entry(Json::objectValue);
    Json::Value from(Json::objectValue);
    from["day"] = theCopies[0].time.day;
    from["hour"] = theCopies[0].time.hour;
    entry["from"] = from;
    entry["every"] = step;
    entry["count"] = static_cast<Json::UInt>(k);
    times.append(zoned(entry));
    return times;
  }
  // runs of one hour as days entries, else single times
  std::size_t i = 0;
  while (i < k)
  {
    std::size_t j = i + 1;
    while (j < k && theCopies[j].time.hour == theCopies[i].time.hour)
      ++j;
    Json::Value entry(Json::objectValue);
    if (j - i > 1)
    {
      Json::Value days(Json::arrayValue);
      for (std::size_t m = i; m < j; m++)
        days.append(theCopies[m].time.day);
      entry["days"] = days;
    }
    else
      entry["day"] = theCopies[i].time.day;
    entry["hour"] = theCopies[i].time.hour;
    times.append(zoned(entry));
    i = j;
  }
  return times;
}

void CollectQids(const Json::Value& theJson, std::set<std::string>& theQids)
{
  if (theJson.isArray())
    for (const auto& item : theJson)
      CollectQids(item, theQids);
  else if (theJson.isObject())
  {
    if (Has(theJson, "qid", Json::stringValue))
      theQids.insert(theJson["qid"].asString());
    for (const auto& name : theJson.getMemberNames())
      CollectQids(theJson[name], theQids);
  }
}

std::string RepeatQid(const Json::Value& theLayers,
                      const Candidate& theCandidate,
                      std::set<std::string>& theQids)
{
  std::vector<std::string> qids;
  for (std::size_t j = 0; j < theCandidate.copies.size(); j++)
  {
    const auto& layer =
        theLayers[static_cast<Json::ArrayIndex>(theCandidate.start + j * theCandidate.period)];
    qids.push_back(layer.get("qid", "").asString());
  }
  std::string prefix = qids[0];
  for (const auto& q : qids)
  {
    std::size_t n = 0;
    while (n < prefix.size() && n < q.size() && prefix[n] == q[n])
      ++n;
    prefix.resize(n);
  }
  const auto cut = prefix.find_last_of('_');
  prefix = (cut == std::string::npos ? std::string() : prefix.substr(0, cut));
  std::string base = (prefix.empty() ? std::string("repeat") : prefix + "_repeat");
  std::string name = base;
  for (int n = 2; theQids.count(name) > 0; n++)
    name = base + "_" + std::to_string(n);
  theQids.insert(name);
  return name;
}

void Fold(Json::Value& theLayers,
          const Clips& theClips,
          std::set<std::string>& theQids,
          Result& theResult)
{
  if (!theLayers.isArray())
    return;

  Json::Value out(Json::arrayValue);
  std::size_t i = 0;
  const auto n = theLayers.size();
  while (i < n)
  {
    std::optional<Candidate> best;
    std::optional<Json::Value> best_grid;
    for (std::size_t p = 1; p <= MaxPeriod && i + 2 * p <= n; p++)
    {
      const auto found = Find(theLayers, i, p, theClips);
      // the longest acceptable run of the copies found
      for (std::size_t k = found.copies.size(); k >= 2; k--)
      {
        auto c = found;
        c.copies.resize(k);
        // copies that differ in nothing are not a repeat; copies of one time are position-only
        bool moves = false;
        bool steps = false;
        for (const auto& copy : c.copies)
        {
          steps = steps || copy.hours != 0 || copy.days != 0;
          moves = moves || copy.dx != 0 || copy.dy != 0;
        }
        if (!moves && !steps)
          continue;
        c.timed = c.timed && steps;
        Json::Value grid;
        const bool regular = FitGrid(c.copies, grid);
        std::size_t sets = 0;
        for (const auto& copy : c.copies)
          sets += copy.sets.size();
        // scattered copies with overrides only over time steps (the 2 x 2 maps of days in
        // another order), not grids of symbols or texts that differ by position and value
        if (!regular && sets > 0 && !c.timed)
          continue;
        // copies of one time that differ in more than one key are different layers (titles in
        // another size), not a repeat
        std::set<std::string> keys;
        for (const auto& copy : c.copies)
          for (const auto& kv : copy.sets)
            keys.insert(kv.first);
        if (!c.timed && keys.size() > 1)
          continue;
        std::size_t best_sets = 0;
        if (best)
          for (const auto& copy : best->copies)
            best_sets += copy.sets.size();
        if (!best || c.covered() > best->covered() ||
            (c.covered() == best->covered() && sets < best_sets))
        {
          best = c;
          best_grid = regular ? std::optional<Json::Value>(grid) : std::nullopt;
        }
        break;
      }
    }

    if (!best)
    {
      out.append(theLayers[static_cast<Json::ArrayIndex>(i)]);
      ++i;
      continue;
    }

    const auto& c = *best;
    Json::Value repeat(Json::objectValue);
    repeat["qid"] = RepeatQid(theLayers, c, theQids);
    repeat["layer_type"] = "repeat";
    if (c.timed)
      repeat["times"] = TimesOf(c.copies, c.copies[0].time.zone);
    else
      repeat["count"] = static_cast<Json::UInt>(c.copies.size());
    if (best_grid && !best_grid->isNull())
      repeat["grid"] = *best_grid;
    Json::Value copies(Json::arrayValue);
    std::size_t last = 0;
    for (std::size_t j = 0; j < c.copies.size(); j++)
    {
      Json::Value entry(Json::objectValue);
      if (!best_grid)
      {
        if (c.copies[j].dx != 0)
          entry["x"] = Rounded4(c.copies[j].dx);
        if (c.copies[j].dy != 0)
          entry["y"] = Rounded4(c.copies[j].dy);
      }
      if (!c.copies[j].sets.empty())
      {
        Json::Value set(Json::objectValue);
        for (const auto& kv : c.copies[j].sets)
          set[kv.first] = kv.second;
        entry["set"] = set;
      }
      if (!entry.empty())
        last = j + 1;
      copies.append(entry);
    }
    if (last > 0)
    {
      copies.resize(static_cast<Json::ArrayIndex>(last));
      repeat["copies"] = copies;
    }
    repeat["layers"] = Block(theLayers, c.start, c.period);
    out.append(repeat);

    ++theResult.repeats;
    theResult.repeatLayers += c.covered();
    i += c.covered();
  }
  theLayers = out;

  // The layers inside the layers that were not folded
  for (auto& layer : theLayers)
    if (layer.isObject() && KindOf(layer) != "repeat" && Has(layer, "layers", Json::arrayValue))
      Fold(layer["layers"], theClips, theQids, theResult);
}

Clips ReadClips(const Json::Value& theProduct)
{
  Clips clips;
  if (!Has(theProduct, "defs", Json::objectValue) ||
      !Has(theProduct["defs"], "layers", Json::arrayValue))
    return clips;
  for (const auto& def : theProduct["defs"]["layers"])
  {
    if (!def.isObject() || def.get("tag", "").asString() != "clipPath" ||
        !Has(def, "attributes", Json::objectValue) ||
        !Has(def["attributes"], "id", Json::stringValue) || !Has(def, "layers", Json::arrayValue) ||
        def["layers"].size() != 1)
      continue;
    const auto& rect = def["layers"][0];
    if (rect.get("tag", "").asString() != "rect" || !Has(rect, "attributes", Json::objectValue))
      continue;
    const auto& a = rect["attributes"];
    if (a.getMemberNames() != std::vector<std::string>{"height", "width", "x", "y"})
      continue;
    Rect r{};
    if (NumberText(a["x"], r.x) && NumberText(a["y"], r.y) && NumberText(a["width"], r.w) &&
        NumberText(a["height"], r.h))
      clips[def["attributes"]["id"].asString()] = r;
  }
  return clips;
}

void CollectUrls(const Json::Value& theJson, std::set<std::string>& theIds)
{
  if (theJson.isArray() || theJson.isObject())
  {
    for (auto it = theJson.begin(); it != theJson.end(); ++it)
      CollectUrls(*it, theIds);
  }
  else if (theJson.isString())
  {
    const auto s = theJson.asString();
    std::size_t pos = 0;
    while ((pos = s.find("url(#", pos)) != std::string::npos)
    {
      const auto end = s.find(')', pos);
      if (end == std::string::npos)
        break;
      theIds.insert(s.substr(pos + 5, end - pos - 5));
      pos = end;
    }
  }
}

}  // namespace

void ConvertRepeats(Json::Value& theProduct, Result& theResult)
{
  if (!Has(theProduct, "views", Json::arrayValue))
    return;
  const auto clips = ReadClips(theProduct);
  std::set<std::string> before;
  CollectUrls(theProduct["views"], before);
  std::set<std::string> qids;
  CollectQids(theProduct, qids);

  for (auto& view : theProduct["views"])
    if (Has(view, "layers", Json::arrayValue))
      Fold(view["layers"], clips, qids, theResult);

  // The clip paths the folded copies no longer use
  std::set<std::string> after;
  CollectUrls(theProduct["views"], after);
  if (Has(theProduct, "defs", Json::objectValue) &&
      Has(theProduct["defs"], "layers", Json::arrayValue))
  {
    Json::Value kept(Json::arrayValue);
    for (const auto& def : theProduct["defs"]["layers"])
    {
      const auto id = (Has(def, "attributes", Json::objectValue) &&
                       Has(def["attributes"], "id", Json::stringValue))
                          ? def["attributes"]["id"].asString()
                          : std::string();
      if (!id.empty() && before.count(id) > 0 && after.count(id) == 0)
        continue;
      kept.append(def);
    }
    theProduct["defs"]["layers"] = kept;
  }
}

}  // namespace DaliBlocks
