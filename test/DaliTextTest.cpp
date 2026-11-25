// Unit tests of the qdpress -J text conversion: time format translator, text baseline,
// colours, font table and the handled keyword sets

#define BOOST_TEST_MODULE DaliTextTest
#include "DaliJson.h"
#include "DaliText.h"
#include "DaliTimeFormat.h"
#include "NFmiDaliWriter.h"
#include "NFmiPressTime.h"
#include <boost/test/included/unit_test.hpp>
#include <list>
#include <set>
#include <string>

std::list<std::string> errors;  // defined by qdpress.cpp in the program

namespace
{
const std::string kDataDir = "../data/converter";

struct Case
{
  const char* code;  // qdpress time code, ISO-8859-1
  const char* language;
  const char* format;  // expected Dali format, UTF-8
  bool exact;          // no gaps expected
};

// The time codes of the active products (research 3.6) and the other InterpretToStr tokens
const Case kCases[] = {
    {"Ww", "fi", "%~a", true},
    {"Wwww", "fi", "%~A", true},
    {"wwww", "fi", "%A", true},
    {"WWWW", "fi", "%^A", true},
    {"ww", "fi", "%a", true},
    {"WW", "fi", "%^a", true},
    {"Ww", "sv", "%~a", true},
    {"Wwww", "sv", "%~A", true},
    {"Nnnn", "fi", "%~B", true},
    {"nnnn", "fi", "%B", true},
    {"NNNN", "fi", "%^B", true},
    {"Nnn", "sv", "%~b", true},
    {"Nnn", "en", "%~b", true},
    {"D.M.", "fi", "%-d.%-m.", true},
    {"DD.MM.", "fi", "%d.%m.", true},
    {"H:mm", "fi", "%-H:%M", true},
    {"HH:mm", "fi", "%H:%M", true},
    {"hh", "fi", "%H", true},
    {"D.M._H.mm", "fi", "%-d.%-m. %-H.%M", true},
    {"HH", "fi", "%H", true},
    {"klo H", "fi", "klo %-H", true},
    {"Wwww_klo_H", "fi", "%~A klo %-H", true},
    {"YYYY", "fi", "%Y", true},
    {"yyyy", "fi", "%Y", true},
    {"YY", "fi", "%y", true},
    {"YYMMDD", "fi", "%y%m%d", true},
    {"D.M.YYYY", "fi", "%-d.%-m.%Y", true},
    {"Ww D.M.", "fi", "%~a %-d.%-m.", true},
    {"Wwww D.M.", "fi", "%~A %-d.%-m.", true},
    // literal text between backslashes, percent signs
    {"DD\\HH\\", "fi", "%dHH", true},
    {"\\Ennuste\\ H", "fi", "Ennuste %-H", true},
    {"100%", "fi", "100%%", true},
    // ISO-8859-1 literals become UTF-8
    {"\\p\xe4iv\xe4\\ D.M.", "fi", "päivä %-d.%-m.", true},
    // gaps: the output stays usable
    {"Tttt", "fi", "%~A", false},
    {"tttt+1", "fi", "%A", false},
    {"Nnn", "fi", "%~b", false},
    {"Www", "fi", "%~a", false},
    {"Ww", "en", "%~a", true},  // the product gets press.names en weekdays_abbr
    {"I", "fi", "", false},
    {"wwww", "en", "%A", false},
};
}  // namespace

BOOST_AUTO_TEST_CASE(time_code_table)
{
  for (const auto& c : kCases)
  {
    auto result = DaliTranslateTimeCode(c.code, c.language);
    BOOST_TEST_INFO("code '" << c.code << "' " << c.language);
    BOOST_CHECK_EQUAL(result.format, c.format);
    BOOST_TEST_INFO("code '" << c.code << "' " << c.language);
    BOOST_CHECK_EQUAL(result.gaps.empty(), c.exact);
  }
}

BOOST_AUTO_TEST_CASE(time_code_case)
{
  // UpperCase / LowerCase of the time text apply to the whole formatted text
  BOOST_CHECK_EQUAL(DaliTranslateTimeCode("Wwww D.M.", "fi", DaliCase::Upper).format,
                    "%^A %-d.%-m.");
  BOOST_CHECK_EQUAL(DaliTranslateTimeCode("\\klo\\ H", "fi", DaliCase::Upper).format, "KLO %-H");
  BOOST_CHECK_EQUAL(DaliTranslateTimeCode("Wwww", "fi", DaliCase::Lower).format, "%A");
  BOOST_CHECK_EQUAL(DaliTranslateTimeCode("\\\xc4\\ Ww", "fi", DaliCase::Lower).format, "ä %a");
}

