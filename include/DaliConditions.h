// ======================================================================
/*!
 * \file
 * \brief qdpress #if blocks as Dali conditions (the qdpress -J converter)
 *
 * In -J mode the preprocessor keeps the season, date, hour and weekday
 * conditionals of a definition instead of resolving them for the run day
 * (NFmiPressTimeDescription::PreProcessDefinition calls
 * DaliConditionMarker::Mark instead of stripping): every directive becomes
 * a marker token. Finish() pairs the markers into blocks like the qdpress
 * preprocessor does, drops empty blocks and rewrites the winter time
 * "Hour = 22 / 21" idiom. The parser then reads the definition once with
 * the markers blanked (the probe) to learn where the top level objects
 * start, and Hoist() duplicates every object that contains a block not
 * made of whole top level objects (attribute level blocks) once per
 * branch, so that every block in the final definition is made of whole
 * objects. The final parse sees the markers at the top level only
 * (NFmiPressProduct::ConvertDefText); NFmiDaliWriter gives every object
 * the conjunction of its open blocks as the Dali "condition" of its group.
 * See docs/Converter.md and the WMS docs/press-layers.md 9.6.
 */
// ======================================================================

#pragma once

#include <json/json.h>
#include <bitset>
#include <cstddef>
#include <map>
#include <string>
#include <vector>

// ----------------------------------------------------------------------
/*!
 * A Dali condition (AND of the keys, optionally negated) as the sets of
 * weekdays, days of the year and run hours where it holds, plus a switch.
 */
// ----------------------------------------------------------------------

struct DaliCondition
{
  std::bitset<7> weekdays;  // bit i: ISO weekday i + 1 (Monday = 1)
  std::bitset<366> dates;   // day of a leap year, 0 = 1.1., 59 = 29.2.
  std::bitset<24> hours;    // hours of the run time in press.tz
  std::string sw;           // switch name, empty = none
  bool negated = false;

  DaliCondition()
  {
    weekdays.set();
    dates.set();
    hours.set();
  }

  // No keys (holds always, or never when negated)
  bool Empty() const { return weekdays.all() && dates.all() && hours.all() && sw.empty(); }
  bool Holds(int theWeekday,
             int theDayIndex,
             int theHour,
             const std::map<std::string, bool>& theSwitches) const;
  DaliCondition Not() const
  {
    DaliCondition c = *this;
    c.negated = !c.negated;
    return c;
  }
};

// Day of a leap year (0-365) of a day and month, -1 if invalid (29.2. is valid)
int DaliDayIndex(int theDay, int theMonth);

// The days of the qdpress #ifConditionDateDDMM-DDMM range: inclusive, an end not after the start
// wraps the year (NFmiPressTimeDescription::PreProcessDefinition)
std::bitset<366> DaliDateRange(int theDay1, int theMonth1, int theDay2, int theMonth2);

// A set of days as Dali "ddmm-ddmm" ranges (a range over the new year wraps); empty for all days
std::vector<std::string> DaliDateRanges(const std::bitset<366>& theDays);

// ----------------------------------------------------------------------
/*!
 * The condition of a qdpress begin directive (#ifSnowPeriod, #ifWinterTime,
 * #ifSummer, #ifPollenPeriod, #ifPollenOrSnowPeriod, #ifConditionHourN,
 * #ifConditionDay<Mo|Tu|We|Th|Fr|Sa|Su...>, #ifConditionDateDDMM-DDMM,
 * #ifMonday ... #ifSunday). False (and theNote) when the directive has no
 * Dali condition (#ifUnix, unknown or invalid directives); theNote may also
 * be set for a translated directive (e.g. invalid day names that qdpress
 * ignores).
 */
// ----------------------------------------------------------------------

bool DaliDirectiveCondition(const std::string& theBeginDirective,
                            DaliCondition& theCondition,
                            std::string& theNote);

// True if some weekday, date, run hour and switch values make all the conditions hold
bool DaliSatisfiable(const std::vector<DaliCondition>& theConditions);

// Dali "condition" objects whose AND is the AND of theConditions, the first one for the
// object's own group, the others for nested groups (one Dali condition has one switch and one
// "not"). Weekday and date negations are complemented, run hour limits become min_run_hour (with
// "not" for an upper limit), weekdays and dates with "on": "run". Empty if the conjunction always
// holds.
std::vector<Json::Value> DaliConditionJson(const std::vector<DaliCondition>& theConditions);

// One condition as a Dali "condition" object (keys and "not")
Json::Value DaliConditionToJson(const DaliCondition& theCondition);

// Adds "on": "run" to a Dali condition with weekdays or dates: qdpress evaluates its weekday and
// date directives on the wall clock run day (-s shifts only the data days)
void DaliConditionOnRunDay(Json::Value& theJson);

// ----------------------------------------------------------------------
/*!
 * inc/season_status.txt (ISO-8859-1) as the Dali customer settings file
 * (press-layers.md 9.6 "settings"): Lumikausi, Talviaika, Kesä,
 * Siitepölykausi as the switches snow_season, winter_time, summer,
 * pollen_season (plus pollen_or_snow_season for #ifPollenOrSnowPeriod)
 * with value on/off/default and qdpress's built-in default periods as
 * default_dates; "Muuttuja $#X v" as variables X. Forced weekday, hour,
 * day, month and Ennakko have no settings equivalent and are notes.
 */
