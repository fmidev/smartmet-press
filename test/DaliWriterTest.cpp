// Unit tests of the qdpress -J converter tables: page transform, producers, aliases, scanner

#define BOOST_TEST_MODULE DaliWriterTest
#include "DaliJson.h"
#include "NFmiDaliWriter.h"
#include <boost/test/included/unit_test.hpp>
#include <cstdio>
#include <fstream>
#include <list>
#include <string>
#include <unistd.h>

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
  // an extra prefix of the host (press::converterprefixes), e.g. a local copy of the production data
  table.AddPrefix("/data/copy/smartmet/data/");
  table.AddPrefix("/data/copy/smartmet/data/");  // ignored, already there
  BOOST_CHECK_EQUAL(table.Prefixes().size(), 2u);
  BOOST_CHECK_EQUAL(table.Producer("/data/copy/smartmet/data/pal/skandinavia/pinta/querydata"),
                    "pal_skandinavia");
  // trailing slash and case (qdpress lower cases Data paths)
  BOOST_CHECK_EQUAL(table.Producer("/smartmet/data/press/pointforecast/querydata/"),
                    "press_pointforecast");
  BOOST_CHECK_EQUAL(table.Producer("/SMARTMET/data/Press/PointForecast/querydata"),
                    "press_pointforecast");
  // the data directories of the 56 active products are all mapped (task 9)
  BOOST_CHECK_EQUAL(table.Producer("/smartmet/data/nemo/baltic/point/querydata"),
                    "nemo_baltic_point");
  BOOST_CHECK_EQUAL(table.Producer("/data/copy/smartmet/data/"
                                   "ecmwf/eurooppa/pinta_xh/querydata/"),
                    "ecmwf_eurooppa_pinta_xh");
  BOOST_CHECK_EQUAL(table.Producer("/smartmet/data/press/suomi_tmin_lastyear"),
                    "press_suomi_tmin_lastyear");
  // unmapped
  BOOST_CHECK_EQUAL(table.Find("/smartmet/data/nemo/baltic/grid/querydata"), "");
  BOOST_CHECK_EQUAL(table.Producer("/smartmet/data/nemo/baltic/grid/querydata"),
                    "unmapped:nemo/baltic/grid/querydata");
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

// The figure of a matplotlib EPS: the BoundingBox is rounded, the translate and clipbox are exact
BOOST_AUTO_TEST_CASE(matplotlib_figure)
{
  const std::string file = "/tmp/DaliWriterTest_" + std::to_string(getpid()) + ".eps";
  {
    std::ofstream out(file);
    out << "%!PS-Adobe-3.0 EPSF-3.0\n%%BoundingBox: 241 367 370 424\n"
           "%%EndComments\n/x 1 def\n1 2 translate\n%%EndProlog\nmpldict begin\n"
           "241.2 367.2 translate\n129.6 57.6 0 0 clipbox\ngsave\n0 0 m\n";
  }
  double box[4] = {241, 367, 370, 424};
  BOOST_CHECK(DaliMatplotlibFigure(file, box));
  BOOST_CHECK_CLOSE(box[0], 241.2, 1e-9);
  BOOST_CHECK_CLOSE(box[1], 367.2, 1e-9);
  BOOST_CHECK_CLOSE(box[2], 370.8, 1e-9);
  BOOST_CHECK_CLOSE(box[3], 424.8, 1e-9);
  std::remove(file.c_str());

  // not a matplotlib EPS: unchanged
  double other[4] = {1, 2, 3, 4};
  BOOST_CHECK(!DaliMatplotlibFigure("/nonexistent.eps", other));
  BOOST_CHECK_EQUAL(other[0], 1);
  BOOST_CHECK_EQUAL(other[3], 4);
}

// plot_fractiles axes [0.1, 0.18, 0.89, 0.78] in the HS Kaisaniemi graph (109.39 x 81.76 pt)
BOOST_AUTO_TEST_CASE(chart_margins)
{
  Json::Value axes(Json::arrayValue);
  for (double v : {0.1, 0.18, 0.89, 0.78})
    axes.append(v);
  const auto m = DaliChartMargins(axes, 109.39, 81.76);
  BOOST_CHECK_CLOSE(m["left"].asDouble(), 10.94, 1e-6);
  BOOST_CHECK_CLOSE(m["right"].asDouble(), 1.09, 1e-6);
  BOOST_CHECK_CLOSE(m["top"].asDouble(), 3.27, 1e-6);
  BOOST_CHECK_CLOSE(m["bottom"].asDouble(), 14.72, 1e-6);
}