BOOST_AUTO_TEST_CASE(time_mask)
{
  // the format masks of NFmiPressTimeDescription::ReadTimeFormat (NFmiPressTime::ToStr)
  BOOST_CHECK_EQUAL(DaliTranslateTimeMask(kWwsHH, "fi").format, "%~a %H");
  BOOST_CHECK_EQUAL(DaliTranslateTimeMask(kHHdMM, "fi").format, "%H.%M");
  BOOST_CHECK_EQUAL(DaliTranslateTimeMask(kDdMd, "fi").format, "%-d.%-m.");
  BOOST_CHECK_EQUAL(DaliTranslateTimeMask(kDdMd, "sv").format, "%-d.%-m");
  BOOST_CHECK_EQUAL(DaliTranslateTimeMask(kWwsDDdMMd, "fi").format, "%~a %d.%m.");
  BOOST_CHECK_EQUAL(DaliTranslateTimeMask(kWwsDdMd, "fi").format, "%~a %-d.%-m.");
  BOOST_CHECK_EQUAL(DaliTranslateTimeMask(kNnnnsYYYY, "fi").format, "%~B %Y");
  BOOST_CHECK_EQUAL(DaliTranslateTimeMask(kDDdMMdYYYY, "fi").format, "%d.%m.%Y");
  BOOST_CHECK_EQUAL(DaliTranslateTimeMask(kDDdMMdYYYY, "sv").format, "%d.%m%Y");
  BOOST_CHECK_EQUAL(DaliTranslateTimeMask(kDdMdYYYY, "fi").format, "%-d.%-m.%Y");
  // ToStr writes the minutes before the short hour: "309.30" for 9:30, reproduced as such
  BOOST_CHECK_EQUAL(DaliTranslateTimeMask(kHdMM, "fi").format, "%M%-H.%M");
  BOOST_CHECK(DaliTranslateTimeMask(kWwsHH, "fi").gaps.empty());
  BOOST_CHECK(!DaliTranslateTimeMask(kI, "fi").gaps.empty());
}

// The product day is the local date in Europe/Helsinki: between local midnight and 00 UTC it is
// one day after the UTC date
BOOST_AUTO_TEST_CASE(day_offset)
{
  const std::string tz = "Europe/Helsinki";
  // 24.11. 12 UTC seen on 23.11. at noon: tomorrow
  BOOST_CHECK_EQUAL(DaliDayOffset(2026, 11, 24, 2026, 11, 23, 10, 0, tz), 1);
  // 23.11. 22:30 UTC is 24.11. 00:30 in Helsinki (winter, UTC+2): the product day is 24.11.
  BOOST_CHECK_EQUAL(DaliDayOffset(2026, 11, 24, 2026, 11, 23, 22, 30, tz), 0);
  BOOST_CHECK_EQUAL(DaliDayOffset(2026, 11, 23, 2026, 11, 23, 22, 30, tz), -1);
  // 21:59 UTC is still 23.11. 23:59 local
  BOOST_CHECK_EQUAL(DaliDayOffset(2026, 11, 24, 2026, 11, 23, 21, 59, tz), 1);
  // summer (UTC+3): 21:30 UTC is already the next local day
  BOOST_CHECK_EQUAL(DaliDayOffset(2026, 6, 16, 2026, 6, 15, 21, 30, tz), 0);
  // across a month and a year
  BOOST_CHECK_EQUAL(DaliDayOffset(2027, 1, 1, 2026, 12, 31, 12, 0, tz), 1);
}

BOOST_AUTO_TEST_CASE(format_literal)
{
  BOOST_CHECK_EQUAL(DaliFormatLiteral("+18"), "+18");
  BOOST_CHECK_EQUAL(DaliFormatLiteral("50%_"), "50%% ");
  BOOST_CHECK_EQUAL(DaliFormatLiteral("klo_"), "klo ");
  BOOST_CHECK_EQUAL(DaliFormatLiteral("\xe4"), "ä");
  BOOST_CHECK_EQUAL(DaliFormatLiteral("abc", DaliCase::Upper), "ABC");
}