// ----------------------------------------------------------------------

Json::Value DaliSettings(const std::string& theLatin1SeasonStatus,
                         std::vector<std::string>& theNotes);

// The "#Weekday OnlyIn|OnlyOutside <season>" line of a definition
// (NFmiPressTimeDescription::WeekdayDirectiveActive): false if there is none. theSwitch is the
// switch for "OnlyIn" with snowperiod, summer, pollenperiod or wintertime; empty (and theNote)
// when the guard has no Dali form (OnlyOutside, summertime, errors).
bool DaliWeekdayGuard(const std::string& theLatin1Text,
                      std::string& theSwitch,
                      std::string& theNote);

// The values qdpress resolves conditions with for this run (FmiPressSeasons)
struct DaliRunValues
{
  int weekday = 1;  // ISO
  int day = 1;
  int month = 1;
  int hour = 0;
  std::map<std::string, bool> switches;  // snow_season, winter_time, ...
};

// ----------------------------------------------------------------------
/*!
 * The marker mode of the preprocessor and the hoisting of blocks to whole
 * top level objects.
 */
// ----------------------------------------------------------------------

class DaliConditionMarker
{
 public:
  struct Block
  {
    DaliCondition condition;  // of the if branch (#ifNot... negated)
    std::string directive;    // the begin directive as written (ISO-8859-1)
    bool hasElse = false;
    std::size_t copies = 0;   // occurrences in the final definition
    std::string disposition;  // condition, hoisted, empty, resolved, idiom
  };

  // The values qdpress would resolve the conditions with (for blocks that cannot be converted)
  void SetRunValues(const DaliRunValues& theRunValues) { itsRunValues = theRunValues; }
  // The switch of a "#Weekday OnlyIn <season>" line, ANDed to the weekday directives
  void SetWeekdaySwitch(const std::string& theSwitch) { itsWeekdaySwitch = theSwitch; }
  const std::string& WeekdaySwitch() const { return itsWeekdaySwitch; }

  // Rewrites one kind of directive in the preprocessor text into kind markers
  void Mark(std::string& theText,
            const DaliCondition& theCondition,
            const std::string& theBeginDirective,
            const std::string& theNotBeginDirective,
            const std::string& theEndDirective,
            const std::string& theElseDirective,
            const std::string& theNote = "");

  // Pairs the kind markers into blocks of the preprocessed definition. Returns the text the
  // probe parse reads: the markers blanked to spaces (the offsets are those of Marked()).
  std::string Finish(const std::string& thePreprocessed);
  const std::string& Marked() const { return itsMarked; }

  // Makes every block whole top level objects. theStarts are the offsets in Marked() where
  // the probe parse saw top level keywords.
  void Hoist(const std::vector<std::size_t>& theStarts);
  bool HasFinal() const { return itsHasFinal; }
  const std::string& Final() const { return itsFinal; }

  // A marker token of the final definition: "#DaliIf:<block>", "#DaliElse:<block>",
  // "#DaliEndif:<block>" or "#DaliNote:localhour"
  static bool IsMarker(const std::string& theToken);
  // theRole: 'i', 'e', 'z' or 'n'; theBlock -1 for a note
  static bool ParseMarker(const std::string& theToken, char& theRole, int& theBlock);

  const std::vector<Block>& Blocks() const { return itsBlocks; }
  const std::vector<std::string>& Notes() const { return itsNotes; }
  void AddNote(const std::string& theNote);
  // "$#X" substitutions counted while preprocessing
  void CountVariables(const std::string& theText, const std::map<std::string, std::string>& theMap);
  const std::map<std::string, std::size_t>& VariableUses() const { return itsVariableUses; }

  // Item list of a marked text (public for the unit tests)
  struct Item
  {
    char type = 't';  // t = text, i = if, e = else, z = endif, n = note
    int block = -1;
    std::string text;
    bool top = false;  // a top level keyword starts the text
  };
  static std::vector<Item> Split(const std::string& theText,
                                 const std::vector<std::size_t>& theStarts);
  static std::string Join(const std::vector<Item>& theItems);

 private:
  struct Kind
  {
    DaliCondition condition;
    std::string begin;
    std::string note;  // reported if the definition has a block of this kind
  };

  bool Resolve(std::vector<Item>& theItems, std::size_t theIf, bool theKeepIf) const;
  bool Prune(std::vector<Item>& theItems);
  bool HoistOne(std::vector<Item>& theItems);
  bool RunValue(const DaliCondition& theCondition) const;

  DaliRunValues itsRunValues;
  std::string itsWeekdaySwitch;
  std::vector<Kind> itsKinds;
  std::vector<Block> itsBlocks;
  std::vector<std::string> itsNotes;
  std::map<std::string, std::size_t> itsVariableUses;
  std::string itsMarked;
  std::string itsFinal;
  bool itsHasFinal = false;
  std::size_t itsHoists = 0;
};

// ======================================================================