// data/converter/charts.json: every partial has a template with the chart keys and a location
BOOST_AUTO_TEST_CASE(chart_table)
{
  const auto charts = DaliJson::ReadFile(kDataDir + "/charts.json");
  BOOST_REQUIRE(charts["templates"].isObject());
  BOOST_REQUIRE(charts["partials"].isObject());
  BOOST_CHECK(charts["styles"].isObject());
  for (const auto& name : charts["templates"].getMemberNames())
  {
    const auto& t = charts["templates"][name];
    BOOST_TEST_CONTEXT(name)
    {
      BOOST_CHECK(t["axes"].isArray() && t["axes"].size() == 4);
      BOOST_CHECK(t["period"].isObject());
      BOOST_CHECK(t["series"].isArray() && !t["series"].empty());
      for (const auto& s : t["series"])
        BOOST_CHECK(s["class"].isString() &&
                    charts["styles"].isMember("." + s["class"].asString()));
    }
  }
  for (const auto& name : charts["partials"].getMemberNames())
  {
    const auto& p = charts["partials"][name];
    BOOST_TEST_CONTEXT(name)
    {
      BOOST_CHECK(charts["templates"].isMember(p["template"].asString()));
      BOOST_CHECK(name.rfind(p["template"].asString() + "_", 0) == 0);
      BOOST_CHECK(p["location"]["longitude"].isNumeric());
      BOOST_CHECK(p["location"]["latitude"].isNumeric());
      BOOST_CHECK(p["language"].asString() == "fi" || p["language"].asString() == "sv");
    }
  }
}

// qdpress write order: objects, fixed symbols before segments, segments, fixed symbols after,
// objects written last; backgrounds first
BOOST_AUTO_TEST_CASE(draw_order_phases)
{
  BOOST_CHECK(DaliDrawPhaseOf("background", false) < DaliDrawPhaseOf("subimage", false));
  BOOST_CHECK(DaliDrawPhaseOf("subimage", false) < DaliDrawPhaseOf("fixedsymbollocations", false));
  BOOST_CHECK(DaliDrawPhaseOf("fixedsymbollocations", false) < DaliDrawPhaseOf("segment", false));
  BOOST_CHECK(DaliDrawPhaseOf("segment", false) < DaliDrawPhaseOf("fixedsymbollocations", true));
  BOOST_CHECK(DaliDrawPhaseOf("fixedsymbollocations", true) < DaliDrawPhaseOf("text", true));
  BOOST_CHECK(DaliDrawPhaseOf("segment", false) < DaliDrawPhaseOf("text", true));
  BOOST_CHECK(DaliDrawPhaseOf("text", false) < DaliDrawPhaseOf("segment", false));
  BOOST_CHECK_EQUAL(DaliDrawPhaseOf("fixedsymbol", true), DaliDrawPhaseOf("timetext", true));
}

// Extremes = K M on a segment map: the layer projection is the map over its page rectangle
// (a marine chart: PointCorners 341.5 293.5 576.7 566.5), whole pixels growing right and down
BOOST_AUTO_TEST_CASE(map_box)
{
  const double area[4] = {341.5, 293.5, 576.7, 566.5};
  const double world[4] = {-1.5e6, -1.83e6, 0.63e6, -4.0e6};
  double x = 0;
  double y = 0;
  const auto p = DaliMapBox("EPSG:3995", area, world, 0, 595, 345.22, 309.33, x, y);
  BOOST_REQUIRE(p.isObject());
  BOOST_CHECK_CLOSE(x, 341.5 - 345.22, 1e-9);
  BOOST_CHECK_CLOSE(y, 595 - 566.5 - 309.33, 1e-9);
  BOOST_CHECK_EQUAL(p["crs"].asString(), "EPSG:3995");
  BOOST_CHECK_EQUAL(p["bboxcrs"].asString(), "EPSG:3995");
  BOOST_CHECK_EQUAL(p["xsize"].asInt(), 236);  // 235.2 rounded up
  BOOST_CHECK_EQUAL(p["ysize"].asInt(), 273);
  BOOST_CHECK_CLOSE(p["x1"].asDouble(), -1.5e6, 1e-9);
  BOOST_CHECK_CLOSE(p["x2"].asDouble(), 637244.9, 1e-6);  // 0.63e6 grown by 236 / 235.2
  BOOST_CHECK_CLOSE(p["y1"].asDouble(), -4.0e6, 1e-9);
  BOOST_CHECK_CLOSE(p["y2"].asDouble(), -1.83e6, 1e-9);

  const double empty[4] = {341.5, 293.5, 341.5, 566.5};
  BOOST_CHECK(DaliMapBox("EPSG:3995", empty, world, 0, 595, 0, 0, x, y).isNull());
}

