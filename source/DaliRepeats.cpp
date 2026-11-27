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
#include <algorithm>
#include <cmath>
#include <optional>
#include <set>
#include <sstream>

namespace DaliBlocks
{
namespace
{
const std::size_t MaxPeriod = 16;  // the most layers in one copy
const std::size_t MaxVarying = 8;  // the most leaves set over the copies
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
  if (theLayer.isMember("time") && theHours != 0)
    return false;
  // An inner repeat (nesting): its times entries move in their own convention, its layers below
  if (type == "repeat" && Has(theLayer, "times", Json::arrayValue))
    for (auto& entry : theLayer["times"])
    {
      if (!entry.isObject())
        continue;
      if (Has(entry, "from", Json::objectValue))
        ShiftDayHour(entry["from"], theHours);
      else if (Has(entry, "days", Json::arrayValue))
      {
        const long total = IntKey(entry, "hour", 12) + static_cast<long>(theHours);
        const int carry = FloorDiv(total, 24);
        for (auto& d : entry["days"])
          if (d.isInt())
            d = d.asInt() + carry;
        entry["hour"] = static_cast<int>(total - 24L * carry);
      }
      else
        ShiftDayHour(entry, theHours);
    }
  // The plugin writes the default times out before the shift (a key left out here when it keeps
  // its default value, as in ShiftDayHour)
  if ((type == "pointgrid" || type == "extreme" || type == "centres") && !theLayer.isMember("at") &&
      theHours != 0)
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
      own = (type == "group" || type == "weathermap" || type == "superblock" || type == "table" ||
             type == "repeat");
    }
    else if (Has(theLayer, "attributes", Json::objectValue) &&
             TakeTranslate(theLayer["attributes"], thePositions))
      positioned = own = translated = true;
    else if (type == "tag" && Has(theLayer, "attributes", Json::objectValue))
      TakeTagAttributes(theLayer["attributes"], thePositions);
    // Layers drawn through a projection in the coordinates of the repeat do not move with it
    static const std::set<std::string> movable = {"group",
                                                  "tag",
                                                  "timetext",
                                                  "image",
                                                  "textblock",
                                                  "table",
                                                  "extreme",
                                                  "chart",
                                                  "pointgrid",
                                                  "repeat"};
    if (!positioned && movable.count(type) == 0)
      thePositions.fixed = true;  // weathermap, superblock without x/y, centres, maps, ...
    if (own &&
        (type == "group" || type == "weathermap" || type == "superblock" || type == "repeat"))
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
std::string Join(const Path& thePath);

// A mark of a position, a clip or a fixed place (not a qid mark) somewhere in the value
bool ContainsPositionMark(const Json::Value& theJson)
{
  if (theJson.isString())
  {
    const auto s = theJson.asString();
    return !s.empty() && s[0] == '\x01' && s != QidMark;
  }
  if (theJson.isObject() || theJson.isArray())
    for (auto it = theJson.begin(); it != theJson.end(); ++it)
      if (ContainsPositionMark(*it))
        return true;
  return false;
}

// A repeat layer in the value: its sets name its own inner qids, which a value of another copy
// does not have
bool ContainsRepeat(const Json::Value& theJson)
{
  if (theJson.isObject() && Has(theJson, "layer_type", Json::stringValue) &&
      theJson["layer_type"].asString() == "repeat")
    return true;
  if (theJson.isObject() || theJson.isArray())
    for (auto it = theJson.begin(); it != theJson.end(); ++it)
      if (ContainsRepeat(*it))
        return true;
  return false;
}

bool ContainsKey(const Json::Value& theJson, const char* theKey)
{
  if (theJson.isObject() && theJson.isMember(theKey))
    return true;
  if (theJson.isObject() || theJson.isArray())
    for (auto it = theJson.begin(); it != theJson.end(); ++it)
      if (ContainsKey(*it, theKey))
        return true;
  return false;
}

// The detail of the last structural difference Diff could not handle (diagnostics)
std::string gDiffWhy;

// A value of different structure in the copy (other keys, another array size or type) is
// replaced as a whole: the path of the value in the first copy. Not for the layer itself and not
// for values with positions that move with the copy.
bool Replace(const Json::Value& a,
             const Json::Value& b,
             Path& thePath,
             std::vector<Path>& theOut,
             const std::string& theWhat)
{
  // the copies of an inner repeat can be transplanted when they name no qids (no sets)
  const bool copies = std::find(thePath.begin(), thePath.end(), "copies") != thePath.end();
  if (thePath.size() < 2 || ContainsPositionMark(a) || ContainsPositionMark(b) ||
      ContainsRepeat(a) || ContainsRepeat(b) ||
      (copies && (ContainsKey(a, "set") || ContainsKey(b, "set"))))
  {
    gDiffWhy =
        (thePath.size() < 2 ? "the keys of the layer differ" : theWhat + " at " + Join(thePath));
    return false;
  }
  theOut.push_back(thePath);
  return true;
}

// The differing leaves of a and b; false if they differ in a way a set cannot express
bool Diff(const Json::Value& a, const Json::Value& b, Path& thePath, std::vector<Path>& theOut)
{
  if (a.isObject() && b.isObject())
  {
    if (a.getMemberNames() != b.getMemberNames())
      return Replace(a, b, thePath, theOut, "other keys");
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
      return Replace(a, b, thePath, theOut, "another array size");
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
    return Replace(a, b, thePath, theOut, "another type");
  if (a == b)
    return true;
  // numbers of different JSON types (1 and 1.0)
  if (a.isNumeric() && b.isNumeric() && a.asDouble() == b.asDouble())
    return true;
  if (ContainsMark(a) || ContainsMark(b))
  {
    gDiffWhy = "a position or clip that does not move with the copy at " + Join(thePath);
    return false;
  }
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

// Many differing values under one container (the places of 78 stations) are set as the container:
// the differing paths are merged into their common ancestors until at most MaxVarying remain. An
// ancestor is used only below the layer itself and when it holds no positions that move.
void Collapse(std::vector<Path>& theDiffs,
              const Json::Value& theExpected,
              const Json::Value& theActual)
{
  std::set<Path> unusable;
  while (true)
  {
    std::set<Path> distinct(theDiffs.begin(), theDiffs.end());
    if (distinct.size() <= MaxVarying)
      break;
    std::map<Path, std::size_t> parents;
    for (const auto& d : distinct)
      if (d.size() > 2)
        parents[Path(d.begin(), d.end() - 1)]++;
    const Path* best = nullptr;
    std::size_t most = 1;
    for (const auto& kv : parents)
      if (kv.second > most && unusable.count(kv.first) == 0)
      {
        best = &kv.first;
        most = kv.second;
      }
    if (!best)
    {
      // no siblings left to merge: go one level up for the deepest paths
      bool moved = false;
      std::size_t deepest = 0;
      for (const auto& d : distinct)
        deepest = std::max(deepest, d.size());
      if (deepest <= 2)
        break;
      for (auto& d : theDiffs)
        if (d.size() == deepest)
        {
          Path up(d.begin(), d.end() - 1);
          if (ContainsPositionMark(At(theExpected, up)) ||
              ContainsPositionMark(At(theActual, up)) || ContainsRepeat(At(theExpected, up)) ||
              ContainsRepeat(At(theActual, up)) ||
              std::find(up.begin(), up.end(), "copies") != up.end())
            continue;
          d = up;
          moved = true;
        }
      if (!moved)
        break;
      continue;
    }
    const Path prefix = *best;
    if (ContainsPositionMark(At(theExpected, prefix)) ||
        ContainsPositionMark(At(theActual, prefix)) || ContainsRepeat(At(theExpected, prefix)) ||
        ContainsRepeat(At(theActual, prefix)) ||
        std::find(prefix.begin(), prefix.end(), "copies") != prefix.end())
    {
      unusable.insert(prefix);
      continue;
    }
    std::vector<Path> out;
    for (const auto& d : theDiffs)
    {
      if (d.size() > prefix.size() && std::equal(prefix.begin(), prefix.end(), d.begin()))
        out.push_back(prefix);
      else
        out.push_back(d);
    }
    theDiffs = out;
  }
  std::set<Path> seen;
  std::vector<Path> unique;
  for (const auto& d : theDiffs)
    if (seen.insert(d).second)
      unique.push_back(d);
  theDiffs = unique;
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
  bool translate = true;               // the copies are placed by x/y (else every position is set)
  std::vector<std::size_t> scattered;  // the indices of the copies when they are not consecutive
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

// The qids the sets of an enclosing repeat name: such layers must stay as they are
std::set<std::string> gProtected;
// The qids that are not folded with scattered copies (data/converter/repeats.json "folds")
std::set<std::string> gExcludedFolds;

bool Contains(const Json::Value& theLayer, const std::set<std::string>& theQids)
{
  if (!theLayer.isObject())
    return false;
  if (Has(theLayer, "qid", Json::stringValue) && theQids.count(theLayer["qid"].asString()) > 0)
    return true;
  if (Has(theLayer, "layers", Json::arrayValue))
    for (const auto& layer : theLayer["layers"])
      if (Contains(layer, theQids))
        return true;
  return false;
}

bool Foldable(const Json::Value& theLayer)
{
  if (!theLayer.isObject())
    return false;
  return gProtected.empty() || !Contains(theLayer, gProtected);
}

// Block j as a copy of block 0, or nothing
// Only the qids of the layers (not compared)
void MarkQids(Json::Value& theLayer)
{
  if (!theLayer.isObject())
    return;
  if (theLayer.isMember("qid"))
    theLayer["qid"] = QidMark;
  if (Has(theLayer, "layers", Json::arrayValue))
    for (auto& layer : theLayer["layers"])
      MarkQids(layer);
}

// theTranslate: positions move with the copy (x/y of the copy); else no copy is moved and every
// differing value, positions included, is a set (content a translation cannot move: projected
// places, maps, path data)
// Rename the qids of a copy to those of the first copy at the same place in the layer trees,
// and the qid prefixes of the set keys of its inner repeats
void CollectRenames(const Json::Value& theFirst,
                    const Json::Value& theCopy,
                    std::map<std::string, std::string>& theNames)
{
  if (theFirst.isArray() && theCopy.isArray())
  {
    for (Json::ArrayIndex i = 0; i < std::min(theFirst.size(), theCopy.size()); i++)
      CollectRenames(theFirst[i], theCopy[i], theNames);
    return;
  }
  if (!theFirst.isObject() || !theCopy.isObject())
    return;
  if (Has(theFirst, "qid", Json::stringValue) && Has(theCopy, "qid", Json::stringValue) &&
      theFirst["qid"].asString() != theCopy["qid"].asString())
    theNames[theCopy["qid"].asString()] = theFirst["qid"].asString();
  if (Has(theFirst, "layers", Json::arrayValue) && Has(theCopy, "layers", Json::arrayValue))
    CollectRenames(theFirst["layers"], theCopy["layers"], theNames);
}

void ApplyRenames(Json::Value& theJson, const std::map<std::string, std::string>& theNames)
{
  if (theJson.isArray())
  {
    for (auto& item : theJson)
      ApplyRenames(item, theNames);
    return;
  }
  if (!theJson.isObject())
    return;
  if (Has(theJson, "qid", Json::stringValue))
  {
    const auto it = theNames.find(theJson["qid"].asString());
    if (it != theNames.end())
      theJson["qid"] = it->second;
  }
  if (Has(theJson, "copies", Json::arrayValue))
    for (auto& copy : theJson["copies"])
      if (Has(copy, "set", Json::objectValue))
      {
        Json::Value set(Json::objectValue);
        for (const auto& key : copy["set"].getMemberNames())
        {
          const auto dot = key.find('.');
          const auto it = theNames.find(key.substr(0, dot));
          set[it == theNames.end() ? key : it->second + key.substr(dot)] = copy["set"][key];
        }
        copy["set"] = set;
      }
  for (const auto& name : theJson.getMemberNames())
    if (name != "copies")
      ApplyRenames(theJson[name], theNames);
}

Json::Value AlignQids(const Json::Value& theFirst, const Json::Value& theCopy)
{
  std::map<std::string, std::string> names;
  CollectRenames(theFirst, theCopy, names);
  if (names.empty())
    return theCopy;
  Json::Value out = theCopy;
  ApplyRenames(out, names);
  return out;
}

std::string SetKey(const Json::Value& theBlock, const Path& thePath);
const Json::Value& At(const Json::Value& theBlock, const Path& thePath);

// A differing value whose set key cannot be written (a layer without a qid, a key with a dot, a
// layer that differs as a whole) is set as the layers array that holds its layer, named by the
// layer that owns the array. False if there is none that can be.
bool Climb(std::vector<Path>& theDiffs,
           const Json::Value& theFirst,
           const Json::Value& theExpected,
           const Json::Value& theActual)
{
  std::vector<Path> out;
  for (auto d : theDiffs)
  {
    while (SetKey(theFirst, d).empty())
    {
      // a layer list cannot be a set (the layers would exist only in the set value)
      return false;
      // up to the nearest "layers" array above the value
      std::size_t k = d.size();
      while (k > 1 && d[k - 1] != "layers")
        --k;
      if (k <= 1 || k == d.size())
        return false;
      d.resize(k);
      if (ContainsPositionMark(At(theExpected, d)) || ContainsPositionMark(At(theActual, d)) ||
          ContainsRepeat(At(theExpected, d)) || ContainsRepeat(At(theActual, d)))
        return false;
    }
    out.push_back(d);
  }
  // a path under another one is part of it
  std::vector<Path> unique;
  for (const auto& d : out)
  {
    bool under = false;
    for (const auto& e : out)
      under = under || (e.size() < d.size() && std::equal(e.begin(), e.end(), d.begin()));
    if (!under && std::find(unique.begin(), unique.end(), d) == unique.end())
      unique.push_back(d);
  }
  theDiffs = unique;
  return true;
}

// The set values must not be layers or layer lists (an editor cannot select or edit layers that
// exist only in a set value) and must not be null (a key only some copies have)
bool LayerFree(const std::vector<Path>& theDiffs,
               const Json::Value& theExpected,
               const Json::Value& theActual)
{
  for (const auto& d : theDiffs)
    for (const auto* side : {&theExpected, &theActual})
    {
      const auto& v = At(*side, d);
      if (d.back() == "layers" || ContainsKey(v, "layers") || ContainsKey(v, "layer_type"))
      {
        gDiffWhy = "copies differ in their layer list";
        return false;
      }
      if (v.isNull())
      {
        gDiffWhy = "a key only some copies have (" + Join(d) + ")";
        return false;
      }
    }
  return true;
}

// The product language (the default of a layer language)
std::string gLanguage;

// The value a missing key of a layer means, or null if it has none that can be written
Json::Value DefaultOf(const Json::Value& theLayer, const std::string& theKey)
{
  const auto type = KindOf(theLayer);
  if (theKey == "condition" || (theKey == "settings" && type == "superblock"))
    return Json::Value(Json::objectValue);  // {} always holds / the definition defaults
  if (type == "timetext" && theKey == "day")
    return 0;
  if (type == "timetext" && theKey == "hour")
    return 12;
  if (theKey == "language" && !gLanguage.empty())
    return gLanguage;
  return Json::Value();
}

// A key one of the top level layers of the copies has and the other not is written out in the
// other with the value its absence means (the first copy then gets it written, see MakeRepeat)
void FillDefaults(Json::Value& theExpected, Json::Value& theActual)
{
  if (!theExpected.isArray() || !theActual.isArray() || theExpected.size() != theActual.size())
    return;
  for (Json::ArrayIndex i = 0; i < theExpected.size(); i++)
  {
    auto& a = theExpected[i];
    auto& b = theActual[i];
    if (!a.isObject() || !b.isObject() || KindOf(a) != KindOf(b))
      continue;
    for (auto* from : {&a, &b})
    {
      auto* to = (from == &a ? &b : &a);
      for (const auto& key : from->getMemberNames())
        if (!to->isMember(key))
        {
          const auto value = DefaultOf(*to, key);
          if (!value.isNull())
            (*to)[key] = value;
        }
    }
  }
}

// The keys a set names in the first copy that the first copy lacks: written with their default
void WriteDefaults(Json::Value& theBlock, const std::map<std::string, Json::Value>& theSets)
{
  for (auto& layer : theBlock)
  {
    if (!Has(layer, "qid", Json::stringValue))
      continue;
    const auto prefix = layer["qid"].asString() + ".";
    for (const auto& kv : theSets)
      if (kv.first.rfind(prefix, 0) == 0)
      {
        const auto key = kv.first.substr(prefix.size());
        if (key.find('.') == std::string::npos && !layer.isMember(key))
        {
          const auto value = DefaultOf(layer, key);
          if (!value.isNull())
            layer[key] = value;
        }
      }
  }
}

// Why the last MatchCopy failed (diagnostics)
std::string gWhy;
std::optional<Copy> Why(const std::string& theReason)
{
  gWhy = theReason;
  return {};
}

std::optional<Copy> MatchCopy(const Json::Value& theFirst,
                              const Json::Value& theBlock,
                              const Clips& theClips,
                              bool theTimed,
                              const Time& theFirstTime,
                              bool theTranslate = true,
                              bool thePlain = false)
{
  Copy copy;
  if (thePlain)
    ;  // every difference, the times too, is a set
  else if (theTimed)
  {
    const auto t = BlockTime(theBlock);
    if (!t || t->zone != theFirstTime.zone)
      return Why("the copies have different time zones or one has no time");
    copy.time = *t;
    copy.hours = 24 * (t->day - theFirstTime.day) + (t->hour - theFirstTime.hour);
    copy.days = t->day - theFirstTime.day;
  }
  else if (BlockTime(theBlock))
    return Why("a copy has a time and the first not");

  Json::Value expected = theFirst;
  for (auto& layer : expected)
    if (!ShiftLayer(layer, copy.hours, copy.days))
      return Why("an absolute time or a repeat with an absolute time differs");

  Positions pa;
  Positions pb;
  // The copy in the names of the first copy: its layers (by position) and the set keys of its
  // inner repeats get the qids of the first copy, so that values can be transplanted
  const Json::Value block = AlignQids(theFirst, theBlock);
  Json::Value actual = block;
  FillDefaults(expected, actual);
  // the set values: the copy with the defaults written out, before the comparison marks
  const Json::Value values = actual;
  if (!theTranslate)
  {
    for (auto& layer : expected)
      MarkQids(layer);
    for (auto& layer : actual)
      MarkQids(layer);
    Path path;
    std::vector<Path> diffs;
    if (!Diff(expected, actual, path, diffs))
      return Why("the copies differ in a way a set cannot express: " + gDiffWhy);
    Collapse(diffs, expected, actual);
    if (!Climb(diffs, theFirst, expected, actual))
      return Why(
          "copies differ in their layer list (an inner layer differs in its keys, or a value has "
          "no qid to be set by)");
    if (!LayerFree(diffs, expected, actual))
      return Why(gDiffWhy);
    for (const auto& d : diffs)
    {
      const auto key = SetKey(theFirst, d);
      if (key.empty())
        return Why(
            "copies differ in their layer list (an inner layer differs in its keys, or a value has "
            "no qid to be set by)");
      copy.sets[key] = At(values, d);
    }
    return copy;
  }
  for (auto& layer : expected)
    MarkLayer(layer, true, theClips, pa);
  for (auto& layer : actual)
    MarkLayer(layer, true, theClips, pb);
  if (pa.points.size() != pb.points.size())
    return Why("the copies have different numbers of positions");
  if (!pa.points.empty())
  {
    copy.dx = pb.points[0].first - pa.points[0].first;
    copy.dy = pb.points[0].second - pa.points[0].second;
    for (std::size_t i = 1; i < pa.points.size(); i++)
      if (std::fabs(pb.points[i].first - pa.points[i].first - copy.dx) > Tol ||
          std::fabs(pb.points[i].second - pa.points[i].second - copy.dy) > Tol)
        return Why("the positions of a copy do not move by one offset");
  }

  // A moved copy must move all of its drawing
  const bool moved = (copy.dx != 0 || copy.dy != 0);
  if (moved && (pa.fixed || pb.fixed))
    return Why("moved content that a translation cannot move");

  Path path;
  std::vector<Path> diffs;
  if (!Diff(expected, actual, path, diffs))
    return Why("the copies differ in a way a set cannot express: " + gDiffWhy);
  Collapse(diffs, expected, actual);
  if (!Climb(diffs, theFirst, expected, actual))
    return Why(
        "copies differ in their layer list (an inner layer differs in its keys, or a value has no "
        "qid to be set by)");
  if (!LayerFree(diffs, expected, actual))
    return Why(gDiffWhy);
  if (moved)
    for (const auto& d : diffs)
      if (d.back() == "d" || d.back() == "points")
        return Why("path data differs in a moved copy");
  for (const auto& d : diffs)
  {
    const auto key = SetKey(theFirst, d);
    if (key.empty() || d.back() == "transform")
      return Why(
          "a differing value is in a layer without a qid, under a key with a dot, or a transform");
    copy.sets[key] = At(values, d);
  }
  return copy;
}

Candidate Find(const Json::Value& theLayers,
               std::size_t theStart,
               std::size_t thePeriod,
               const Clips& theClips,
               bool theTranslate,
               bool thePlain = false)
{
  Candidate c;
  c.start = theStart;
  c.period = thePeriod;
  c.translate = theTranslate;
  const auto n = theLayers.size();
  if (theStart + 2 * thePeriod > n)
    return c;
  for (std::size_t i = 0; i < thePeriod; i++)
    if (!Foldable(theLayers[static_cast<Json::ArrayIndex>(theStart + i)]))
      return c;

  const auto first = Block(theLayers, theStart, thePeriod);
  const auto t0 = BlockTime(first);
  c.timed = t0.has_value() && !thePlain;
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
    auto copy = MatchCopy(first,
                          Block(theLayers, s, thePeriod),
                          theClips,
                          c.timed,
                          t0 ? *t0 : Time(),
                          theTranslate,
                          thePlain);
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

// The later siblings (not consecutive) that are copies of the layer at theStart
Candidate FindScattered(const Json::Value& theLayers,
                        std::size_t theStart,
                        const std::vector<bool>& theUsed,
                        const Clips& theClips,
                        bool theTranslate,
                        bool thePlain = false)
{
  Candidate c;
  c.start = theStart;
  c.period = 1;
  c.translate = theTranslate;
  if (!Foldable(theLayers[static_cast<Json::ArrayIndex>(theStart)]) ||
      Contains(theLayers[static_cast<Json::ArrayIndex>(theStart)], gExcludedFolds))
    return c;
  const auto first = Block(theLayers, theStart, 1);
  const auto t0 = BlockTime(first);
  c.timed = t0.has_value() && !thePlain;
  Copy copy0;
  if (t0)
    copy0.time = *t0;
  c.copies.push_back(copy0);
  c.scattered.push_back(theStart);
  for (std::size_t s = theStart + 1; s < theLayers.size(); s++)
  {
    if (theUsed[s] || !Foldable(theLayers[static_cast<Json::ArrayIndex>(s)]) ||
        Contains(theLayers[static_cast<Json::ArrayIndex>(s)], gExcludedFolds))
      continue;
    auto copy = MatchCopy(first,
                          Block(theLayers, s, 1),
                          theClips,
                          c.timed,
                          t0 ? *t0 : Time(),
                          theTranslate,
                          thePlain);
    if (!copy)
      continue;
    auto varying = c.varying;
    for (const auto& kv : copy->sets)
      varying.insert(kv.first);
    if (varying.size() > MaxVarying)
      continue;
    c.varying = varying;
    c.copies.push_back(*copy);
    c.scattered.push_back(s);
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

bool FoldLevel(Json::Value& theLayers,
               const Clips& theClips,
               std::set<std::string>& theQids,
               Result& theResult);
bool FoldScattered(Json::Value& theLayers,
                   const Clips& theClips,
                   std::set<std::string>& theQids,
                   Result& theResult);

// The layers inside the layers first, then this level again and again: copies that are repeats
// themselves (a row of columns) become nested repeats
void Fold(Json::Value& theLayers,
          const Clips& theClips,
          std::set<std::string>& theQids,
          Result& theResult)
{
  if (!theLayers.isArray())
    return;
  for (auto& layer : theLayers)
    if (layer.isObject() && KindOf(layer) != "repeat" && Has(layer, "layers", Json::arrayValue))
      Fold(layer["layers"], theClips, theQids, theResult);
  for (int pass = 0; pass < 4 && FoldLevel(theLayers, theClips, theQids, theResult); pass++)
  {
  }
  if (FoldScattered(theLayers, theClips, theQids, theResult))
    for (int pass = 0; pass < 4 && FoldLevel(theLayers, theClips, theQids, theResult); pass++)
    {
    }
  // The copies of a repeat may repeat inside (the town labels of one day): nested repeats
  for (auto& layer : theLayers)
    if (layer.isObject() && KindOf(layer) == "repeat" && Has(layer, "layers", Json::arrayValue))
    {
      // the layers the sets of this repeat name stay
      const auto saved = gProtected;
      if (Has(layer, "copies", Json::arrayValue))
        for (const auto& copy : layer["copies"])
          if (Has(copy, "set", Json::objectValue))
            for (const auto& key : copy["set"].getMemberNames())
              gProtected.insert(key.substr(0, key.find('.')));
      Fold(layer["layers"], theClips, theQids, theResult);
      gProtected = saved;
    }
}

// The candidate cut to the longest acceptable run, with its grid (null: per copy x/y), or none
std::size_t NestedCopies(const Json::Value& theLayer);

std::optional<std::pair<Candidate, std::optional<Json::Value>>> Accept(const Candidate& theFound,
                                                                       const Json::Value& theLayers)
{
  if (theFound.copies.size() < 2)
    return {};
  for (std::size_t k = theFound.copies.size(); k >= 2; k--)
  {
    auto c = theFound;
    c.copies.resize(k);
    if (!c.scattered.empty())
      c.scattered.resize(k);
    // copies that differ in nothing are not a repeat; copies of one time are position-only
    bool moves = false;
    bool steps = false;
    bool sets = false;
    for (const auto& copy : c.copies)
    {
      steps = steps || copy.hours != 0 || copy.days != 0;
      moves = moves || copy.dx != 0 || copy.dy != 0;
      sets = sets || !copy.sets.empty();
    }
    if (!moves && !steps && !sets)
      continue;
    c.timed = c.timed && steps;
    // the copies of the nested repeats inside, also those of the enclosing repeats being folded
    // later, stay within the limit of the plugin (a margin for the enclosing levels)
    std::size_t inner = 1;
    for (std::size_t i = 0; i < c.period; i++)
      inner = std::max(inner, NestedCopies(theLayers[static_cast<Json::ArrayIndex>(c.start + i)]));
    if (k * inner > 1000)
      continue;
    Json::Value grid;
    const bool regular = FitGrid(c.copies, grid);
    return std::make_pair(c, regular ? std::optional<Json::Value>(grid) : std::nullopt);
  }
  return {};
}

// The most copies a layer makes with its nested repeats (the plugin allows 1000 in all)
std::size_t NestedCopies(const Json::Value& theLayer)
{
  if (!theLayer.isObject())
    return 1;
  std::size_t inner = 1;
  if (Has(theLayer, "layers", Json::arrayValue))
    for (const auto& layer : theLayer["layers"])
      inner = std::max(inner, NestedCopies(layer));
  if (KindOf(theLayer) != "repeat")
    return inner;
  std::size_t count = 1;
  if (Has(theLayer, "times", Json::arrayValue))
  {
    count = 0;
    for (const auto& e : theLayer["times"])
    {
      if (Has(e, "days", Json::arrayValue))
        count += e["days"].size();
      else if (Has(e, "count", Json::intValue) || Has(e, "count", Json::uintValue))
        count += e["count"].asUInt();
      else
        count += 1;
    }
  }
  else if (theLayer.isMember("count"))
    count = theLayer["count"].asUInt();
  return count * inner;
}

std::size_t SetCount(const Candidate& theCandidate)
{
  std::size_t n = 0;
  for (const auto& copy : theCandidate.copies)
    n += copy.sets.size();
  return n;
}

using Choice = std::optional<std::pair<Candidate, std::optional<Json::Value>>>;

// The more layers, then the fewer sets
void Prefer(Choice& theBest, Choice theCandidate)
{
  if (!theCandidate)
    return;
  if (!theBest || theCandidate->first.covered() > theBest->first.covered() ||
      (theCandidate->first.covered() == theBest->first.covered() &&
       SetCount(theCandidate->first) < SetCount(theBest->first)))
    theBest = std::move(theCandidate);
}

Json::Value MakeRepeat(const Json::Value& theLayers,
                       const Candidate& c,
                       const std::optional<Json::Value>& theGrid,
                       std::set<std::string>& theQids)
{
  Json::Value repeat(Json::objectValue);
  repeat["qid"] = RepeatQid(theLayers, c, theQids);
  repeat["layer_type"] = "repeat";
  if (c.timed)
    repeat["times"] = TimesOf(c.copies, c.copies[0].time.zone);
  else
    repeat["count"] = static_cast<Json::UInt>(c.copies.size());
  if (theGrid && !theGrid->isNull())
    repeat["grid"] = *theGrid;
  auto layers = Block(theLayers, c.start, c.period);
  for (const auto& copy : c.copies)
    WriteDefaults(layers, copy.sets);
  Json::Value copies(Json::arrayValue);
  std::size_t last = 0;
  for (std::size_t j = 0; j < c.copies.size(); j++)
  {
    Json::Value entry(Json::objectValue);
    if (!theGrid)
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
  repeat["layers"] = layers;
  return repeat;
}

bool FoldLevel(Json::Value& theLayers,
               const Clips& theClips,
               std::set<std::string>& theQids,
               Result& theResult)
{
  const auto before = theResult.repeats;

  Json::Value out(Json::arrayValue);
  std::size_t i = 0;
  const auto n = theLayers.size();
  while (i < n)
  {
    Choice best;
    for (std::size_t p = 1; p <= MaxPeriod && i + 2 * p <= n; p++)
    {
      for (const bool translate : {true, false})
        Prefer(best, Accept(Find(theLayers, i, p, theClips, translate), theLayers));
      Prefer(best, Accept(Find(theLayers, i, p, theClips, false, true), theLayers));
    }

    if (!best)
    {
      out.append(theLayers[static_cast<Json::ArrayIndex>(i)]);
      ++i;
      continue;
    }
    out.append(MakeRepeat(theLayers, best->first, best->second, theQids));
    ++theResult.repeats;
    theResult.repeatLayers += best->first.covered();
    i += best->first.covered();
  }
  theLayers = out;
  return theResult.repeats > before;
}

// Copies that are not consecutive siblings: the repeat takes the place of the first one, the
// others are removed (the drawing order changes, the render check decides)
bool FoldScattered(Json::Value& theLayers,
                   const Clips& theClips,
                   std::set<std::string>& theQids,
                   Result& theResult)
{
  const auto n = theLayers.size();
  std::vector<bool> used(n, false);
  std::map<std::size_t, Json::Value> replace;
  for (std::size_t i = 0; i < n; i++)
  {
    if (used[i])
      continue;
    Choice best;
    for (const bool translate : {true, false})
      Prefer(best, Accept(FindScattered(theLayers, i, used, theClips, translate), theLayers));
    Prefer(best, Accept(FindScattered(theLayers, i, used, theClips, false, true), theLayers));
    if (!best)
      continue;
    for (const auto k : best->first.scattered)
      used[k] = true;
    std::string members;
    for (const auto k : best->first.scattered)
      members += (members.empty() ? "" : ",") +
                 theLayers[static_cast<Json::ArrayIndex>(k)].get("qid", "").asString();
    theResult.scatteredFolds.push_back(members);
    replace[i] = MakeRepeat(theLayers, best->first, best->second, theQids);
    ++theResult.repeats;
    theResult.repeatLayers += best->first.covered();
  }
  if (replace.empty())
    return false;
  Json::Value out(Json::arrayValue);
  for (std::size_t i = 0; i < n; i++)
  {
    const auto it = replace.find(i);
    if (it != replace.end())
      out.append(it->second);
    else if (!used[i])
      out.append(theLayers[static_cast<Json::ArrayIndex>(i)]);
  }
  theLayers = out;
  return true;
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

std::string WhyNotRepeat(const Json::Value& theProduct, const Json::Value& theLayers)
{
  if (!theLayers.isArray() || theLayers.size() < 2)
    return "fewer than two layers";
  const auto clips = ReadClips(theProduct);
  const auto first = Block(theLayers, 0, 1);
  const auto t0 = BlockTime(first);
  std::string why;
  for (int mode = 0; mode < 3; mode++)
  {
    std::string fail;
    for (Json::ArrayIndex j = 1; j < theLayers.size() && fail.empty(); j++)
      if (!MatchCopy(first,
                     Block(theLayers, j, 1),
                     clips,
                     t0.has_value() && mode < 2,
                     t0 ? *t0 : Time(),
                     mode == 0,
                     mode == 2))
        fail = "copy " + std::to_string(j) + ": " + gWhy;
    if (fail.empty())
      return "";
    why += std::string(mode == 0 ? "moved" : mode == 1 ? "in place" : "plain") + ": " + fail + "; ";
  }
  return why;
}

void ConvertRepeats(Json::Value& theProduct,
                    Result& theResult,
                    const std::set<std::string>& theExcludedFolds)
{
  gExcludedFolds = theExcludedFolds;
  gLanguage = theProduct.get("language", "").asString();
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
