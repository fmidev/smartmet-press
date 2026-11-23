// Unit tests of the qdpress -J converter tables: page transform, producers, aliases, scanner

#define BOOST_TEST_MODULE DaliWriterTest
#include "DaliJson.h"
#include "NFmiDaliWriter.h"
#include <boost/test/included/unit_test.hpp>
#include <list>
#include <string>

std::list<std::string> errors;  // defined by qdpress.cpp in the program

namespace
{
const std::string kDataDir = "../data/converter";
}

// Research 4.1: a local paper with BoundingBox = 3 1 451 426 gives X = x - 3, Y = 426 - y
BOOST_AUTO_TEST_CASE(page_transform)
{
  DaliPageTransform page(3, 1, 451, 426);
  BOOST_CHECK(page.IsValid());
  BOOST_CHECK_EQUAL(page.Width(), 448);
  BOOST_CHECK_EQUAL(page.Height(), 425);
  // #Text Place = 163 135 ("EUROOPPA")
  BOOST_CHECK_EQUAL(page.X(163), 160);
  BOOST_CHECK_EQUAL(page.Y(135), 291);
  // the page corners
  BOOST_CHECK_EQUAL(page.X(3), 0);
  BOOST_CHECK_EQUAL(page.Y(426), 0);
  BOOST_CHECK_EQUAL(page.Y(1), 425);
  // a rectangle by its lower left corner (x, y, w, h) has SVG top left (X(x), Y(y + h))
  BOOST_CHECK_EQUAL(page.Y(117 + 10), 299);

  // corners in any order
  DaliPageTransform swapped(451, 426, 3, 1);
  BOOST_CHECK_EQUAL(swapped.X(163), 160);
  BOOST_CHECK_EQUAL(swapped.Y(135), 291);

  // A4 portrait start EPS bounding box -20 -20 610 860
  DaliPageTransform a4(-20, -20, 610, 860);
  BOOST_CHECK_EQUAL(a4.Width(), 630);
  BOOST_CHECK_EQUAL(a4.X(0), 20);
  BOOST_CHECK_EQUAL(a4.Y(0), 860);

  BOOST_CHECK(!DaliPageTransform().IsValid());
  BOOST_CHECK(!DaliPageTransform(0, 0, 0, 0).IsValid());
}

BOOST_AUTO_TEST_CASE(producer_mapping)
{
  DaliProducerTable table;
  table.Load(kDataDir + "/producers.json");

  // production prefix
  BOOST_CHECK_EQUAL(table.Producer("/smartmet/data/pal/skandinavia/pinta/querydata"),
                    "pal_skandinavia");
  // local snapshot prefix
  BOOST_CHECK_EQUAL(
      table.Producer(
          "/data/copy/smartmet/data/pal/skandinavia/pinta/querydata"),
      "pal_skandinavia");
  // trailing slash and case (qdpress lower cases Data paths)
  BOOST_CHECK_EQUAL(table.Producer("/smartmet/data/press/pointforecast/querydata/"),
                    "press_pointforecast");
  BOOST_CHECK_EQUAL(table.Producer("/SMARTMET/data/Press/PointForecast/querydata"),
                    "press_pointforecast");
  // unmapped
  BOOST_CHECK_EQUAL(table.Find("/smartmet/data/nemo/baltic/point/querydata"), "");
  BOOST_CHECK_EQUAL(table.Producer("/smartmet/data/nemo/baltic/point/querydata"),
                    "unmapped:nemo/baltic/point/querydata");
  BOOST_CHECK_EQUAL(table.Producer("/data/copy/smartmet/data/"
                                   "ecmwf/eurooppa/pinta_xh/querydata/"),
                    "unmapped:ecmwf/eurooppa/pinta_xh/querydata");
  // a directory outside both prefixes is kept whole
  BOOST_CHECK_EQUAL(table.Producer("/tmp/x"), "unmapped:/tmp/x");

  // explicit table
  Json::Value t;
  t["prefixes"].append("/a/");
  t["producers"]["b/c"] = "bc";
  DaliProducerTable small;
  small.Set(t);
  BOOST_CHECK_EQUAL(small.Producer("/a/b/c"), "bc");
  BOOST_CHECK_EQUAL(small.Producer("/a/b/d"), "unmapped:b/d");
}

