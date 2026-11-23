// Unit tests of the qdpress -J table cells: printf -> number format, qdpress inclusive ranges ->
// Dali half-open limits, MultiMapping rows -> multisymbol rules

#define BOOST_TEST_MODULE DaliCellsTest
#include "DaliCells.h"
#include "NFmiParamMapping.h"
#include <boost/test/included/unit_test.hpp>
#include <cmath>
#include <list>
#include <string>

std::list<std::string> errors;  // defined by qdpress.cpp in the program

namespace
{
// Dali AttributeSelection::matches / TableJson ranges: value exact, else lo <= v < hi
bool DaliMatches(const DaliRange& theRange, double theValue)
{
  if (theRange.exact)
    return theValue == theRange.value;
  return theValue >= theRange.lolimit && theValue < theRange.hilimit;
}

// The Dali number format: NumberFormat precision, whole_from, plus (docs/press-layers.md 9.3)
std::string DaliPrint(const DaliNumberFormat& theFormat, double theValue)
{
  if (theValue == 0)
    return "0";
  int precision = theFormat.precision;
  if (theFormat.wholeFrom && std::fabs(theValue) >= 0.95)
    precision = 0;
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "%.*f", precision, theValue);
  std::string text = buffer;
  const bool plus = (theFormat.plus == "always" && theValue > 0) ||
                    (theFormat.plus == "below_ten" && theValue > 0 && theValue < 9.5);
  return theFormat.prefix + (plus ? "+" : "") + text + theFormat.suffix;
}

// qdpress NFmiNumberParamRect::WritePS: the format string as printed
std::string QdpressPrint(const std::string& theFormat, double theValue)
{
  std::string format = theFormat;
  const bool parenPlus =
      format.find("(+") != std::string::npos || format.find("+)") != std::string::npos;
  const bool parenDec =
      format.find(".(") != std::string::npos || format.find(")f") != std::string::npos;
  std::string f;
  for (char c : format)
  {
    if ((parenPlus || parenDec) && (c == '(' || c == ')'))
      continue;
    if (parenPlus && c == '+' && theValue >= 9.5)
      continue;
    if (parenDec && c == '1' && std::fabs(theValue) >= .95)
      c = '0';
    f += c;
  }
  if (theValue == 0)
    f = "%.0f";
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), f.c_str(), theValue);
  std::string text;
  for (char c : std::string(buffer))
    text += (c == '_' ? ' ' : c);
  return text;
}

}  // namespace

BOOST_AUTO_TEST_CASE(printf_formats)
{
  auto f = DaliTranslatePrintf("%(+).0f");
  BOOST_CHECK_EQUAL(f.precision, 0);
  BOOST_CHECK_EQUAL(f.plus, "below_ten");
  BOOST_CHECK(!f.wholeFrom);
  BOOST_CHECK(f.gaps.empty());

  f = DaliTranslatePrintf("%+1.1f");
  BOOST_CHECK_EQUAL(f.precision, 1);
  BOOST_CHECK_EQUAL(f.plus, "always");
  BOOST_CHECK(f.gaps.empty());

  f = DaliTranslatePrintf("%1.1f");
  BOOST_CHECK_EQUAL(f.precision, 1);
  BOOST_CHECK_EQUAL(f.plus, "none");

  f = DaliTranslatePrintf("%.f");
  BOOST_CHECK_EQUAL(f.precision, 0);

  f = DaliTranslatePrintf("%.(1)f");
  BOOST_CHECK_EQUAL(f.precision, 1);
  BOOST_CHECK(f.wholeFrom);
  BOOST_CHECK(f.gaps.empty());

  f = DaliTranslatePrintf("%(+).(1)f");
  BOOST_CHECK_EQUAL(f.precision, 1);
  BOOST_CHECK(f.wholeFrom);
  BOOST_CHECK_EQUAL(f.plus, "below_ten");

  f = DaliTranslatePrintf("vuonna_%.0f");
  BOOST_CHECK_EQUAL(f.prefix, "vuonna ");
  BOOST_CHECK_EQUAL(f.suffix, "");

  f = DaliTranslatePrintf("%+1.1f\\260C");
  BOOST_CHECK_EQUAL(f.suffix,
                    "\xc2\xb0"
                    "C");
  BOOST_CHECK_EQUAL(f.plus, "always");

  f = DaliTranslatePrintf("%3.0f");
  BOOST_CHECK_EQUAL(f.gaps.size(), 1U);

  f = DaliTranslatePrintf("%d");
  BOOST_CHECK_EQUAL(f.gaps.size(), 1U);

  f = DaliTranslatePrintf("%.0f%%");
  BOOST_CHECK_EQUAL(f.suffix, "%");
}

