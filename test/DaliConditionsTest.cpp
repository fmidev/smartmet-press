// Unit tests of the qdpress -J conditions: #if directives -> Dali conditions, negations and
// conjunctions, the marker mode of the preprocessor (pairing, empty blocks, the winter time hour
// idiom), hoisting of attribute level blocks and season_status.txt -> settings.json

#define BOOST_TEST_MODULE DaliConditionsTest
#include "DaliConditions.h"
#include <boost/test/included/unit_test.hpp>
#include <list>
#include <string>

std::list<std::string> errors;  // defined by qdpress.cpp in the program

namespace
{
std::string Str(const Json::Value& theValue)
{
  Json::StreamWriterBuilder builder;
  builder["indentation"] = "";
  return Json::writeString(builder, theValue);
}

DaliCondition Directive(const std::string& theDirective)
{
  DaliCondition c;
  std::string note;
  BOOST_REQUIRE_MESSAGE(DaliDirectiveCondition(theDirective, c, note), theDirective);
  return c;
}

std::string Conj(const std::vector<DaliCondition>& theConditions)
{
  std::string out;
  for (const auto& c : DaliConditionJson(theConditions))
    out += (out.empty() ? "" : " AND ") + Str(c);
  return out;
}

// Offsets of the top level keywords (the probe parse) in a marked text
std::vector<std::size_t> Starts(const std::string& theText, const std::vector<std::string>& theKeys)
{
  std::vector<std::size_t> starts;
  for (const auto& key : theKeys)
    for (auto pos = theText.find(key); pos != std::string::npos; pos = theText.find(key, pos + 1))
      starts.push_back(pos);
  return starts;
}

std::size_t Count(const std::string& theText, const std::string& theWhat)
{
  std::size_t n = 0;
  for (auto pos = theText.find(theWhat); pos != std::string::npos;
       pos = theText.find(theWhat, pos + 1))
    n++;
  return n;
}

// The marker mode as NFmiPressTimeDescription::PreProcessDefinition drives it
DaliConditionMarker Marked(std::string theText)
{
  DaliConditionMarker marker;
  auto mark = [&](const std::string& begin,
                  const std::string& notBegin,
                  const std::string& end,
                  const std::string& otherwise)
  {
    DaliCondition c;
    std::string note;
    if (DaliDirectiveCondition(begin, c, note))
      marker.Mark(theText, c, begin, notBegin, end, otherwise, note);
  };
  mark("#ifWinterTime", "#ifNotWinterTime", "#endif", "#else");
  mark("#ifSnowPeriod", "#ifNotSnowPeriod", "#snowPeriodEndif", "#snowPeriodElse");
  mark("#ifConditionDate3103-2909",
       "#ifNotConditionDate3103-2909",
       "#conditionDate3103-2909Endif",
       "#conditionDate3103-2909Else");
  mark("#ifMonday", "#ifNotMonday", "#MondayEndif", "#MondayElse");
  mark("#ifSaturday", "#ifNotSaturday", "#SaturdayEndif", "#SaturdayElse");
  marker.Finish(theText);
  return marker;
}
}  // namespace