// Research 4.2: the baseline is 0.353 * size below the text point (Dali y down)
BOOST_AUTO_TEST_CASE(text_baseline)
{
  BOOST_CHECK_CLOSE(DaliTextBaseline(10), 3.53, 1e-9);
  BOOST_CHECK_CLOSE(DaliTextBaseline(12), 4.236, 1e-9);
  BOOST_CHECK_EQUAL(DaliTextBaseline(0), 0);
  // a local paper: Wwww at Place 63 8 (segment point 0 0), Size 12, BoundingBox 0 0 510 84:
  // qdpress draws "63 3.764 moveto", Dali y = 84 - 8 + 4.236 = 80.236 = 84 - 3.764
  DaliPageTransform page(0, 0, 510, 84);
  BOOST_CHECK_CLOSE(page.Y(8) + DaliTextBaseline(12), page.Y(3.764), 1e-9);
}

// Text strings go to PostScript as they are: escapes are decoded by PostScript, the font uses
// qdpress's Latin encoding
BOOST_AUTO_TEST_CASE(postscript_text)
{
  BOOST_CHECK_EQUAL(DaliPostScriptText("(0,85_e)"), "(0,85 e)");
  BOOST_CHECK_EQUAL(DaliPostScriptText("\\202"), "\u2013");          // a newspaper definition
  BOOST_CHECK_EQUAL(DaliPostScriptText("+18\\260C"), "+18\u00b0C");  // degree sign
  BOOST_CHECK_EQUAL(DaliPostScriptText("\\226"), "\u2013");
  BOOST_CHECK_EQUAL(DaliPostScriptText("\\(a\\)\\\\"), "(a)\\");
  BOOST_CHECK_EQUAL(DaliPostScriptText("-\\_"), "- ");  // AddAfter = \_ (a newspaper definition)
  BOOST_CHECK_EQUAL(DaliPostScriptText("P\xe4iv\xe4"), "P\u00e4iv\u00e4");
  BOOST_CHECK_EQUAL(DaliPostScriptText("p\xe4iv\xe4", 1), "P\u00c4IV\u00c4");
  BOOST_CHECK_EQUAL(DaliPostScriptText("KLO", -1), "klo");
  BOOST_CHECK_EQUAL(DaliPostScriptText("\\203"), "\u0161");
}

BOOST_AUTO_TEST_CASE(colors)
{
  BOOST_CHECK_EQUAL(DaliRgbColor(0, 0, 0), "#000000");
  BOOST_CHECK_EQUAL(DaliRgbColor(1, 1, 1), "#ffffff");
  BOOST_CHECK_EQUAL(DaliRgbColor(1, 0.5, 0), "#ff8000");
  BOOST_CHECK_EQUAL(DaliCmykColor(0, 0, 0, 1), "#000000");
  BOOST_CHECK_EQUAL(DaliCmykColor(0, 0, 0, 0), "#ffffff");
  BOOST_CHECK_EQUAL(DaliCmykColor(1, 0, 0, 0), "#00ffff");
  BOOST_CHECK_EQUAL(DaliCmykColor(0, 1, 1, 0), "#ff0000");
}

BOOST_AUTO_TEST_CASE(font_table)
{
  DaliFontTable fonts;
  fonts.Load(kDataDir + "/fonts.json");
  BOOST_CHECK(fonts.Size() > 90);

  auto helvetica = fonts.Find("Helvetica-Bold");
  BOOST_CHECK(helvetica.known);
  BOOST_CHECK_EQUAL(helvetica.family, "Helvetica");
  BOOST_CHECK_EQUAL(helvetica.weight, "bold");
  BOOST_CHECK_EQUAL(helvetica.style, "");

  // the hand-built regression products (dalipress-m3, -m5)
  auto caslon = fonts.Find("CaslonDoric-Light");
  BOOST_CHECK_EQUAL(caslon.family, "Caslon Doric");
  BOOST_CHECK_EQUAL(caslon.weight, "300");
  BOOST_CHECK_EQUAL(fonts.Find("CaslonDoric_CondensedText_Semibold").family,
                    "Caslon Doric Cond Text");
  BOOST_CHECK_EQUAL(fonts.Find("BentonSansCond-Bold").family, "Nimbus Sans Narrow");

  auto oblique = fonts.Find("Helvetica-BoldOblique");
  BOOST_CHECK_EQUAL(oblique.style, "oblique");

  auto unknown = fonts.Find("NoSuchFont-Bold");
  BOOST_CHECK(!unknown.known);
  BOOST_CHECK_EQUAL(unknown.family, "NoSuchFont-Bold");
}

