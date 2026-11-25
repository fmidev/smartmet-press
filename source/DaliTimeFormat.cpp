// ======================================================================
/*!
 * \file
 * \brief Implementation of the qdpress time format translator (qdpress -J)
 */
// ======================================================================

#include "DaliTimeFormat.h"

#include "DaliJson.h"
#include "NFmiPressTime.h"

#include <macgyver/DateTime.h>
#include <macgyver/LocalDateTime.h>
#include <macgyver/TimeZoneFactory.h>
#include <utility>

namespace
{
// Case of a name token as written in the qdpress code: Wwww, wwww, WWWW
enum class NameStyle
{
  Capital,
  Lower,
  Upper
};

char Latin1Upper(char c)
{
  const auto ch = static_cast<unsigned char>(c);
  if (ch >= 'a' && ch <= 'z')
    return static_cast<char>(ch - 0x20);
  if (ch >= 0xE0 && ch <= 0xFE && ch != 0xF7)
    return static_cast<char>(ch - 0x20);
  return c;
}

char Latin1Lower(char c)
{
  return DaliJson::Latin1ToLower(std::string(1, c))[0];
}

std::string Literal(char c, DaliCase theCase)
{
  if (c == '%')
    return "%%";
  if (c == '_')
    return " ";
  if (theCase == DaliCase::Upper)
    c = Latin1Upper(c);
  else if (theCase == DaliCase::Lower)
    c = Latin1Lower(c);
  return DaliJson::Latin1ToUtf8(std::string(1, c));
}

class Translator
{
 public:
  Translator(std::string theLanguage, DaliCase theCase)
      : itsLanguage(std::move(theLanguage)), itsCase(theCase)
  {
    if (itsLanguage != "fi" && itsLanguage != "sv" && itsLanguage != "en")
      Gap("language '" + itsLanguage + "' has no Dali time names (fi, sv and en only)");
  }

  void Add(const std::string& theText) { itsResult.format += theText; }
  void Gap(const std::string& theGap)
  {
    for (const auto& gap : itsResult.gaps)
      if (gap == theGap)
        return;
    itsResult.gaps.push_back(theGap);
  }

  // A name token: 'A' weekday, 'a' short weekday, 'B' month, 'b' short month
  void Name(char theLetter, NameStyle theStyle, const std::string& theToken)
  {
    if (itsCase == DaliCase::Upper)
      theStyle = NameStyle::Upper;
    else if (itsCase == DaliCase::Lower)
      theStyle = NameStyle::Lower;

    if (theStyle == NameStyle::Upper)
      Add(std::string("%^") + theLetter);
    else if (theStyle == NameStyle::Capital)
      Add(std::string("%~") + theLetter);
    else
    {
      if (itsLanguage == "en")
        Gap("'" + theToken + "': Dali prints English names capitalised");
      Add(std::string("%") + theLetter);
    }
  }

  // Ww: the first two letters of the weekday
  void ShortWeekday(NameStyle theStyle, const std::string& theToken)
  {
    // English: the product's press.names weekdays_abbr has the two letters (Mo)
    if (itsLanguage == "en")
      DaliEnglishWeekdays().twoLetters = true;
    Name('a', theStyle, theToken);
  }

  // Www: the first three letters of the weekday
  void ThreeLetterWeekday(NameStyle theStyle, const std::string& theToken)
  {
    if (itsLanguage == "en")
      DaliEnglishWeekdays().threeLetters = true;
    if (itsLanguage != "en")
      Gap("'" + theToken +
          "': three letters of the weekday have no Dali token in this language (short "
          "weekday used)");
    Name('a', theStyle, theToken);
  }

  // Nnn: the first three letters of the month
  void ThreeLetterMonth(NameStyle theStyle, const std::string& theToken)
  {
    if (itsLanguage == "fi")
      Gap("'" + theToken +
          "': three letters of a Finnish month (Tam) have no Dali token (short month name used)");
    Name('b', theStyle, theToken);
  }

  DaliTimeFormat Result() const { return itsResult; }
  DaliCase Case() const { return itsCase; }