BOOST_AUTO_TEST_CASE(directives)
{
  BOOST_CHECK_EQUAL(Str(DaliConditionToJson(Directive("#ifSnowPeriod"))),
                    R"({"switch":"snow_season"})");
  BOOST_CHECK_EQUAL(Str(DaliConditionToJson(Directive("#ifWinterTime"))),
                    R"({"switch":"winter_time"})");
  BOOST_CHECK_EQUAL(Str(DaliConditionToJson(Directive("#ifSummer"))), R"({"switch":"summer"})");
  BOOST_CHECK_EQUAL(Str(DaliConditionToJson(Directive("#ifPollenPeriod"))),
                    R"({"switch":"pollen_season"})");
  // dates DDMM-DDMM, inclusive, wrapping the year
  BOOST_CHECK_EQUAL(Str(DaliConditionToJson(Directive("#ifConditionDate3103-2909"))),
                    R"({"dates":["3103-2909"],"on":"run"})");
  BOOST_CHECK_EQUAL(Str(DaliConditionToJson(Directive("#ifConditionDate0111-1504"))),
                    R"({"dates":["0111-1504"],"on":"run"})");
  BOOST_CHECK_EQUAL(Str(DaliConditionToJson(Directive("#ifConditionDate0101-3006"))),
                    R"({"dates":["0101-3006"],"on":"run"})");
  // run hour
  BOOST_CHECK_EQUAL(Str(DaliConditionToJson(Directive("#ifConditionHour14"))),
                    R"({"min_run_hour":14})");
  BOOST_CHECK_EQUAL(Str(DaliConditionToJson(Directive("#ifConditionHour7"))),
                    R"({"min_run_hour":7})");
  // weekdays (ISO numbers)
  BOOST_CHECK_EQUAL(Str(DaliConditionToJson(Directive("#ifConditionDayTuTh"))),
                    R"({"on":"run","weekdays":[2,4]})");
  BOOST_CHECK_EQUAL(Str(DaliConditionToJson(Directive("#ifConditionDaySuTuTh"))),
                    R"({"on":"run","weekdays":[2,4,7]})");
  BOOST_CHECK_EQUAL(Str(DaliConditionToJson(Directive("#ifConditionDayMoWeFr"))),
                    R"({"on":"run","weekdays":[1,3,5]})");
  BOOST_CHECK_EQUAL(Str(DaliConditionToJson(Directive("#ifMonday"))),
                    R"({"on":"run","weekdays":[1]})");
  BOOST_CHECK_EQUAL(Str(DaliConditionToJson(Directive("#ifSunday"))),
                    R"({"on":"run","weekdays":[7]})");

  DaliCondition c;
  std::string note;
  BOOST_CHECK(DaliDirectiveCondition("#ifPollenOrSnowPeriod", c, note));
  BOOST_CHECK_EQUAL(c.sw, "pollen_or_snow_season");
  BOOST_CHECK(!note.empty());
  // invalid day names are ignored as by qdpress
  BOOST_CHECK(DaliDirectiveCondition("#ifConditionDayMoXx", c, note));
  BOOST_CHECK_EQUAL(Str(DaliConditionToJson(c)), R"({"on":"run","weekdays":[1]})");
  BOOST_CHECK(!note.empty());
  // no Dali condition: resolved as qdpress
  BOOST_CHECK(!DaliDirectiveCondition("#ifUnix", c, note));
  BOOST_CHECK(note.empty());
  BOOST_CHECK(!DaliDirectiveCondition("#ifConditionHour25", c, note));
  BOOST_CHECK(!DaliDirectiveCondition("#ifConditionDate3202-0101", c, note));
  BOOST_CHECK(!DaliDirectiveCondition("#ifAfternoon", c, note));
  BOOST_CHECK(!note.empty());
}