// The printed numbers equal qdpress for the formats of the active products (research 3.5)
BOOST_AUTO_TEST_CASE(printf_values_equal_qdpress)
{
  const char* formats[] = {"%(+).0f",
                           "%+1.1f",
                           "%1.1f",
                           "%+.0f",
                           "%(+).1f",
                           "%.(1)f",
                           "%(+).(1)f",
                           "%.1f",
                           "%.f",
                           "vuonna_%.0f"};
  const double values[] = {-12.4, -9.6, -1.2, -0.94, -0.3, 0.0, 0.04, 0.5,  0.94,  0.95,
                           0.96,  1.0,  3.25, 9.4,   9.49, 9.5, 9.6,  10.0, 15.55, 27.3};
  for (const auto* format : formats)
  {
    const auto f = DaliTranslatePrintf(format);
    for (double v : values)
      BOOST_CHECK_MESSAGE(DaliPrint(f, v) == QdpressPrint(format, v),
                          format << " " << v << ": dali " << DaliPrint(f, v) << " qdpress "
                                 << QdpressPrint(format, v));
  }
}

BOOST_AUTO_TEST_CASE(mapping_ranges)
{
  // Mapping = 1 symbol_1: an exact value
  auto r = DaliMappingRange(1 - kQdpressMappingEpsilon, 1 + kQdpressMappingEpsilon);
  BOOST_CHECK(r.exact);
  BOOST_CHECK_EQUAL(r.value, 1);

  // Mapping = 0 10: [0, 10.001)
  r = DaliMappingRange(0 - kQdpressMappingEpsilon, 10 + kQdpressMappingEpsilon);
  BOOST_CHECK(!r.exact);
  BOOST_CHECK_EQUAL(r.lolimit, 0);
  BOOST_CHECK_CLOSE(r.hilimit, 10.001, 1e-9);

  // A decimal lower limit keeps qdpress's epsilon so that a float data value is inside
  r = DaliMappingRange(0.04 - kQdpressMappingEpsilon, 0.4 + kQdpressMappingEpsilon);
  BOOST_CHECK(DaliMatches(r, static_cast<double>(0.04F)));
  BOOST_CHECK(DaliMatches(r, static_cast<double>(0.4F)));
  BOOST_CHECK(!DaliMatches(r, static_cast<double>(0.41F)));

  auto json = DaliMappingRange(0.99999, 1.00001).ToJson();
  BOOST_CHECK(json.isMember("value"));
  json = DaliMappingRange(-0.00001, 1.90001).ToJson();
  BOOST_CHECK_EQUAL(json["lolimit"].asInt(), 0);
  BOOST_CHECK_CLOSE(json["hilimit"].asDouble(), 1.901, 1e-9);
}

// A value exactly on a qdpress upper limit maps like qdpress (NFmiParamMapping::Map, first
// matching interval, both ends inclusive) for adjacent ranges at the data resolutions
BOOST_AUTO_TEST_CASE(upper_limit_maps_like_qdpress)
{
  struct Interval
  {
    double lo;
    double hi;
  };
  const Interval intervals[] = {
      {-50, 0}, {0, 0.04}, {0.04, 0.4}, {0.4, 2}, {2, 2}, {2, 10.5}, {10.5, 99}};
  NFmiParamMapping mapping;
  std::vector<DaliRange> ranges;
  int n = 0;
  for (const auto& i : intervals)
  {
    const double eps = 0.00001;  // NFmiSymbolParamRect::ReadDescription intervalEps
    mapping.AddMappingInterval(i.lo - eps, i.hi + eps, NFmiString(std::to_string(n++).c_str()));
    ranges.push_back(DaliMappingRange(i.lo - eps, i.hi + eps));
  }
  // data values at the resolutions of the press data: 0.01 (precipitation), 0.1
  for (int k = -600; k <= 11000; k++)
  {
    const float v = static_cast<float>(k) / 100.F;
    const NFmiString* qd = mapping.Map(v);
    std::string dali;
    for (std::size_t j = 0; j < ranges.size(); j++)
      if (DaliMatches(ranges[j], v))
      {
        dali = std::to_string(j);
        break;
      }
    const std::string q = (qd != nullptr ? std::string(static_cast<const char*>(*qd)) : "");
    BOOST_CHECK_MESSAGE(q == dali, "value " << v << ": qdpress " << q << " dali " << dali);
  }
}

BOOST_AUTO_TEST_CASE(colour_ranges)
{
  // CMYKMapping = -100 0 ... ; CMYKMapping = 0 100 ...: 0 is in the first (inclusive) range
  const auto cold = DaliInclusiveRange(-100, 0);
  const auto warm = DaliInclusiveRange(0, 100);
  BOOST_CHECK(DaliMatches(cold, 0));
  BOOST_CHECK(DaliMatches(cold, -100));
  BOOST_CHECK(!DaliMatches(cold, 0.1));
  BOOST_CHECK(DaliMatches(warm, 0.1));
  BOOST_CHECK(DaliMatches(warm, 100));
  BOOST_CHECK(!DaliMatches(warm, 100.1));
}

