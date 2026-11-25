// ======================================================================
/*!
 * \file
 * \brief qdpress time formats to Dali formatTime formats (qdpress -J)
 *
 * qdpress formats a time text either with a time code string
 * (NFmiPressTime::InterpretToStr: Wwww, D.M., H:mm, ...) or, without a
 * Format string, with one of the bit masks of NFmiPressTime.h
 * (NFmiPressTime::ToStr). Both are translated to the tokens of the Dali
 * press time format (docs/press-layers.md section 9.4 in the WMS plugin).
 */
// ======================================================================

#pragma once

#include <string>
#include <vector>

// Case conversion qdpress applies to the formatted time (UpperCase, LowerCase)
enum class DaliCase
{
  None,
  Upper,
  Lower
};

struct DaliTimeFormat
{
  std::string format;             // Dali format, UTF-8
  std::vector<std::string> gaps;  // what Dali cannot reproduce (empty: exact)
};

// The English weekday tokens the translations since the last reset used: qdpress prints two
// letters for Ww (Mo Tu We Th Fr Sa Su), three for Www (Mon). Dali's %a of the language en
// prints three, so the product gets a press.names weekdays_abbr override when only Ww was used.
struct DaliEnglishWeekdayUse
{
  bool twoLetters = false;
  bool threeLetters = false;
};
DaliEnglishWeekdayUse& DaliEnglishWeekdays();

// A qdpress time code (ISO-8859-1) in the given language (fi, sv, en, ...).
// Tokens: YYYY yyyy YY MM M DD dd D HH hh H mm, Wwww wwww WWWW Www www WWW Ww ww WW,
// Nnnn nnnn NNNN Nnn nnn NNN, Tttt tttt TTTT (with an optional +n/-n), I; the longest match
// wins as in NFmiPressTime::InterpretToStr. Text between backslashes is literal, '%' becomes
// "%%" and '_' a space (NFmiPressText::WriteString replaces it after formatting).
DaliTimeFormat DaliTranslateTimeCode(const std::string& theLatin1Code,
                                     const std::string& theLanguage,
                                     DaliCase theCase = DaliCase::None);

// A time format bit mask (kWwsHH, kHHdMM, ...; NFmiPressTime::ToStr)
DaliTimeFormat DaliTranslateTimeMask(unsigned long theMask,
                                     const std::string& theLanguage,
                                     DaliCase theCase = DaliCase::None);

// The Dali timetext day offset of a qdpress time: the UTC date of theTime minus the product
// day, which is the local date of theNow (the run time, UTC) in theTimeZone (press.tz).
// Between local midnight and 00 UTC the product day is one day after the UTC date.
int DaliDayOffset(int theYear,
                  int theMonth,
                  int theDay,
                  int theNowYear,  // the run time, UTC
                  int theNowMonth,
                  int theNowDay,
                  int theNowHour,
                  int theNowMinute,
                  const std::string& theTimeZone);

// The local date offset from the product day (as DaliDayOffset) and the local wall clock hour in
// theTimeZone of a UTC time (a Dali "condition.data" day and hour)
void DaliLocalDayHour(int theYear,
                      int theMonth,
                      int theDay,
                      int theHour,
                      int theMinute,
                      int theNowYear,  // the run time, UTC
                      int theNowMonth,
                      int theNowDay,
                      int theNowHour,
                      int theNowMinute,
                      const std::string& theTimeZone,
                      int& theDayOffset,
                      int& theLocalHour);

// Literal ISO-8859-1 text as part of a Dali time format: '%' -> "%%", '_' -> ' ', UTF-8
std::string DaliFormatLiteral(const std::string& theLatin1Text, DaliCase theCase = DaliCase::None);

// ======================================================================
