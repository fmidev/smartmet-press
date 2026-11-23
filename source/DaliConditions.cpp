// ======================================================================
/*!
 * \file
 * \brief qdpress #if blocks as Dali conditions (the qdpress -J converter)
 */
// ======================================================================

#include "DaliConditions.h"
#include "DaliJson.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <sstream>
#include <stdexcept>

namespace
{
const int kMonthDays[12] = {31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
const char* const kWeekdayNames[7] = {
    "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday", "Sunday"};
const char* const kDayCodes[7] = {"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"};

bool AllDigits(const std::string& theText)
{
  return !theText.empty() &&
         std::all_of(
             theText.begin(), theText.end(), [](unsigned char c) { return std::isdigit(c) != 0; });
}

std::string DayMonth(int theIndex)
{
  int month = 0;
  while (month < 11 && theIndex >= kMonthDays[month])
  {
    theIndex -= kMonthDays[month];
    month++;
  }
  char buffer[8];
  std::snprintf(buffer, sizeof(buffer), "%02d%02d", theIndex + 1, month + 1);
  return buffer;
}

bool IsSpace(char c)
{
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

bool Blank(const std::string& theText)
{
  return std::all_of(theText.begin(), theText.end(), IsSpace);
}

// Words of a line separated by spaces and tabs
std::vector<std::string> Words(const std::string& theLine)
{
  std::vector<std::string> words;
  std::istringstream in(theLine);
  std::string word;
  while (in >> word)
    words.push_back(word);
  return words;
}

// The marker tokens of the preprocessing (kind markers) and of the final definition
const std::string kKindIf = "#DaliKindIf:";
const std::string kKindIfNot = "#DaliKindIfNot:";
const std::string kKindElse = "#DaliKindElse:";
const std::string kKindEndif = "#DaliKindEndif:";
const std::string kIf = "#DaliIf:";
const std::string kElse = "#DaliElse:";
const std::string kEndif = "#DaliEndif:";
const std::string kNote = "#DaliNote:localhour";

// A marker token: type ('I' kind if, 'N' kind if not, 'E' kind else, 'Z' kind endif, 'i', 'e',
// 'z' block markers, 'n' note) and number
bool ParseToken(const std::string& theToken, char& theType, int& theNumber)
{
  auto number = [&](const std::string& prefix, char type)
  {
    if (theToken.compare(0, prefix.size(), prefix) != 0)
      return false;
    const std::string rest = theToken.substr(prefix.size());
    if (!AllDigits(rest))
      return false;
    theType = type;
    theNumber = std::atoi(rest.c_str());
    return true;
  };
  if (theToken == kNote)
  {
    theType = 'n';
    theNumber = -1;
    return true;
  }
  return number(kKindIfNot, 'N') || number(kKindIf, 'I') || number(kKindElse, 'E') ||
         number(kKindEndif, 'Z') || number(kIf, 'i') || number(kElse, 'e') || number(kEndif, 'z');
}

struct Token
{
  std::size_t start = 0;
  std::size_t end = 0;
  char type = 0;
  int number = 0;
};

// The marker tokens of a text (tokens are separated by white space)
std::vector<Token> MarkerTokens(const std::string& theText)
{
  std::vector<Token> tokens;
  std::size_t pos = 0;
  while ((pos = theText.find("#Dali", pos)) != std::string::npos)
  {
    if (pos > 0 && !IsSpace(theText[pos - 1]))
    {
      pos += 5;
      continue;
    }
    std::size_t end = pos;
    while (end < theText.size() && !IsSpace(theText[end]))
      end++;
    Token token;
    token.start = pos;
    token.end = end;
    if (ParseToken(theText.substr(pos, end - pos), token.type, token.number))
      tokens.push_back(token);
    pos = end;
  }
  return tokens;
}

std::string BlockToken(char theType, int theBlock)
{
  if (theType == 'n')
    return kNote;
  const std::string& prefix = (theType == 'i' ? kIf : theType == 'e' ? kElse : kEndif);
  return prefix + std::to_string(theBlock);
}

using Items = std::vector<DaliConditionMarker::Item>;

bool IsMarkerItem(const DaliConditionMarker::Item& theItem)
{
  return theItem.type != 't';
}

// Partners (else, endif) of the if markers of well nested blocks; -1 for no else
struct Partners
{
  long e = -1;
  long z = -1;
};

std::map<std::size_t, Partners> PairBlocks(const Items& theItems)
{
  std::map<std::size_t, Partners> pairs;
  std::vector<std::size_t> stack;
  for (std::size_t i = 0; i < theItems.size(); i++)
  {
    const char t = theItems[i].type;
    if (t == 'i')
    {
      stack.push_back(i);
      pairs[i] = Partners();
    }
    else if ((t == 'e' || t == 'z') && !stack.empty())
    {
      if (t == 'e')
        pairs[stack.back()].e = static_cast<long>(i);
      else
      {
        pairs[stack.back()].z = static_cast<long>(i);
        stack.pop_back();
      }
    }
  }
  return pairs;
}

// The end of the object containing theIndex: the next top level item, or the else or end
// marker of an enclosing block (the enclosing blocks are whole objects when this is used)
std::size_t ObjectEnd(const std::vector<DaliConditionMarker::Item>& theItems, std::size_t theIndex)
{
  int depth = 0;
  for (std::size_t i = theIndex + 1; i < theItems.size(); i++)
  {
    const auto& item = theItems[i];
    if (item.top)
      return i;
    if (item.type == 'i')
      depth++;
    else if (item.type == 'e' && depth == 0)
      return i;
    else if (item.type == 'z')
    {
      if (depth == 0)
        return i;
      depth--;
    }
  }
  return theItems.size();
}

// Index of the first non-blank text item in [a, b) (markers skipped), or -1
long FirstContent(const Items& theItems, std::size_t a, std::size_t b)
{
  for (std::size_t i = a; i < b && i < theItems.size(); i++)
    if (!IsMarkerItem(theItems[i]) && !Blank(theItems[i].text))
      return static_cast<long>(i);
  return -1;
}

// After the marker at theIndex, the next content (markers are transparent) starts a top level
// object, or there is none
bool NextContentOk(const Items& theItems, std::size_t theIndex)
{
  long f = FirstContent(theItems, theIndex + 1, theItems.size());
  return f < 0 || theItems[f].top;
}

// The last top level item before theIndex, or theIndex if there is none
std::size_t LastTop(const Items& theItems, std::size_t theIndex)
{
  for (std::size_t i = theIndex; i > 0; i--)
    if (theItems[i - 1].top)
      return i - 1;
  return theIndex;
}

Json::Value WeekdaysJson(const std::bitset<7>& theDays)
{
  Json::Value days(Json::arrayValue);
  for (int i = 0; i < 7; i++)
    if (theDays[i])
      days.append(i + 1);
  return days;
}

Json::Value DatesJson(const std::bitset<366>& theDates)
{
  Json::Value dates(Json::arrayValue);
  for (const auto& r : DaliDateRanges(theDates))
    dates.append(r);
  return dates;
}

}  // namespace

// ----------------------------------------------------------------------
// Conditions
// ----------------------------------------------------------------------

bool DaliCondition::Holds(int theWeekday,
                          int theDayIndex,
                          int theHour,
                          const std::map<std::string, bool>& theSwitches) const
{
  bool ok = weekdays[theWeekday - 1] && dates[theDayIndex] && hours[theHour];
  if (ok && !sw.empty())
  {
    auto it = theSwitches.find(sw);
    ok = (it != theSwitches.end() && it->second);
  }
  return negated ? !ok : ok;
}

int DaliDayIndex(int theDay, int theMonth)
{
  if (theMonth < 1 || theMonth > 12 || theDay < 1 || theDay > kMonthDays[theMonth - 1])
    return -1;
  int index = theDay - 1;
  for (int m = 0; m < theMonth - 1; m++)
    index += kMonthDays[m];
  return index;
}

std::bitset<366> DaliDateRange(int theDay1, int theMonth1, int theDay2, int theMonth2)
{
  std::bitset<366> days;
  const int i1 = DaliDayIndex(theDay1, theMonth1);
  const int i2 = DaliDayIndex(theDay2, theMonth2);
  if (i1 < 0 || i2 < 0)
    throw std::runtime_error("Invalid date range");
  if (i2 > i1)
    for (int i = i1; i <= i2; i++)
      days.set(i);
  else
  {
    for (int i = i1; i < 366; i++)
      days.set(i);
    for (int i = 0; i <= i2; i++)
      days.set(i);
  }
  return days;
}

std::vector<std::string> DaliDateRanges(const std::bitset<366>& theDays)
{
  std::vector<std::string> ranges;
  if (theDays.all() || theDays.none())
    return ranges;
  int gap = 0;
  while (theDays[gap])
    gap++;
  // runs, scanning once around the year from the first day not in the set
  std::vector<std::pair<int, int>> runs;
  int start = -1;
  int previous = -1;
  for (int k = 1; k <= 366; k++)
  {
    const int i = (gap + k) % 366;
    if (theDays[i])
    {
      if (start < 0)
        start = i;
      previous = i;
    }
    else if (start >= 0)
    {
      runs.emplace_back(start, previous);
      start = -1;
    }
  }
  std::sort(runs.begin(), runs.end());
  for (const auto& r : runs)
    ranges.push_back(DayMonth(r.first) + "-" + DayMonth(r.second));
  return ranges;
}

bool DaliDirectiveCondition(const std::string& theBeginDirective,
                            DaliCondition& theCondition,
                            std::string& theNote)
{
  theCondition = DaliCondition();
  theNote.clear();
  const std::string& d = theBeginDirective;

  if (d == "#ifSnowPeriod")
    theCondition.sw = "snow_season";
  else if (d == "#ifWinterTime")
    theCondition.sw = "winter_time";
  else if (d == "#ifSummer")
    theCondition.sw = "summer";
  else if (d == "#ifPollenPeriod")
    theCondition.sw = "pollen_season";
  else if (d == "#ifPollenOrSnowPeriod")
  {
    theCondition.sw = "pollen_or_snow_season";
    theNote =
        "#ifPollenOrSnowPeriod has no Dali form (one switch per condition, no OR): converted as "
        "the switch pollen_or_snow_season of the settings file";
  }
  else if (d.rfind("#ifCondition", 0) == 0 && d.size() > 15)
  {
    const std::string mode = d.substr(12, 3);
    if (mode == "Hou")
    {
      // NFmiPressTimeDescription::PreProcessDefinition: the last two characters, else the last
      std::string number = d.substr(d.size() - 2);
      if (!AllDigits(number))
        number = d.substr(d.size() - 1);
      if (!AllDigits(number))
      {
        theNote = "Invalid hour directive " + d + " (qdpress ignores it)";
        return false;
      }
      const int hour = std::atoi(number.c_str());
      if (hour > 23)
      {
        theNote = "Hour directive " + d + " never holds (hour > 23): resolved as qdpress";
        return false;
      }
      theCondition.hours.reset();
      for (int h = hour; h < 24; h++)
        theCondition.hours.set(h);
    }
    else if (mode == "Day")
    {
      theCondition.weekdays.reset();
      std::string invalid;
      for (std::size_t pos = 15; pos + 2 <= d.size(); pos += 2)
      {
        const std::string code = d.substr(pos, 2);
        bool found = false;
        for (int i = 0; i < 7; i++)
          if (code == kDayCodes[i])
          {
            theCondition.weekdays.set(i);
            found = true;
          }
        if (!found)
          invalid += (invalid.empty() ? "" : ", ") + code;
      }
      if (!invalid.empty())
        theNote = "Invalid day names in " + d + " ignored as by qdpress: " + invalid;
      if (theCondition.weekdays.none())
      {
        theNote = "Day directive " + d + " has no valid days: resolved as qdpress";
        return false;
      }
    }
    else
    {
      // date: the last 9 characters DDMM-DDMM
      if (d.size() < 21 || d[d.size() - 5] != '-')
      {
        theNote = "Invalid date directive " + d + " (qdpress ignores it)";
        return false;
      }
      const std::string s1 = d.substr(d.size() - 9, 2);
      const std::string s2 = d.substr(d.size() - 7, 2);
      const std::string s3 = d.substr(d.size() - 4, 2);
      const std::string s4 = d.substr(d.size() - 2, 2);
      if (!AllDigits(s1) || !AllDigits(s2) || !AllDigits(s3) || !AllDigits(s4))
      {
        theNote = "Invalid date directive " + d + " (qdpress ignores it)";
        return false;
      }
      const int d1 = std::atoi(s1.c_str());
      const int m1 = std::atoi(s2.c_str());
      const int d2 = std::atoi(s3.c_str());
      const int m2 = std::atoi(s4.c_str());
      if (DaliDayIndex(d1, m1) < 0 || DaliDayIndex(d2, m2) < 0)
      {
        theNote = "Invalid date in " + d + ": resolved as qdpress";
        return false;
      }
      theCondition.dates = DaliDateRange(d1, m1, d2, m2);
    }
  }
  else
  {
    bool weekday = false;
    for (int i = 0; i < 7; i++)
      if (d == std::string("#if") + kWeekdayNames[i])
      {
        theCondition.weekdays.reset();
        theCondition.weekdays.set(i);
        weekday = true;
      }
    if (!weekday)
    {
      if (d != "#ifUnix")
        theNote = "Directive " + d + " has no Dali condition: resolved as qdpress for the run day";
      return false;
    }
  }
  return true;
}

bool DaliSatisfiable(const std::vector<DaliCondition>& theConditions)
{
  if (theConditions.empty())
    return true;

  // Equivalence classes of the values: equal membership in every condition
  auto classes = [&](int theCount, auto theMember)
  {
    std::vector<int> reps;
    std::set<std::vector<bool>> seen;
    for (int v = 0; v < theCount; v++)
    {
      std::vector<bool> signature;
      for (const auto& c : theConditions)
        signature.push_back(theMember(c, v));
      if (seen.insert(signature).second)
        reps.push_back(v);
    }
    return reps;
  };
  const auto weekdays =
      classes(7, [](const DaliCondition& c, int v) { return static_cast<bool>(c.weekdays[v]); });
  const auto days =
      classes(366, [](const DaliCondition& c, int v) { return static_cast<bool>(c.dates[v]); });
  const auto hours =
      classes(24, [](const DaliCondition& c, int v) { return static_cast<bool>(c.hours[v]); });

  std::vector<std::string> names;
  for (const auto& c : theConditions)
    if (!c.sw.empty() && std::find(names.begin(), names.end(), c.sw) == names.end())
      names.push_back(c.sw);
  if (names.size() > 16)
    throw std::runtime_error("Too many switches in one condition");

  for (unsigned long mask = 0; mask < (1UL << names.size()); mask++)
  {
    std::map<std::string, bool> switches;
    for (std::size_t i = 0; i < names.size(); i++)
      switches[names[i]] = ((mask >> i) & 1UL) != 0;
    for (int w : weekdays)
      for (int d : days)
        for (int h : hours)
        {
          bool all = true;
          for (const auto& c : theConditions)
            if (!c.Holds(w + 1, d, h, switches))
            {
              all = false;
              break;
            }
          if (all)
            return true;
        }
  }
  return false;
}

void DaliConditionOnRunDay(Json::Value& theJson)
{
  if (theJson.isMember("weekdays") || theJson.isMember("dates"))
    theJson["on"] = "run";
}

Json::Value DaliConditionToJson(const DaliCondition& theCondition)
{
  Json::Value json(Json::objectValue);
  if (!theCondition.weekdays.all())
    json["weekdays"] = WeekdaysJson(theCondition.weekdays);
  if (!theCondition.dates.all())
    json["dates"] = DatesJson(theCondition.dates);
  if (!theCondition.hours.all())
  {
    int lo = 0;
    while (lo < 24 && !theCondition.hours[lo])
      lo++;
    json["min_run_hour"] = lo;  // the hours of a directive are always lo..23
  }
  if (!theCondition.sw.empty())
    json["switch"] = theCondition.sw;
  if (theCondition.negated)
    json["not"] = true;
  DaliConditionOnRunDay(json);
  return json;
}

std::vector<Json::Value> DaliConditionJson(const std::vector<DaliCondition>& theConditions)
{
  std::bitset<7> weekdays;
  std::bitset<366> dates;
  std::bitset<24> hours;
  weekdays.set();
  dates.set();
  hours.set();
  std::vector<std::string> positive;
  std::vector<std::string> negative;
  std::vector<Json::Value> extras;

  auto add = [](std::vector<std::string>& theList, const std::string& theName)
  {
    if (std::find(theList.begin(), theList.end(), theName) == theList.end())
      theList.push_back(theName);
  };

  for (const auto& c : theConditions)
  {
    if (!c.negated)
    {
      weekdays &= c.weekdays;
      dates &= c.dates;
      hours &= c.hours;
      if (!c.sw.empty())
        add(positive, c.sw);
      continue;
    }
    const int keys = (c.weekdays.all() ? 0 : 1) + (c.dates.all() ? 0 : 1) +
                     (c.hours.all() ? 0 : 1) + (c.sw.empty() ? 0 : 1);
    if (keys == 0)
    {
      Json::Value never(Json::objectValue);
      never["not"] = true;
      extras.push_back(never);
    }
    else if (keys > 1)
      extras.push_back(DaliConditionToJson(c));
    else if (!c.weekdays.all())
      weekdays &= ~c.weekdays;
    else if (!c.dates.all())
      dates &= ~c.dates;
    else if (!c.hours.all())
      hours &= ~c.hours;
    else
      add(negative, c.sw);
  }

  Json::Value first(Json::objectValue);
  std::vector<Json::Value> rest;
  if (!weekdays.all())
    first["weekdays"] = WeekdaysJson(weekdays);
  if (!dates.all())
    first["dates"] = DatesJson(dates);
  if (!hours.all())
  {
    int lo = 0;
    while (lo < 24 && !hours[lo])
      lo++;
    int hi = 23;
    while (hi >= 0 && !hours[hi])
      hi--;
    if (lo > 0 && lo < 24)
      first["min_run_hour"] = lo;
    if (hi < 23)
    {
      Json::Value upper(Json::objectValue);
      upper["min_run_hour"] = hi + 1;
      upper["not"] = true;
      rest.push_back(upper);
    }
  }
  for (std::size_t i = 0; i < positive.size(); i++)
  {
    if (i == 0)
      first["switch"] = positive[i];
    else
    {
      Json::Value c(Json::objectValue);
      c["switch"] = positive[i];
      rest.push_back(c);
    }
  }
  for (const auto& name : negative)
  {
    Json::Value c(Json::objectValue);
    c["switch"] = name;
    c["not"] = true;
    rest.push_back(c);
  }
  for (const auto& e : extras)
    rest.push_back(e);

  DaliConditionOnRunDay(first);

  std::vector<Json::Value> result;
  if (first.empty() && rest.empty())
    return result;
  if (first.empty())
  {
    first = rest.front();
    rest.erase(rest.begin());
  }
  result.push_back(first);
  for (const auto& r : rest)
    result.push_back(r);
  return result;
}

bool DaliWeekdayGuard(const std::string& theLatin1Text,
                      std::string& theSwitch,
                      std::string& theNote)
{
  theSwitch.clear();
  theNote.clear();
  // NFmiPressTimeDescription::WeekdayDirectiveActive
  std::size_t pos = std::string::npos;
  for (const char* name : {"#Viikonp\344iv\344", "#viikonp\344iv\344", "#Weekday", "#weekday"})
  {
    pos = theLatin1Text.find(name);
    if (pos != std::string::npos)
      break;
  }
  if (pos == std::string::npos)
    return false;
  std::size_t eol = theLatin1Text.find('\n', pos);
  std::string line = theLatin1Text.substr(pos, eol == std::string::npos ? eol : eol - pos);
  auto words = Words(line);
  if (words.size() < 3)
  {
    theNote = "Invalid #Weekday line: weekday directives resolved as qdpress for the run day";
    return true;
  }
  const std::string mode = DaliJson::Latin1ToLower(words[1]);
  const std::string season = DaliJson::Latin1ToLower(words[2]);
  if (mode != "onlyin" && mode != "vainkun")
  {
    theNote = "#Weekday " + words[1] + " " + words[2] +
              " has no Dali form: weekday directives resolved as qdpress for the run day";
    return true;
  }
  if (season == "summer" || season == "kes\344")
    theSwitch = "summer";
  else if (season == "snowperiod" || season == "lumikausi")
    theSwitch = "snow_season";
  else if (season == "pollenperiod" || season == "siitep\366lykausi")
    theSwitch = "pollen_season";
  else if (season == "wintertime" || season == "talviaika")
    theSwitch = "winter_time";
  else
    theNote = "#Weekday " + words[1] + " " + words[2] +
              " has no Dali form: weekday directives resolved as qdpress for the run day";
  return true;
}

// ----------------------------------------------------------------------
// Settings
// ----------------------------------------------------------------------

Json::Value DaliSettings(const std::string& theLatin1SeasonStatus,
                         std::vector<std::string>& theNotes)
{
  // qdpress built-in periods (NFmiPressProduct::ReadSeasonsStatus: start <= day < stop)
  const std::map<std::string, std::bitset<366>> defaults = {
      {"summer", DaliDateRange(31, 5, 30, 8)},
      {"pollen_season", DaliDateRange(31, 3, 30, 8)},
      {"snow_season", DaliDateRange(15, 10, 9, 5)}};
  std::map<std::string, std::string> values = {{"winter_time", "default"},
                                               {"summer", "default"},
                                               {"pollen_season", "default"},
                                               {"snow_season", "default"}};
  Json::Value variables(Json::objectValue);

  std::istringstream in(theLatin1SeasonStatus);
  std::string line;
  while (std::getline(in, line))
  {
    if (!line.empty() && line.back() == '\r')
      line.pop_back();
    if (line.rfind("END", 0) == 0 || line.rfind("LOPPU", 0) == 0)
      break;
    if (line.empty() || line[0] == '#' || line.rfind("//", 0) == 0 || line.size() < 6)
      continue;
    const auto words = Words(line);
    if (words.size() < 2)
      continue;
    const std::string key = DaliJson::Latin1ToLower(words[0]);
    const std::string key4 = key.substr(0, 4);
    const std::string value2 = DaliJson::Latin1ToLower(words[1].substr(0, 2));
    std::string value;
    if (value2 == "ye" || value2 == "on" || value2 == "om" || value2 == "ow")
      value = "on";
    else if (value2 == "of" || value2 == "no" || value2 == "ei")
      value = "off";
    else if (value2 == "de" || value2 == "ol")
      value = "default";

    std::string name;
    if (key == "wintertime" || key == "talviaika")
      name = "winter_time";
    else if (key4 == "summ" || key4 == "kes\344")
      name = "summer";
    else if (key4 == "poll" || key4 == "siit")
      name = "pollen_season";
    else if (key4 == "snow" || key4 == "lumi")
      name = "snow_season";
    if (!name.empty())
    {
      if (!value.empty())
        values[name] = value;
      continue;
    }

    if (key4 == "muut" || key4 == "vari")
    {
      if (words.size() >= 3 && words[1].rfind("$#", 0) == 0)
      {
        char* end = nullptr;
        const double v = std::strtod(words[2].c_str(), &end);
        if (end != words[2].c_str())
          variables[DaliJson::Latin1ToUtf8(words[1].substr(2))] = v;
      }
      continue;
    }
    if (value == "default")
      continue;
    if (key4 == "hour" || key4 == "tunt")
      theNotes.push_back("season_status.txt forces the hour " + words[1] +
                         ": use the Dali request parameter runtime");
    else if (key4 == "day_" || key4 == "date" || key4 == "p\344iv")
      theNotes.push_back("season_status.txt forces the day " + words[1] +
                         ": use the Dali request time");
    else if (key4 == "mont" || key4 == "kuuk")
      theNotes.push_back("season_status.txt forces the month " + words[1] +
                         ": use the Dali request time");
    else if (key4 == "week" || key4 == "viik")
      theNotes.push_back("season_status.txt forces the weekday " + words[1] +
                         ": use the Dali request time");
    else if (key4 == "offs" || key4 == "adva" || key4 == "enna")
      theNotes.push_back("season_status.txt sets Ennakko " + words[1] +
                         ": use the Dali request parameter dayshift");
  }
  for (auto& n : theNotes)
    n = DaliJson::Latin1ToUtf8(n);

  Json::Value switches(Json::objectValue);
  for (const auto& kv : values)
  {
    Json::Value s(Json::objectValue);
    s["value"] = kv.second;
    auto it = defaults.find(kv.first);
    if (it != defaults.end())
      s["default_dates"] = DatesJson(it->second);
    switches[kv.first] = s;
  }
  // #ifPollenOrSnowPeriod (qdpress pollenOrSnow = pollen || snow)
  {
    const std::string& p = values["pollen_season"];
    const std::string& s = values["snow_season"];
    Json::Value both(Json::objectValue);
    if (p == "on" || s == "on")
      both["value"] = "on";
    else if (p == "off" && s == "off")
      both["value"] = "off";
    else
      both["value"] = "default";
    std::bitset<366> days;
    if (p != "off")
      days |= defaults.at("pollen_season");
    if (s != "off")
      days |= defaults.at("snow_season");
    if (days.any())
      both["default_dates"] = DatesJson(days);
    switches["pollen_or_snow_season"] = both;
  }
  theNotes.push_back(
      "qdpress's built-in snow period (Lumikausi OLETUS, 15.10.-10.5.) compares dates of the "
      "same year and never holds; settings.json gives snow_season the documented period");

  Json::Value settings(Json::objectValue);
  settings["switches"] = switches;
  settings["variables"] = variables;
  return settings;
}

// ----------------------------------------------------------------------
// Marker mode
// ----------------------------------------------------------------------

bool DaliConditionMarker::IsMarker(const std::string& theToken)
{
  char type = 0;
  int number = 0;
  return ParseToken(theToken, type, number) && std::islower(static_cast<unsigned char>(type));
}

bool DaliConditionMarker::ParseMarker(const std::string& theToken, char& theRole, int& theBlock)
{
  char type = 0;
  int number = 0;
  if (!ParseToken(theToken, type, number) || !std::islower(static_cast<unsigned char>(type)))
    return false;
  theRole = type;
  theBlock = number;
  return true;
}

void DaliConditionMarker::AddNote(const std::string& theNote)
{
  if (std::find(itsNotes.begin(), itsNotes.end(), theNote) == itsNotes.end())
    itsNotes.push_back(theNote);
}

void DaliConditionMarker::CountVariables(const std::string& theText,
                                         const std::map<std::string, std::string>& theMap)
{
  for (const auto& kv : theMap)
  {
    std::size_t n = 0;
    for (auto pos = theText.find(kv.first); pos != std::string::npos;
         pos = theText.find(kv.first, pos + kv.first.size()))
      n++;
    if (n > 0)
      itsVariableUses[kv.first] += n;
  }
}

void DaliConditionMarker::Mark(std::string& theText,
                               const DaliCondition& theCondition,
                               const std::string& theBeginDirective,
                               const std::string& theNotBeginDirective,
                               const std::string& theEndDirective,
                               const std::string& theElseDirective,
                               const std::string& theNote)
{
  std::size_t kind = 0;
  while (kind < itsKinds.size() && itsKinds[kind].begin != theBeginDirective)
    kind++;
  if (kind == itsKinds.size())
  {
    Kind k;
    k.condition = theCondition;
    k.begin = theBeginDirective;
    k.note = theNote;
    itsKinds.push_back(k);
  }
  const std::string n = std::to_string(kind);

  std::string out;
  out.reserve(theText.size() + 64);
  std::size_t pos = 0;
  while (pos < theText.size())
  {
    if (IsSpace(theText[pos]))
    {
      out += theText[pos++];
      continue;
    }
    std::size_t end = pos;
    while (end < theText.size() && !IsSpace(theText[end]))
      end++;
    const std::string token = theText.substr(pos, end - pos);
    if (token == theBeginDirective)
      out += kKindIf + n;
    else if (!theNotBeginDirective.empty() && token == theNotBeginDirective)
      out += kKindIfNot + n;
    else if (token == theElseDirective)
      out += kKindElse + n;
    else if (token == theEndDirective)
      out += kKindEndif + n;
    else
      out += token;
    pos = end;
  }
  theText.swap(out);
}

std::vector<DaliConditionMarker::Item> DaliConditionMarker::Split(
    const std::string& theText, const std::vector<std::size_t>& theStarts)
{
  const auto tokens = MarkerTokens(theText);
  std::set<std::size_t> cuts = {0, theText.size()};
  std::map<std::size_t, Token> markers;
  for (const auto& t : tokens)
  {
    cuts.insert(t.start);
    cuts.insert(t.end);
    markers[t.start] = t;
  }
  std::set<std::size_t> starts;
  for (auto s : theStarts)
    if (s < theText.size())
    {
      cuts.insert(s);
      starts.insert(s);
    }

  Items items;
  std::vector<std::size_t> points(cuts.begin(), cuts.end());
  for (std::size_t i = 0; i + 1 < points.size(); i++)
  {
    const std::size_t a = points[i];
    const std::size_t b = points[i + 1];
    Item item;
    item.text = theText.substr(a, b - a);
    auto m = markers.find(a);
    if (m != markers.end() && m->second.end == b)
    {
      item.type = m->second.type;
      item.block = m->second.number;
    }
    else
      item.top = (starts.count(a) > 0);
    items.push_back(item);
  }
  return items;
}

std::string DaliConditionMarker::Join(const std::vector<Item>& theItems)
{
  std::string text;
  for (const auto& item : theItems)
    text += item.text;
  return text;
}

bool DaliConditionMarker::RunValue(const DaliCondition& theCondition) const
{
  int day = DaliDayIndex(itsRunValues.day, itsRunValues.month);
  if (day < 0)
    day = 0;
  int weekday = std::min(7, std::max(1, itsRunValues.weekday));
  int hour = std::min(23, std::max(0, itsRunValues.hour));
  return theCondition.Holds(weekday, day, hour, itsRunValues.switches);
}

// Keeps one branch of the block whose if marker is at theIf
bool DaliConditionMarker::Resolve(std::vector<Item>& theItems,
                                  std::size_t theIf,
                                  bool theKeepIf) const
{
  auto pairs = PairBlocks(theItems);
  auto it = pairs.find(theIf);
  if (it == pairs.end() || it->second.z < 0)
    return false;
  const auto e = it->second.e;
  const auto z = static_cast<std::size_t>(it->second.z);
  std::vector<bool> drop(theItems.size(), false);
  drop[theIf] = true;
  drop[z] = true;
  if (theKeepIf)
  {
    if (e >= 0)
      for (auto i = static_cast<std::size_t>(e); i < z; i++)
        drop[i] = true;
  }
  else
  {
    const std::size_t stop = (e >= 0 ? static_cast<std::size_t>(e) : z);
    for (std::size_t i = theIf; i <= stop; i++)
      drop[i] = true;
  }
  Items kept;
  for (std::size_t i = 0; i < theItems.size(); i++)
    if (!drop[i])
      kept.push_back(theItems[i]);
  theItems.swap(kept);
  return true;
}

std::string DaliConditionMarker::Finish(const std::string& thePreprocessed)
{
  Items items = Split(thePreprocessed, {});

  // Pair the kind markers like the qdpress preprocessor: a begin with the first else or end of
  // its kind after it, an else with the first end after it; other ends are removed
  struct Open
  {
    std::size_t begin = 0;
    long otherwise = -1;
    bool negated = false;
  };
  std::map<int, Open> open;
  std::vector<bool> drop(items.size(), false);
  std::size_t stray = 0;
  for (std::size_t i = 0; i < items.size(); i++)
  {
    auto& item = items[i];
    const int k = item.block;
    switch (item.type)
    {
      case 'I':
      case 'N':
        if (open.count(k) > 0)
        {
          AddNote("Nested " + DaliJson::Latin1ToUtf8(itsKinds.at(k).begin) +
                  " inside a block of the same kind: the inner directive is ignored (qdpress "
                  "pairs it with the first end)");
          drop[i] = true;
        }
        else
        {
          Open o;
          o.begin = i;
          o.negated = (item.type == 'N');
          open[k] = o;
        }
        break;
      case 'E':
        if (open.count(k) > 0 && open[k].otherwise < 0)
          open[k].otherwise = static_cast<long>(i);
        else
        {
          drop[i] = true;
          stray++;
        }
        break;
      case 'Z':
        if (open.count(k) > 0)
        {
          const auto& o = open[k];
          Block block;
          block.condition = (o.negated ? itsKinds.at(k).condition.Not() : itsKinds.at(k).condition);
          block.directive = itsKinds.at(k).begin;
          block.hasElse = (o.otherwise >= 0);
          block.disposition = "condition";
          if (!itsKinds.at(k).note.empty())
            AddNote(itsKinds.at(k).note);
          const int id = static_cast<int>(itsBlocks.size());
          itsBlocks.push_back(block);
          items[o.begin].type = 'i';
          items[o.begin].block = id;
          if (o.otherwise >= 0)
          {
            items[o.otherwise].type = 'e';
            items[o.otherwise].block = id;
          }
          item.type = 'z';
          item.block = id;
          open.erase(k);
        }
        else
        {
          drop[i] = true;
          stray++;
        }
        break;
      default:
        break;
    }
  }
  for (const auto& kv : open)
  {
    AddNote(DaliJson::Latin1ToUtf8(itsKinds.at(kv.first).begin) +
            " without an end directive: the directive is ignored");
    drop[kv.second.begin] = true;
    if (kv.second.otherwise >= 0)
      drop[kv.second.otherwise] = true;
  }
  if (stray > 0)
    AddNote(std::to_string(stray) +
            " else/end directive(s) without a begin directive removed (as qdpress does)");
  {
    Items kept;
    for (std::size_t i = 0; i < items.size(); i++)
      if (!drop[i])
        kept.push_back(items[i]);
    items.swap(kept);
  }

  // Blocks of different kinds must nest; a crossing block is resolved for the run day
  for (bool again = true; again;)
  {
    again = false;
    std::vector<int> stack;
    for (std::size_t i = 0; i < items.size() && !again; i++)
    {
      const auto& item = items[i];
      if (item.type == 'i')
        stack.push_back(item.block);
      else if (item.type == 'e' || item.type == 'z')
      {
        if (!stack.empty() && stack.back() == item.block)
        {
          if (item.type == 'z')
            stack.pop_back();
          continue;
        }
        // crossing: resolve this block as qdpress for the run day
        const int b = item.block;
        std::size_t ifIndex = 0;
        while (!(items[ifIndex].type == 'i' && items[ifIndex].block == b))
          ifIndex++;
        // a crossing block cannot be paired by the stack: drop the other branch by hand
        const bool keep = RunValue(itsBlocks[b].condition);
        std::size_t e = items.size();
        std::size_t z = items.size();
        for (std::size_t j = ifIndex + 1; j < items.size(); j++)
          if (items[j].block == b && items[j].type == 'e')
            e = j;
          else if (items[j].block == b && items[j].type == 'z')
          {
            z = j;
            break;
          }
        std::vector<bool> d(items.size(), false);
        d[ifIndex] = true;
        d[z] = true;
        if (e < z)
          d[e] = true;
        Items kept;
        // keep the markers of other blocks inside the dropped branch (they stay paired)
        const std::size_t from = keep ? e : ifIndex;
        const std::size_t to = keep ? z : std::min(e, z);
        for (std::size_t j = 0; j < items.size(); j++)
        {
          const bool inDropped = (j > from && j < to && from < z);
          if (d[j] || (inDropped && !IsMarkerItem(items[j])))
            continue;
          kept.push_back(items[j]);
        }
        items.swap(kept);
        itsBlocks[b].disposition = "resolved";
        AddNote("Block " + DaliJson::Latin1ToUtf8(itsBlocks[b].directive) +
                " crosses another block: resolved as qdpress for the run day (" +
                (keep ? "if" : "else") + " branch)");
        again = true;
      }
    }
  }

  // Drop empty blocks (the declarations of #ifCondition... directives used in includes)
  for (bool again = true; again;)
  {
    again = false;
    auto pairs = PairBlocks(items);
    for (const auto& kv : pairs)
    {
      if (kv.second.z < 0)
        continue;
      bool empty = true;
      const int b = items[kv.first].block;
      for (auto i = kv.first + 1; i < static_cast<std::size_t>(kv.second.z); i++)
        if (!IsMarkerItem(items[i]) && !Blank(items[i].text))
          empty = false;
        else if (IsMarkerItem(items[i]) && items[i].block != b)
          empty = false;  // nested blocks are dropped first
      if (!empty)
        continue;
      itsBlocks[b].disposition = "empty";
      Resolve(items, kv.first, true);
      again = true;
      break;
    }
  }

  // The winter time idiom "#ifWinterTime Hour = 22 #else Hour = 21 #endif": 00 local time,
  // one object with a local hour
  for (bool again = true; again;)
  {
    again = false;
    auto pairs = PairBlocks(items);
    for (const auto& kv : pairs)
    {
      const int b = items[kv.first].block;
      const auto& block = itsBlocks[b];
      if (block.condition.sw != "winter_time" || block.condition.negated || kv.second.e < 0 ||
          !block.condition.weekdays.all() || !block.condition.dates.all() ||
          !block.condition.hours.all())
        continue;
      const auto e = static_cast<std::size_t>(kv.second.e);
      const auto z = static_cast<std::size_t>(kv.second.z);
      if (e != kv.first + 2 || z != e + 2)
        continue;  // one text item per branch
      const auto a = Words(items[kv.first + 1].text);
      const auto w = Words(items[e + 1].text);
      if (a.size() != 3 || w.size() != 3 || a[1] != "=" || w[1] != "=" ||
          DaliJson::Latin1ToLower(a[0]) != DaliJson::Latin1ToLower(w[0]) || !AllDigits(a[2]) ||
          !AllDigits(w[2]))
        continue;
      const std::string key = DaliJson::Latin1ToLower(a[0]);
      if (key != "hour" && key != "tunti")
        continue;
      const int winter = std::atoi(a[2].c_str());
      const int summer = std::atoi(w[2].c_str());
      if ((winter + 23) % 24 != summer)
        continue;
      // keep the winter branch (UTC = local - 2) and a note for the writer
      Item note;
      note.type = 'n';
      note.text = kNote;
      itsBlocks[b].disposition = "idiom";
      Resolve(items, kv.first, true);
      // the kept text is now at kv.first: put the note after it
      items.insert(items.begin() + static_cast<long>(kv.first) + 1, note);
      Item space;
      space.text = " ";
      items.insert(items.begin() + static_cast<long>(kv.first) + 1, space);
      again = true;
      break;
    }
  }

  // Block markers with their final numbers
  for (auto& item : items)
    if (item.type == 'i' || item.type == 'e' || item.type == 'z' || item.type == 'n')
      item.text = BlockToken(item.type, item.block);

  itsMarked = Join(items);
  std::string blanked;
  for (const auto& item : items)
    blanked += (IsMarkerItem(item) ? std::string(item.text.size(), ' ') : item.text);
  return blanked;
}

bool DaliConditionMarker::Prune(std::vector<Item>& theItems)
{
  std::vector<std::pair<int, bool>> stack;  // block, in the else branch
  for (std::size_t i = 0; i < theItems.size(); i++)
  {
    const auto& item = theItems[i];
    if (item.type == 'i')
    {
      std::vector<DaliCondition> context;
      for (const auto& s : stack)
        context.push_back(s.second ? itsBlocks[s.first].condition.Not()
                                   : itsBlocks[s.first].condition);
      const auto& c = itsBlocks[item.block].condition;
      auto withIf = context;
      withIf.push_back(c);
      auto withElse = context;
      withElse.push_back(c.Not());
      const bool ifPossible = DaliSatisfiable(withIf);
      const bool elsePossible = DaliSatisfiable(withElse);
      if (!ifPossible || !elsePossible)
      {
        Resolve(theItems, i, ifPossible);
        return true;
      }
      stack.emplace_back(item.block, false);
    }
    else if (item.type == 'e' && !stack.empty())
      stack.back().second = true;
    else if (item.type == 'z' && !stack.empty())
      stack.pop_back();
  }
  return false;
}

bool DaliConditionMarker::HoistOne(std::vector<Item>& theItems)
{
  const auto pairs = PairBlocks(theItems);
  for (const auto& kv : pairs)
  {
    const std::size_t i = kv.first;
    const long e = kv.second.e;
    const auto z = static_cast<std::size_t>(kv.second.z);
    if (kv.second.z < 0)
      continue;
    const bool suffixOk = NextContentOk(theItems, z);
    if (NextContentOk(theItems, i) && (e < 0 || NextContentOk(theItems, e)) && suffixOk)
      continue;  // whole objects

    // The region to duplicate: whole top level objects around the block
    const std::size_t aEnd = (e >= 0 ? static_cast<std::size_t>(e) : z);
    const long fa = FirstContent(theItems, i + 1, aEnd);
    const long fb = (e >= 0 ? FirstContent(theItems, e + 1, z) : -1);
    const bool startOk = (fa < 0 || theItems[fa].top) && (fb < 0 || theItems[fb].top) &&
                         (suffixOk || (fa >= 0 && fb >= 0));
    std::size_t p = (startOk ? i : LastTop(theItems, i));
    std::size_t q = (suffixOk ? z + 1 : ObjectEnd(theItems, z));
    const int id = theItems[i].block;

    // A block of page level settings (no object before it) cannot be made whole objects
    auto resolve = [&]()
    {
      AddNote("Block " + DaliJson::Latin1ToUtf8(itsBlocks[id].directive) +
              " is not made of whole objects and no object encloses it (page level settings?): "
              "resolved as qdpress for the run day");
      itsBlocks[id].disposition = "resolved";
      Resolve(theItems, i, RunValue(itsBlocks[id].condition));
      return true;
    };
    if (p == i && !startOk)
      return resolve();

    // Do not cut other blocks
    for (bool again = true; again;)
    {
      again = false;
      for (const auto& other : pairs)
      {
        if (other.first == i || other.second.z < 0)
          continue;
        std::vector<std::size_t> markers = {other.first, static_cast<std::size_t>(other.second.z)};
        if (other.second.e >= 0)
          markers.push_back(static_cast<std::size_t>(other.second.e));
        std::size_t inside = 0;
        for (auto m : markers)
          if (m >= p && m < q)
            inside++;
        if (inside == 0 || inside == markers.size())
          continue;
        const std::size_t oz = static_cast<std::size_t>(other.second.z);
        const std::size_t np = std::min(p, LastTop(theItems, other.first));
        const std::size_t nq =
            std::max(q, NextContentOk(theItems, oz) ? oz + 1 : ObjectEnd(theItems, oz));
        if (np != p || nq != q)
        {
          p = np;
          q = nq;
          again = true;
        }
      }
    }

    if (p != i && !theItems[p].top)
      return resolve();

    // prefix [p, i), A (i, aEnd), B (e, z), suffix (z, q)
    Items prefix(theItems.begin() + static_cast<long>(p), theItems.begin() + static_cast<long>(i));
    Items a(theItems.begin() + static_cast<long>(i) + 1,
            theItems.begin() + static_cast<long>(aEnd));
    Items b;
    if (e >= 0)
      b.assign(theItems.begin() + e + 1, theItems.begin() + static_cast<long>(z));
    Items suffix(theItems.begin() + static_cast<long>(z) + 1,
                 theItems.begin() + static_cast<long>(q));

    Item ifItem;
    ifItem.type = 'i';
    ifItem.block = id;
    ifItem.text = BlockToken('i', id);
    Item elseItem = ifItem;
    elseItem.type = 'e';
    elseItem.text = BlockToken('e', id);
    Item endItem = ifItem;
    endItem.type = 'z';
    endItem.text = BlockToken('z', id);
    Item newline;
    newline.text = "\n";

    auto blank = [](const Items& theList)
    {
      for (const auto& item : theList)
        if (IsMarkerItem(item) || !Blank(item.text))
          return false;
      return true;
    };

    Items out(theItems.begin(), theItems.begin() + static_cast<long>(p));
    out.push_back(newline);
    out.push_back(ifItem);
    out.push_back(newline);
    out.insert(out.end(), prefix.begin(), prefix.end());
    out.insert(out.end(), a.begin(), a.end());
    out.insert(out.end(), suffix.begin(), suffix.end());
    Items second = prefix;
    second.insert(second.end(), b.begin(), b.end());
    second.insert(second.end(), suffix.begin(), suffix.end());
    if (!blank(second))
    {
      out.push_back(newline);
      out.push_back(elseItem);
      out.push_back(newline);
      out.insert(out.end(), second.begin(), second.end());
    }
    out.push_back(newline);
    out.push_back(endItem);
    out.push_back(newline);
    out.insert(out.end(), theItems.begin() + static_cast<long>(q), theItems.end());
    theItems.swap(out);

    itsBlocks[id].disposition = "hoisted";
    itsHoists++;
    return true;
  }
  return false;
}

void DaliConditionMarker::Hoist(const std::vector<std::size_t>& theStarts)
{
  Items items = Split(itsMarked, theStarts);

  const std::size_t kMaxHoists = 1000;
  while (true)
  {
    while (Prune(items))
    {
    }
    if (itsHoists >= kMaxHoists)
    {
      // give up: resolve the remaining attribute level blocks for the run day
      bool resolved = false;
      const auto pairs = PairBlocks(items);
      for (const auto& kv : pairs)
      {
        const auto z = static_cast<std::size_t>(kv.second.z);
        if (NextContentOk(items, kv.first) &&
            (kv.second.e < 0 || NextContentOk(items, static_cast<std::size_t>(kv.second.e))) &&
            NextContentOk(items, z))
          continue;
        const int b = items[kv.first].block;
        AddNote("Too many duplicated objects: block " +
                DaliJson::Latin1ToUtf8(itsBlocks[b].directive) +
                " resolved as qdpress for the run day");
        itsBlocks[b].disposition = "resolved";
        Resolve(items, kv.first, RunValue(itsBlocks[b].condition));
        resolved = true;
        break;
      }
      if (!resolved)
        break;
      continue;
    }
    if (items.size() > 1000000)
      throw std::runtime_error(
          "Duplicating the objects of #if blocks made the definition too large");
    if (!HoistOne(items))
      break;
  }

  // Notes before the top level keyword of their object
  for (std::size_t n = 0; n < items.size(); n++)
  {
    if (items[n].type != 'n')
      continue;
    std::size_t t = n;
    while (t > 0 && !items[t - 1].top && !(IsMarkerItem(items[t - 1]) && items[t - 1].type != 'n'))
      t--;
    if (t > 0 && items[t - 1].top)
    {
      Item note = items[n];
      items.erase(items.begin() + static_cast<long>(n));
      Item newline;
      newline.text = "\n";
      items.insert(items.begin() + static_cast<long>(t - 1), newline);
      items.insert(items.begin() + static_cast<long>(t - 1), note);
      items.insert(items.begin() + static_cast<long>(t - 1), newline);
      n += 2;
    }
  }

  for (auto& block : itsBlocks)
    block.copies = 0;
  for (const auto& item : items)
    if (item.type == 'i')
      itsBlocks[item.block].copies++;
  for (auto& block : itsBlocks)
    if (block.copies == 0 && (block.disposition == "condition" || block.disposition == "hoisted"))
      block.disposition = "pruned";  // impossible inside the enclosing blocks

  itsFinal = Join(items);
  itsHasFinal = true;
}

// ======================================================================