BOOST_AUTO_TEST_CASE(negations_and_conjunctions)
{
  const auto snow = Directive("#ifSnowPeriod");
  const auto uv = Directive("#ifConditionDate3103-2909");
  const auto hour = Directive("#ifConditionHour14");
  const auto monday = Directive("#ifMonday");
  const auto mowefr = Directive("#ifConditionDayMoWeFr");
  const auto wednesday = Directive("#ifWednesday");

  // else branches: not
  BOOST_CHECK_EQUAL(Conj({snow.Not()}), R"({"not":true,"switch":"snow_season"})");
  BOOST_CHECK_EQUAL(Conj({hour.Not()}), R"({"min_run_hour":14,"not":true})");
  // weekday and date negations are complements
  BOOST_CHECK_EQUAL(Conj({monday.Not()}), R"({"on":"run","weekdays":[2,3,4,5,6,7]})");
  BOOST_CHECK_EQUAL(Conj({uv.Not()}), R"({"dates":["3009-3003"],"on":"run"})");
  // conjunctions
  BOOST_CHECK_EQUAL(Conj({mowefr, monday.Not(), wednesday.Not()}),
                    R"({"on":"run","weekdays":[5]})");
  BOOST_CHECK_EQUAL(Conj({uv, snow}),
                    R"({"dates":["3103-2909"],"on":"run","switch":"snow_season"})");
  // a negated switch cannot share a condition with other keys: a nested group
  BOOST_CHECK_EQUAL(
      Conj({snow.Not(), uv}),
      R"({"dates":["3103-2909"],"on":"run"} AND {"not":true,"switch":"snow_season"})");
  BOOST_CHECK_EQUAL(Conj({hour, snow.Not()}),
                    R"({"min_run_hour":14} AND {"not":true,"switch":"snow_season"})");
  // two date ranges intersected
  BOOST_CHECK_EQUAL(Conj({Directive("#ifConditionDate2006-3007").Not(),
                          Directive("#ifConditionDate3107-3010").Not()}),
                    R"({"dates":["3110-1906"],"on":"run"})");
  BOOST_CHECK(Conj({}).empty());

  // satisfiability (pruning of impossible copies)
  BOOST_CHECK(!DaliSatisfiable({monday, Directive("#ifTuesday")}));
  BOOST_CHECK(DaliSatisfiable({mowefr, monday.Not(), wednesday.Not()}));
  BOOST_CHECK(!DaliSatisfiable({mowefr, Directive("#ifSaturday")}));
  BOOST_CHECK(!DaliSatisfiable({snow, snow.Not()}));
  BOOST_CHECK(DaliSatisfiable({snow, uv, hour.Not()}));
  BOOST_CHECK(DaliSatisfiable({uv, Directive("#ifConditionDate0111-1504")}));  // 31.3.-15.4.
  BOOST_CHECK(!DaliSatisfiable(
      {Directive("#ifConditionDate0106-3108"), Directive("#ifConditionDate0111-1504")}));
}

BOOST_AUTO_TEST_CASE(date_ranges)
{
  BOOST_CHECK_EQUAL(DaliDayIndex(1, 1), 0);
  BOOST_CHECK_EQUAL(DaliDayIndex(29, 2), 59);
  BOOST_CHECK_EQUAL(DaliDayIndex(31, 12), 365);
  BOOST_CHECK_EQUAL(DaliDayIndex(30, 2), -1);
  auto r = DaliDateRanges(DaliDateRange(15, 10, 9, 5));
  BOOST_REQUIRE_EQUAL(r.size(), 1);
  BOOST_CHECK_EQUAL(r[0], "1510-0905");
  r = DaliDateRanges(DaliDateRange(1, 3, 29, 2));  // qdpress: end before start wraps
  BOOST_CHECK(r.empty());                          // every day
  r = DaliDateRanges(DaliDateRange(1, 1, 31, 1) | DaliDateRange(1, 6, 30, 6));
  BOOST_REQUIRE_EQUAL(r.size(), 2);
  BOOST_CHECK_EQUAL(r[0], "0101-3101");
  BOOST_CHECK_EQUAL(r[1], "0106-3006");
}