// Every enum name the conversion marks handled must be a real keyword value
BOOST_AUTO_TEST_CASE(handled_keywords_exist)
{
  Json::Value table = DaliJson::ReadFile(kDataDir + "/aliases.json");
  std::set<std::string> enums;
  for (const auto& alias : table["aliases"].getMemberNames())
    for (const auto& value : table["aliases"][alias])
    {
      const auto v = value.asString();
      enums.insert(v.substr(v.find("::") + 2));
    }
  for (const auto& kind : NFmiDaliWriter::HandledKeywords())
    for (const auto& name : kind.second)
    {
      BOOST_TEST_INFO(kind.first << ": " << name);
      BOOST_CHECK(enums.count(name) == 1);
    }
}

// A UTC time as the local day and hour of the data condition (item: data availability)
BOOST_AUTO_TEST_CASE(local_day_and_hour)
{
  const std::string tz = "Europe/Helsinki";
  int day = 99;
  int hour = 99;
  // run 23.11. 10:00 UTC (12:00 local): product day 23.11.; 24.11. 10:00 UTC = 12:00 local
  DaliLocalDayHour(2026, 11, 24, 10, 0, 2026, 11, 23, 10, 0, tz, day, hour);
  BOOST_CHECK_EQUAL(day, 1);
  BOOST_CHECK_EQUAL(hour, 12);
  // 22 UTC in winter is 00 local of the next day
  DaliLocalDayHour(2026, 11, 23, 22, 0, 2026, 11, 23, 10, 0, tz, day, hour);
  BOOST_CHECK_EQUAL(day, 1);
  BOOST_CHECK_EQUAL(hour, 0);
  // summer time: 21 UTC is 00 local
  DaliLocalDayHour(2026, 7, 10, 21, 0, 2026, 7, 10, 8, 0, tz, day, hour);
  BOOST_CHECK_EQUAL(day, 1);
  BOOST_CHECK_EQUAL(hour, 0);
  // the run at 22:30 UTC is already the next local day (the product day)
  DaliLocalDayHour(2026, 11, 24, 6, 0, 2026, 11, 23, 22, 30, tz, day, hour);
  BOOST_CHECK_EQUAL(day, 0);
  BOOST_CHECK_EQUAL(hour, 8);
  // yesterday's 06 UTC
  DaliLocalDayHour(2026, 11, 22, 6, 0, 2026, 11, 23, 10, 0, tz, day, hour);
  BOOST_CHECK_EQUAL(day, -1);
  BOOST_CHECK_EQUAL(hour, 8);
}

// The English two letter weekday of qdpress (Ww) is recorded for the press.names override
BOOST_AUTO_TEST_CASE(english_two_letter_weekday)
{
  DaliEnglishWeekdays() = DaliEnglishWeekdayUse();
  DaliTranslateTimeCode("Wwww D.M.", "en");
  BOOST_CHECK(!DaliEnglishWeekdays().twoLetters);
  const auto two = DaliTranslateTimeCode("Ww D.M.", "en");
  BOOST_CHECK_EQUAL(two.format, "%~a %-d.%-m.");
  BOOST_CHECK(two.gaps.empty());
  BOOST_CHECK(DaliEnglishWeekdays().twoLetters);
  BOOST_CHECK(!DaliEnglishWeekdays().threeLetters);
  // Finnish Ww is not recorded
  DaliEnglishWeekdays() = DaliEnglishWeekdayUse();
  DaliTranslateTimeCode("Ww", "fi");
  BOOST_CHECK(!DaliEnglishWeekdays().twoLetters);
  DaliTranslateTimeCode("Www", "en");
  BOOST_CHECK(DaliEnglishWeekdays().threeLetters);
  DaliEnglishWeekdays() = DaliEnglishWeekdayUse();
}