 private:
  std::string itsLanguage;
  DaliCase itsCase;
  DaliTimeFormat itsResult;
};

NameStyle StyleOf(const std::string& theToken)
{
  if (theToken.size() > 1 && theToken[1] >= 'A' && theToken[1] <= 'Z')
    return NameStyle::Upper;
  if (theToken[0] >= 'A' && theToken[0] <= 'Z')
    return NameStyle::Capital;
  return NameStyle::Lower;
}

}  // namespace

DaliEnglishWeekdayUse& DaliEnglishWeekdays()
{
  static DaliEnglishWeekdayUse use;
  return use;
}

int DaliDayOffset(int theYear,
                  int theMonth,
                  int theDay,
                  int theNowYear,
                  int theNowMonth,
                  int theNowDay,
                  int theNowHour,
                  int theNowMinute,
                  const std::string& theTimeZone)
{
  const Fmi::DateTime now(
      Fmi::Date(theNowYear, static_cast<unsigned>(theNowMonth), static_cast<unsigned>(theNowDay)),
      Fmi::Hours(theNowHour) + Fmi::Minutes(theNowMinute));
  const auto zone = Fmi::TimeZoneFactory::instance().time_zone_from_string(theTimeZone);
  const Fmi::Date productDay = Fmi::LocalDateTime(now, zone).local_time().date();
  const Fmi::Date date(theYear, static_cast<unsigned>(theMonth), static_cast<unsigned>(theDay));
  return date - productDay;
}

void DaliLocalDayHour(int theYear,
                      int theMonth,
                      int theDay,
                      int theHour,
                      int theMinute,
                      int theNowYear,
                      int theNowMonth,
                      int theNowDay,
                      int theNowHour,
                      int theNowMinute,
                      const std::string& theTimeZone,
                      int& theDayOffset,
                      int& theLocalHour)
{
  const auto zone = Fmi::TimeZoneFactory::instance().time_zone_from_string(theTimeZone);
  const Fmi::DateTime now(
      Fmi::Date(theNowYear, static_cast<unsigned>(theNowMonth), static_cast<unsigned>(theNowDay)),
      Fmi::Hours(theNowHour) + Fmi::Minutes(theNowMinute));
  const Fmi::Date productDay = Fmi::LocalDateTime(now, zone).local_time().date();
  const Fmi::DateTime utc(
      Fmi::Date(theYear, static_cast<unsigned>(theMonth), static_cast<unsigned>(theDay)),
      Fmi::Hours(theHour) + Fmi::Minutes(theMinute));
  const auto local = Fmi::LocalDateTime(utc, zone).local_time();
  theDayOffset = local.date() - productDay;
  theLocalHour = static_cast<int>(local.time_of_day().hours());
}

std::string DaliFormatLiteral(const std::string& theLatin1Text, DaliCase theCase)
{
  std::string out;
  for (char c : theLatin1Text)
    out += Literal(c, theCase);
  return out;
}