BOOST_AUTO_TEST_CASE(marker_pairing)
{
  // empty declarations are dropped, stray ends removed, the winter hour idiom kept as one
  // object with a note
  const std::string text =
      "#!PressProduct\n"
      "#ifConditionDate3103-2909\n#conditionDate3103-2909Endif\n"
      "#ifSnowPeriod\n#snowPeriodElse\n#snowPeriodEndif\n"
      "#Segment\n Day = 1\n #ifWinterTime\n  Hour = 22\n #else\n  Hour = 21\n #endif\n"
      " Station = A\n"
      "#ifSnowPeriod\n#Segment\n Station = B\n#snowPeriodElse\n#Segment\n Station = C\n"
      "#snowPeriodEndif\n"
      "#MondayEndif\n";
  auto marker = Marked(text);
  const auto& blocks = marker.Blocks();
  BOOST_REQUIRE_EQUAL(blocks.size(), 4);
  BOOST_CHECK_EQUAL(blocks[0].disposition, "empty");
  BOOST_CHECK_EQUAL(blocks[1].disposition, "empty");
  BOOST_CHECK_EQUAL(blocks[2].disposition, "idiom");
  BOOST_CHECK_EQUAL(blocks[3].disposition, "condition");
  BOOST_CHECK(blocks[3].hasElse);
  const auto& m = marker.Marked();
  BOOST_CHECK_EQUAL(Count(m, "#DaliIf:"), 1);
  BOOST_CHECK_EQUAL(Count(m, "#DaliElse:3"), 1);
  BOOST_CHECK_EQUAL(Count(m, "#DaliNote:localhour"), 1);
  BOOST_CHECK_EQUAL(Count(m, "Hour = 22"), 1);
  BOOST_CHECK_EQUAL(Count(m, "Hour = 21"), 0);
  BOOST_CHECK_EQUAL(Count(m, "#MondayEndif"), 0);
  BOOST_CHECK_EQUAL(Count(m, "#ifSnowPeriod"), 0);

  // the note moves before its object; the object level block stays
  marker.Hoist(Starts(m, {"#Segment"}));
  const auto& f = marker.Final();
  BOOST_CHECK_LT(f.find("#DaliNote:localhour"), f.find("#Segment\n Day = 1"));
  BOOST_CHECK_EQUAL(Count(f, "#Segment"), 3);
  BOOST_CHECK_EQUAL(marker.Blocks()[3].copies, 1);
}

BOOST_AUTO_TEST_CASE(hoisting)
{
  // attribute level weekday blocks (a ski table): one segment per branch, the
  // impossible combinations pruned
  const std::string text =
      "#!PressProduct\n"
      "#Segment\n Station = A\n"
      "#Segment\n Day = +1\n"
      " #ifSaturday\n  Day = +6\n #SaturdayEndif\n"
      " #ifMonday\n  Day = +4\n #MondayEndif\n"
      " Station = B\n"
      "#Text\n Text = x\n";
  auto marker = Marked(text);
  marker.Hoist(Starts(marker.Marked(), {"#Segment", "#Text"}));
  const auto& f = marker.Final();
  BOOST_CHECK_EQUAL(Count(f, "#Segment"), 4);  // A + three copies (Sat, Mon, others)
  BOOST_CHECK_EQUAL(Count(f, "Station = B"), 3);
  BOOST_CHECK_EQUAL(Count(f, "Day = +6"), 1);
  BOOST_CHECK_EQUAL(Count(f, "Day = +4"), 1);
  BOOST_CHECK_EQUAL(Count(f, "#Text"), 1);
  BOOST_CHECK_EQUAL(marker.Blocks()[0].disposition, "hoisted");
  // every marker is between whole objects: followed by a segment, the text or the end
  for (const char* m : {"#DaliIf:", "#DaliElse:", "#DaliEndif:"})
    for (auto pos = f.find(m); pos != std::string::npos; pos = f.find(m, pos + 1))
    {
      auto next = f.find_first_not_of(" \n", f.find('\n', pos));
      BOOST_CHECK_MESSAGE(next == std::string::npos || f[next] == '#', f.substr(pos, 40));
    }

  // a block starting with attributes of the object before it and containing objects
  // (a paper with #SubImage #ifSnowPeriod File = a #Text ... #else File = b ...)
  const std::string text2 =
      "#!PressProduct\n"
      "#Segment\n Station = A\n"
      "#SubImage\n"
      "#ifSnowPeriod\n File = a\n#Text\n Text = s\n"
      "#snowPeriodElse\n File = b\n#Text\n Text = t\n"
      "#snowPeriodEndif\n"
      "#Segment\n Station = C\n";
  auto marker2 = Marked(text2);
  marker2.Hoist(Starts(marker2.Marked(), {"#Segment", "#SubImage", "#Text"}));
  const auto& g = marker2.Final();
  BOOST_CHECK_EQUAL(Count(g, "#SubImage"), 2);
  BOOST_CHECK_EQUAL(Count(g, "#Segment"), 2);
  BOOST_CHECK_LT(g.find("#DaliIf:"), g.find("#SubImage"));
  BOOST_CHECK_LT(g.find("#SubImage"), g.find("File = a"));
  BOOST_CHECK_LT(g.find("File = a"), g.find("#DaliElse:"));
  BOOST_CHECK_LT(g.find("#DaliElse:"), g.rfind("#SubImage"));
  BOOST_CHECK_LT(g.rfind("#SubImage"), g.find("File = b"));
  BOOST_CHECK_EQUAL(Count(g, "File = a"), 1);
  BOOST_CHECK_EQUAL(Count(g, "File = b"), 1);
  BOOST_CHECK_LT(g.find("#DaliEndif:"), g.find("#Segment\n Station = C"));
}