BOOST_AUTO_TEST_CASE(alias_table)
{
  DaliAliasTable table;
  table.Load(kDataDir + "/aliases.json");
  BOOST_CHECK_GT(table.Size(), 700U);

  const auto* segment = table.Find("#Segmentti");
  BOOST_REQUIRE(segment != nullptr);
  BOOST_CHECK_EQUAL(DaliAliasTable::Canonical(*segment), "dPressParam");
  BOOST_CHECK_EQUAL(DaliAliasTable::Canonical(*table.Find("#SEGMENT")), "dPressParam");

  BOOST_CHECK_EQUAL(DaliAliasTable::Canonical(*table.Find("BoundingBox")), "dUniBoundingBorder");
  BOOST_CHECK_EQUAL(DaliAliasTable::Canonical(*table.Find("AlueRajaus")), "dUniBoundingBorder");

  // ISO-8859-1 spelling "Päivä" (Day)
  const auto* day = table.Find("P\xe4iv\xe4");
  BOOST_REQUIRE(day != nullptr);
  BOOST_CHECK_EQUAL(DaliAliasTable::Canonical(*day), "dRelDay/dTimeTextDays");

  // context: on the product level "Data" is the product data file
  const auto* data = table.Find("Data");
  BOOST_REQUIRE(data != nullptr);
  BOOST_CHECK_EQUAL(DaliAliasTable::Canonical(*data), "dDataFile/dManData/dSegmentDataFile");
  BOOST_CHECK_EQUAL(DaliAliasTable::Canonical(*data, {"NFmiPressProduct"}), "dDataFile");
  // no value of the class: all values
  BOOST_CHECK_EQUAL(DaliAliasTable::Canonical(*table.Find("#Segment"), {"NFmiPressText"}),
                    "dPressParam");

  BOOST_CHECK(table.Find("Station=") == nullptr);
  BOOST_CHECK(table.Find("Projektion") == nullptr);
  BOOST_CHECK(table.Find("") == nullptr);
}

BOOST_AUTO_TEST_CASE(keyword_scanner)
{
  const std::string text =
      "#!PressProduct\n"
      "Data = /smartmet/data/x\n"
      "#Text\n"
      "    Place = 163 135\n"
      "    Text = \"Data = not a keyword\"\n"
      "    Alignment = Left TextSize = 7\n"
      "Mapping = 1     symbol_1\n"
      "  12 13\n"
      "DataNotNeeded\n"
      "#End\n";
  auto tokens = DaliScanKeywordTokens(text);
  std::string seen;
  for (const auto& t : tokens)
    seen += t.token + "@" + std::to_string(t.line) + " ";
  BOOST_CHECK_EQUAL(seen,
                    "#!PressProduct@1 Data@2 #Text@3 Place@4 Text@5 Alignment@6 TextSize@6 "
                    "Mapping@7 DataNotNeeded@9 #End@10 ");
  BOOST_CHECK_EQUAL(tokens[1].offset, text.find("Data"));
  BOOST_CHECK(tokens[1].beforeEqual);
  BOOST_CHECK(!tokens[8].beforeEqual);

  BOOST_CHECK(DaliIsEndMarker("#End"));
  BOOST_CHECK(DaliIsEndMarker("#MapEnd"));
  BOOST_CHECK(DaliIsEndMarker("#SegmenttiLoppu"));
  BOOST_CHECK(DaliIsEndMarker("#"));
  BOOST_CHECK(!DaliIsEndMarker("#Segment"));
  BOOST_CHECK(!DaliIsEndMarker("End"));
}