DaliTimeFormat DaliTranslateTimeCode(const std::string& theLatin1Code,
                                     const std::string& theLanguage,
                                     DaliCase theCase)
{
  Translator t(theLanguage, theCase);
  const std::string& code = theLatin1Code;
  const std::size_t n = code.size();
  bool literal = false;
  std::size_t i = 0;

  while (i < n)
  {
    const char c = code[i];
    if (c == '\\')
    {
      literal = !literal;
      ++i;
      continue;
    }
    if (literal)
    {
      t.Add(Literal(c, theCase));
      ++i;
      continue;
    }

    const std::string s4 = code.substr(i, 4);
    const std::string s3 = code.substr(i, 3);
    const std::string s2 = code.substr(i, 2);

    if (s4 == "YYYY" || s4 == "yyyy")
    {
      t.Add("%Y");
      i += 4;
    }
    else if (s4 == "Wwww" || s4 == "wwww" || s4 == "WWWW")
    {
      t.Name('A', StyleOf(s4), s4);
      i += 4;
    }
    else if (s4 == "Nnnn" || s4 == "nnnn" || s4 == "NNNN")
    {
      t.Name('B', StyleOf(s4), s4);
      i += 4;
    }
    else if (s4 == "Tttt" || s4 == "tttt" || s4 == "TTTT")
    {
      std::size_t len = 4;
      if (i + 4 < n && (code[i + 4] == '+' || code[i + 4] == '-'))
        len = 6;
      const std::string token = code.substr(i, len);
      t.Gap("'" + DaliJson::Latin1ToUtf8(token) +
            "': relative day word (today, tomorrow) has no Dali token (weekday used)");
      t.Name('A', StyleOf(s4), token);
      i += len;
    }
    else if (s3 == "Nnn" || s3 == "nnn" || s3 == "NNN")
    {
      t.ThreeLetterMonth(StyleOf(s3), s3);
      i += 3;
    }
    else if (s3 == "Www" || s3 == "www" || s3 == "WWW")
    {
      t.ThreeLetterWeekday(StyleOf(s3), s3);
      i += 3;
    }
    else if (s2 == "YY")
    {
      t.Add("%y");
      i += 2;
    }
    else if (s2 == "MM")
    {
      t.Add("%m");
      i += 2;
    }
    else if (s2 == "DD" || s2 == "dd")
    {
      t.Add("%d");
      i += 2;
    }
    else if (s2 == "HH" || s2 == "hh")
    {
      t.Add("%H");
      i += 2;
    }
    else if (s2 == "mm")
    {
      t.Add("%M");
      i += 2;
    }
    else if (s2 == "Ww" || s2 == "ww" || s2 == "WW")
    {
      t.ShortWeekday(StyleOf(s2), s2);
      i += 2;
    }
    else
    {
      if (c == 'M')
        t.Add("%-m");
      else if (c == 'D')
        t.Add("%-d");
      else if (c == 'H')
        t.Add("%-H");
      else if (c == 'I')
        t.Gap("'I': weekday number has no Dali token (left out)");
      else
        t.Add(Literal(c, theCase));
      ++i;
    }
  }
  return t.Result();
}

DaliTimeFormat DaliTranslateTimeMask(unsigned long theMask,
                                     const std::string& theLanguage,
                                     DaliCase theCase)
{
  Translator t(theLanguage, theCase);
  const bool swedish = (theLanguage == "sv");
  const auto has = [theMask](unsigned long bit) { return (theMask & bit) != 0; };

  if (has(kI))
  {
    t.Gap("weekday number (format I) has no Dali token");
    return t.Result();
  }

  if (has(kLongYear) && has(kDot))
  {
    if (has(kDay))
      t.Add("%d");
    else if (has(kShortDay))
      t.Add("%-d");
    t.Add(".");
    if (has(kMonth))
      t.Add("%m");
    else if (has(kShortMonth))
      t.Add("%-m");
    if (!swedish)
      t.Add(".");
    t.Add("%Y");
    return t.Result();
  }

  if (has(kLongMonthName))
    t.Name('B', NameStyle::Capital, "Nnnn");
  else if (has(kShortMonthName))
    t.ThreeLetterMonth(NameStyle::Capital, "Nnn");

  if (has(kShortWeekDay))
    t.ShortWeekday(NameStyle::Capital, "Ww");
  else if (has(kLongWeekDay))
    t.Name('A', NameStyle::Capital, "Wwww");

  if (has(kSpace))
    t.Add(" ");

  if (has(kDay))
    t.Add(has(kDot) ? "%d." : "%d");
  if (has(kShortDay))
    t.Add(has(kDot) ? "%-d." : "%-d");
  if (has(kMonth))
    t.Add(has(kDot) && !swedish ? "%m." : "%m");
  if (has(kShortMonth))
    t.Add(has(kDot) && !swedish ? "%-m." : "%-m");
  if (has(kShortYear))
    t.Add("%y");
  else if (has(kLongYear))
    t.Add("%Y");
  if (has(kHour))
    t.Add(has(kDot) ? "%H." : "%H");
  if (has(kMinute))
    t.Add("%M");
  if (has(kSecond))
    t.Gap("seconds have no Dali token (left out)");
  if (has(kShortHour))
  {
    t.Add(has(kDot) ? "%-H." : "%-H");
    if (has(kMinute))
      t.Add("%M");
  }
  return t.Result();
}

// ======================================================================