// Pointgrid places: the time step shift is in x, y; with isoline labels (the projection is the
// segment map of the first step, the data is sampled around x, y) it is the offset dx, dy
// (a marine chart: TimeTableRelative = 241.8 0 2 12)
BOOST_AUTO_TEST_CASE(point_place)
{
  const auto plain = DaliPointPlace(400, 325, 241.8, 0, 363, 298, false);
  BOOST_CHECK_CLOSE(plain["x"].asDouble(), 278.8, 1e-9);
  BOOST_CHECK_CLOSE(plain["y"].asDouble(), 27, 1e-9);
  BOOST_CHECK(!plain.isMember("dx"));
  BOOST_CHECK(!plain.isMember("dy"));

  const auto iso = DaliPointPlace(400, 325, 241.8, 0, 363, 298, true);
  BOOST_CHECK_CLOSE(iso["x"].asDouble(), 37, 1e-9);
  BOOST_CHECK_CLOSE(iso["y"].asDouble(), 27, 1e-9);
  BOOST_CHECK_CLOSE(iso["dx"].asDouble(), 241.8, 1e-9);
  BOOST_CHECK_EQUAL(iso["dy"].asDouble(), 0);

  // the first time step: no offset keys
  const auto first = DaliPointPlace(400, 325, 0, 0, 363, 298, true);
  BOOST_CHECK_CLOSE(first["x"].asDouble(), 37, 1e-9);
  BOOST_CHECK(!first.isMember("dx"));
  BOOST_CHECK(!first.isMember("dy"));

  const auto vertical = DaliPointPlace(400, 325, 0, -20, 363, 298, true);
  BOOST_CHECK_EQUAL(vertical["dx"].asDouble(), 0);
  BOOST_CHECK_CLOSE(vertical["dy"].asDouble(), -20, 1e-9);
}

BOOST_AUTO_TEST_CASE(centres_group)
{
  Json::Value projection(Json::objectValue);
  projection["xsize"] = 236;
  Json::Value at(Json::objectValue);
  at["day"] = 1;
  at["hour"] = 6;
  at["localtime"] = "utc";
  const auto g = DaliCentresGroup(
      "segment_3_centres_1", "ecmwf", "Pressure", projection, at, "K", "M", "c2", -0.724, -266.83);
  BOOST_CHECK_EQUAL(g["qid"].asString(), "segment_3_centres_1_group");
  BOOST_CHECK_EQUAL(g["layer_type"].asString(), "group");
  BOOST_CHECK_CLOSE(g["x"].asDouble(), -0.72, 1e-9);
  BOOST_CHECK_CLOSE(g["y"].asDouble(), -266.83, 1e-9);
  BOOST_REQUIRE_EQUAL(g["layers"].size(), 1u);
  const auto& l = g["layers"][0];
  BOOST_CHECK_EQUAL(l["qid"].asString(), "segment_3_centres_1");
  BOOST_CHECK_EQUAL(l["layer_type"].asString(), "centres");
  BOOST_CHECK_EQUAL(l["method"].asString(), "persistence");
  BOOST_CHECK_EQUAL(l["producer"].asString(), "ecmwf");
  BOOST_CHECK_EQUAL(l["parameter"].asString(), "Pressure");
  BOOST_CHECK_EQUAL(l["projection"]["xsize"].asInt(), 236);
  BOOST_CHECK_EQUAL(l["at"]["hour"].asInt(), 6);
  BOOST_CHECK_EQUAL(l["high"]["text"].asString(), "K");
  BOOST_CHECK_EQUAL(l["low"]["text"].asString(), "M");
  BOOST_CHECK_EQUAL(l["high"]["class"].asString(), "c2");
  BOOST_CHECK_EQUAL(l["low"]["class"].asString(), "c2");
  // no window method keys
  BOOST_CHECK(!l.isMember("radius"));
  BOOST_CHECK(!l.isMember("min_prominence"));

  const auto n = DaliCentresGroup("c", "p", "Pressure", projection, at, "H", "L", "", 0, 0);
  BOOST_CHECK(!n["layers"][0]["high"].isMember("class"));
}