BOOST_AUTO_TEST_CASE(multimapping_rows)
{
  const std::map<std::string, double> vars = {{"$#H", 0.04}, {"$#h", 0.02}, {"$#R", 2}};

  auto row = DaliParseMultiRow(" 0 65  , -  , 55 110, $#R 99  kovaukkoskuuro", vars);
  BOOST_REQUIRE_EQUAL(row.bounds.size(), 4U);
  BOOST_CHECK_EQUAL(row.bounds[0].lo, "0");
  BOOST_CHECK_EQUAL(row.bounds[0].hi, "65");
  BOOST_CHECK_EQUAL(row.bounds[1].lo, "");
  BOOST_CHECK_EQUAL(row.bounds[3].lo, "$#R");
  BOOST_CHECK_EQUAL(row.bounds[3].hi, "99");
  BOOST_CHECK_EQUAL(row.symbol, "kovaukkoskuuro");

  row = DaliParseMultiRow(" -     , 6,\t\t\t   raekuuro", vars);
  BOOST_REQUIRE_GE(row.bounds.size(), 2U);
  BOOST_CHECK_EQUAL(row.bounds[0].lo, "");
  BOOST_CHECK_EQUAL(row.bounds[1].lo, "6");
  BOOST_CHECK_EQUAL(row.bounds[1].hi, "");
  BOOST_CHECK_EQUAL(row.symbol, "raekuuro");

  row = DaliParseMultiRow("  -    , -  ,0  29, 0 $#h, -, 2 sumu ", vars);
  BOOST_REQUIRE_EQUAL(row.bounds.size(), 6U);
  BOOST_CHECK_EQUAL(row.bounds[3].hi, "$#h");
  BOOST_CHECK_EQUAL(row.bounds[5].lo, "2");
  BOOST_CHECK_EQUAL(row.symbol, "sumu");

  row = DaliParseMultiRow(" 0 100, - None", vars);
  BOOST_CHECK_EQUAL(row.symbol, "None");

  // when entries
  bool never = false;
  auto when = DaliMultiWhen({"$#R", "99"}, vars, never);
  BOOST_CHECK(!never);
  BOOST_CHECK_EQUAL(when[0].asString(), "$R");
  BOOST_CHECK_EQUAL(when[1].asInt(), 99);
  when = DaliMultiWhen({"6", ""}, vars, never);
  BOOST_CHECK_EQUAL(when[0].asInt(), 6);
  BOOST_CHECK_EQUAL(when[1].asInt(), 6);
  when = DaliMultiWhen({"", ""}, vars, never);
  BOOST_CHECK(when.isNull());
  when = DaliMultiWhen({"32700", "32700"}, vars, never);
  BOOST_CHECK(when.isNull());
  when = DaliMultiWhen({"0.5", "1.5"}, vars, never);
  BOOST_CHECK_CLOSE(when[0].asDouble(), 0.5, 1e-9);
  when = DaliMultiWhen({"31693", "99"}, vars, never);
  BOOST_CHECK(never);
  BOOST_CHECK_GT(when[0].asDouble(), when[1].asDouble());
  when = DaliMultiWhen({"-99", "31690"}, vars, never);
  BOOST_CHECK(never);

  BOOST_CHECK_EQUAL(DaliVariableName("$#\xc4"), "$\xc3\x84");  // $#Ä (ISO-8859-1)
}

BOOST_AUTO_TEST_CASE(season_variables)
{
  const std::string text =
      "Lumikausi          ON         // ON/EI   talviaika\n"
      "Muuttuja\t\t   $#H\t   .04  //(heikon) sateen kynnys\n"
      "Muuttuja\t\t   $#R\t    2   //runsaan vesisateen kynnys\n"
      "// Muuttuja $#x 5\n"
      "LOPPU\n";
  const auto vars = DaliReadVariables(text);
  BOOST_REQUIRE_EQUAL(vars.size(), 2U);
  BOOST_CHECK_CLOSE(vars.at("$#H"), 0.04, 1e-9);
  BOOST_CHECK_EQUAL(vars.at("$#R"), 2);
}

// A missing value (32700) is mapped like any value: "Mapping = -100 32700 \\260C",
// "Mapping = 100 32700 puuttuva"
BOOST_AUTO_TEST_CASE(missing_value_mapping)
{
  const double eps = 0.00001;
  std::vector<std::pair<double, double>> intervals = {{-100 - eps, 32700 + eps}};
  BOOST_CHECK_EQUAL(DaliMissingInterval(intervals), 0);
  intervals = {{0 - eps, 50 + eps}, {50 - eps, 100 + eps}, {100 - eps, 32700 + eps}};
  BOOST_CHECK_EQUAL(DaliMissingInterval(intervals), 2);
  intervals = {{32700 - eps, 32700 + eps}};
  BOOST_CHECK_EQUAL(DaliMissingInterval(intervals), 0);
  intervals = {{1 - eps, 3 + eps}, {21 - eps, 92 + eps}};
  BOOST_CHECK_EQUAL(DaliMissingInterval(intervals), -1);

  // the same as NFmiParamMapping::Map(32700)
  NFmiParamMapping mapping;
  mapping.AddMappingInterval(0 - eps, 50 + eps, NFmiString("a"));
  mapping.AddMappingInterval(100 - eps, 32700 + eps, NFmiString("puuttuva"));
  const NFmiString* s = mapping.Map(32700);
  BOOST_REQUIRE(s != nullptr);
  BOOST_CHECK_EQUAL(std::string(static_cast<const char*>(*s)), "puuttuva");
}