BOOST_AUTO_TEST_CASE(settings)
{
  const std::string status =
      "// comment\n"
      "Talviaika          OLETUS         // ON/EI\n"
      "Kes\344               OLETUS\n"
      "Siitep\366lykausi     EI\n"
      "Lumikausi          ON\n"
      "Viikonp\344iv\344        OLETUS\n"
      "Ennakko          1\n"
      "Muuttuja\t\t   $#H\t   .04  // threshold\n"
      "Muuttuja\t\t   $#\304\t   1.7\n"
      "LOPPU\n"
      "Muuttuja $#X 3\n";
  std::vector<std::string> notes;
  const auto s = DaliSettings(status, notes);
  BOOST_CHECK_EQUAL(s["switches"]["snow_season"]["value"].asString(), "on");
  BOOST_CHECK_EQUAL(Str(s["switches"]["snow_season"]["default_dates"]), R"(["1510-0905"])");
  BOOST_CHECK_EQUAL(s["switches"]["pollen_season"]["value"].asString(), "off");
  BOOST_CHECK_EQUAL(s["switches"]["summer"]["value"].asString(), "default");
  BOOST_CHECK_EQUAL(Str(s["switches"]["summer"]["default_dates"]), R"(["3105-3008"])");
  BOOST_CHECK_EQUAL(s["switches"]["winter_time"]["value"].asString(), "default");
  BOOST_CHECK(!s["switches"]["winter_time"].isMember("default_dates"));
  BOOST_CHECK_EQUAL(s["switches"]["pollen_or_snow_season"]["value"].asString(), "on");
  BOOST_CHECK_CLOSE(s["variables"]["H"].asDouble(), 0.04, 1e-9);
  BOOST_CHECK_CLOSE(s["variables"]["\303\204"].asDouble(), 1.7, 1e-9);  // UTF-8
  BOOST_CHECK(!s["variables"].isMember("X"));
  bool ennakko = false;
  for (const auto& n : notes)
    ennakko = ennakko || n.find("dayshift") != std::string::npos;
  BOOST_CHECK(ennakko);

  std::string sw;
  std::string note;
  BOOST_CHECK(!DaliWeekdayGuard("#Segment\n", sw, note));
  BOOST_CHECK(DaliWeekdayGuard("#Weekday OnlyIn snowperiod\n", sw, note));
  BOOST_CHECK_EQUAL(sw, "snow_season");
  BOOST_CHECK(DaliWeekdayGuard("#Weekday OnlyOutside summer\n", sw, note));
  BOOST_CHECK(sw.empty());
  BOOST_CHECK(!note.empty());
}
