// Unit tests of the block conversion of qdpress -J (weathermap, superblock)

#define BOOST_TEST_MODULE DaliBlocksTest
#include "DaliBlocks.h"
#include <boost/test/included/unit_test.hpp>
#include <json/json.h>
#include <list>
#include <sstream>
#include <string>

std::list<std::string> errors;  // defined by qdpress.cpp in the program

namespace
{
Json::Value parse(const std::string& theText)
{
  Json::CharReaderBuilder builder;
  Json::Value json;
  std::string errs;
  std::istringstream in(theText);
  BOOST_REQUIRE(Json::parseFromStream(builder, in, &json, &errs));
  return json;
}

std::string pointgrid(const std::string& theQid, int theHour, double theDx)
{
  std::ostringstream s;
  s << R"({"qid":")" << theQid << R"(","layer_type":"pointgrid","producer":"p",
    "at":{"day":0,"hour":)" << theHour << R"(},
    "locations":[{"name":"A","longitude":1,"latitude":2,"place":{"x":)" << 10 + theDx
    << R"(,"y":20}},{"name":"B","longitude":3,"latitude":4,"place":{"x":)" << 30 + theDx
    << R"(,"y":40}}],
    "cells":[{"type":"symbol","parameter":"WeatherSymbol3","symbols":[)";
  for (int i = 1; i <= 12; i++)
    s << (i > 1 ? "," : "") << R"({"value":)" << i << R"(,"symbol":"set/dir/symbol_)" << i << R"("})";
  s << "]}]}";
  return s.str();
}
}  // namespace

BOOST_AUTO_TEST_CASE(group_of_pointgrids_is_a_weathermap)
{
  Json::Value product = parse(R"({"views":[{"qid":"page","layers":[
    {"layer_type":"group","qid":"seg","x":5,"y":6,"layers":[
      {"qid":"seg_image","layer_type":"image","symbol":"art","x":2,"y":3,"width":100,"height":80},)" +
                              pointgrid("seg_pg1", 12, 0) + "," + pointgrid("seg_pg2", 15, 50) +
                              "]}]}]}");
  DaliBlocks::Result result;
  DaliBlocks::Convert(product, "prod", result);

  BOOST_CHECK_EQUAL(result.weathermaps, 1u);
  const auto& map = product["views"][0]["layers"][0];
  BOOST_CHECK_EQUAL(map["layer_type"].asString(), "weathermap");
  BOOST_CHECK_EQUAL(map["qid"].asString(), "seg");
  BOOST_CHECK_EQUAL(map["x"].asInt(), 7);  // the artwork corner
  BOOST_CHECK_EQUAL(map["y"].asInt(), 9);
  BOOST_CHECK_EQUAL(map["background"]["symbol"].asString(), "art");
  BOOST_CHECK_EQUAL(map["width"].asInt(), 100);
  BOOST_CHECK_EQUAL(map["towns"][0]["place"]["x"].asInt(), 8);  // 10 - 2
  BOOST_CHECK_EQUAL(map["times"].size(), 2u);
  BOOST_CHECK_EQUAL(map["times"][0]["at"]["hour"].asInt(), 12);
  BOOST_CHECK_EQUAL(map["times"][1]["dx"].asInt(), 50);
  // the symbol table is a symbol set mapping
  BOOST_CHECK_EQUAL(map["items"][0]["symbols"].asString(), "set/dir");
  BOOST_REQUIRE(result.files.count("symbols/set/dir/mapping.json"));
  BOOST_CHECK_EQUAL(result.files["symbols/set/dir/mapping.json"]["values"]["3"].asString(),
                    "symbol_3");
  BOOST_CHECK(result.layersAfter < result.layersBefore);
}

BOOST_AUTO_TEST_CASE(pointgrids_with_different_cells_stay)
{
  std::string other = pointgrid("seg_pg2", 15, 0);
  other.replace(other.find("WeatherSymbol3"), 14, "Temperature");
  Json::Value product = parse(R"({"views":[{"qid":"page","layers":[
    {"layer_type":"group","qid":"seg","x":5,"y":6,"layers":[)" +
                              pointgrid("seg_pg1", 12, 0) + "," + other + "]}]}]}");
  DaliBlocks::Result result;
  DaliBlocks::Convert(product, "prod", result);
  BOOST_CHECK_EQUAL(result.weathermaps, 0u);
  BOOST_CHECK_EQUAL(product["views"][0]["layers"][0]["layer_type"].asString(), "group");
}

BOOST_AUTO_TEST_CASE(unify)
{
  const Json::Value a = parse(R"({"x":1,"t":"a","list":[1,2],"deep":{"k":true}})");
  const Json::Value b = parse(R"({"x":2,"t":"a","list":[1,3],"deep":{"k":true}})");
  Json::Value tmpl;
  std::vector<std::pair<std::string, std::vector<Json::Value>>> params;
  BOOST_REQUIRE(DaliBlocks::Unify({&a, &b}, "root", tmpl, params));
  BOOST_CHECK_EQUAL(params.size(), 2u);
  BOOST_CHECK_EQUAL(tmpl["x"].asString(), "$x");
  BOOST_CHECK_EQUAL(tmpl["t"].asString(), "a");
  BOOST_CHECK_EQUAL(tmpl["list"][0].asInt(), 1);
  BOOST_CHECK_EQUAL(tmpl["list"][1].asString(), "$list");  // the array element
  BOOST_CHECK_EQUAL(params[0].second[1].asInt(), 3);  // list[1]: 2, 3

  // a differing qid cannot be a parameter
  const Json::Value c = parse(R"({"qid":"a"})");
  const Json::Value d = parse(R"({"qid":"b"})");
  BOOST_CHECK(!DaliBlocks::Unify({&c, &d}, "root", tmpl, params));

  // mixed types cannot be a parameter
  const Json::Value e = parse(R"({"v":1})");
  const Json::Value f = parse(R"({"v":"s"})");
  BOOST_CHECK(!DaliBlocks::Unify({&e, &f}, "root", tmpl, params));
}

BOOST_AUTO_TEST_CASE(repeated_groups_become_a_superblock)
{
  auto group = [](const std::string& qid, int x, int day)
  {
    std::ostringstream s;
    s << R"({"layer_type":"group","qid":")" << qid << R"(","x":)" << x << R"(,"y":0,"layers":[
      {"qid":")" << qid << R"(_a","layer_type":"timetext","day":)" << day << R"(,"format":"%A"},
      {"qid":")" << qid << R"(_b","layer_type":"timetext","day":)" << day << R"(,"format":"%d"},
      {"qid":")" << qid << R"(_c","layer_type":"tag","tag":"rect"},
      {"qid":")" << qid << R"(_d","layer_type":"tag","tag":"rect"}]})";
    return s.str();
  };
  Json::Value product = parse(R"({"views":[{"qid":"page","layers":[)" + group("s1", 0, 1) + "," +
                              group("s2", 100, 2) + "," + group("s3", 200, 3) + "]}]}");
  DaliBlocks::Result result;
  DaliBlocks::Convert(product, "prod", result);
  BOOST_CHECK_EQUAL(result.superblocks, 3u);
  BOOST_CHECK_EQUAL(result.definitions, 1u);
  const auto& layers = product["views"][0]["layers"];
  BOOST_CHECK_EQUAL(layers[1]["layer_type"].asString(), "superblock");
  BOOST_CHECK_EQUAL(layers[1]["qid"].asString(), "s2");
  BOOST_CHECK_EQUAL(layers[1]["x"].asInt(), 100);
  BOOST_CHECK_EQUAL(layers[1]["settings"]["day"].asInt(), 2);
  BOOST_CHECK(!layers[0].isMember("settings"));  // the first instance has the defaults
  const auto& def = result.files["superblocks/converted/prod/block1.json"];
  BOOST_CHECK_EQUAL(def["parameters"]["day"]["type"].asString(), "int");
  BOOST_CHECK_EQUAL(def["parameters"]["day"]["default"].asInt(), 1);
  BOOST_CHECK_EQUAL(def["layers"][0]["qid"].asString(), "a");  // relative qids
  BOOST_CHECK_EQUAL(def["layers"][0]["day"].asString(), "$day");
}

BOOST_AUTO_TEST_CASE(groups_with_contours_are_not_superblocks)
{
  auto group = [](const std::string& qid, int day)
  {
    std::ostringstream s;
    s << R"({"layer_type":"group","qid":")" << qid << R"(","x":0,"y":0,"layers":[
      {"qid":")" << qid << R"(_a","layer_type":"weathermap","contours":[{"at":{"day":)" << day
      << R"(}}]},
      {"qid":")" << qid << R"(_b","layer_type":"timetext"},
      {"qid":")" << qid << R"(_c","layer_type":"timetext"},
      {"qid":")" << qid << R"(_d","layer_type":"timetext"}]})";
    return s.str();
  };
  Json::Value product =
      parse(R"({"views":[{"qid":"page","layers":[)" + group("s1", 1) + "," + group("s2", 2) + "]}]}");
  DaliBlocks::Result result;
  DaliBlocks::Convert(product, "prod", result);
  BOOST_CHECK_EQUAL(result.superblocks, 0u);
}

BOOST_AUTO_TEST_CASE(symbol_set_conflict_stays_inline)
{
  auto make = [] {
    return parse(R"({"views":[{"qid":"page","layers":[
    {"layer_type":"group","qid":"seg","x":5,"y":6,"layers":[)" +
                 pointgrid("seg_pg1", 12, 0) + "]}]}]}");
  };
  // another table for the set in the canonical file
  Json::Value sets = parse(R"({"set/dir":{"parameter":"WeatherSymbol3","values":{"1":"other"}}})");
  Json::Value product = make();
  DaliBlocks::Result result;
  DaliBlocks::Convert(product, "prod", result, sets);
  BOOST_CHECK(result.files.empty());
  BOOST_CHECK(product["views"][0]["layers"][0]["items"][0]["symbols"].isArray());
  BOOST_CHECK_EQUAL(result.notes.size(), 1u);

  // the same table: shared
  DaliBlocks::Result shared;
  Json::Value product2 = make();
  DaliBlocks::Convert(product2, "prod", shared);
  BOOST_CHECK(shared.files.count("symbols/set/dir/mapping.json"));
  sets = Json::Value(Json::objectValue);
  sets["set/dir"] = shared.files["symbols/set/dir/mapping.json"];
  sets["set/dir"]["scale"] = 0.3;
  Json::Value product3 = make();
  DaliBlocks::Result again;
  DaliBlocks::Convert(product3, "prod", again, sets);
  BOOST_REQUIRE(again.files.count("symbols/set/dir/mapping.json"));
  BOOST_CHECK_EQUAL(again.files["symbols/set/dir/mapping.json"]["scale"].asDouble(), 0.3);
}

BOOST_AUTO_TEST_CASE(pointgrids_apart_stay)
{
  // a layer between the pointgrids would change the drawing order
  Json::Value product = parse(R"({"views":[{"qid":"page","layers":[
    {"layer_type":"group","qid":"seg","x":5,"y":6,"layers":[)" +
                              pointgrid("seg_pg1", 12, 0) +
                              R"(,{"qid":"seg_t","layer_type":"timetext"},)" +
                              pointgrid("seg_pg2", 15, 0) + "]}]}]}");
  DaliBlocks::Result result;
  DaliBlocks::Convert(product, "prod", result);
  BOOST_CHECK_EQUAL(result.weathermaps, 0u);
}

namespace
{
std::string sunColumn(const std::string& theQid, double theX, const std::string& theName, double theLon, double theLat)
{
  std::ostringstream s;
  s << R"({"layer_type":"group","qid":")" << theQid << R"(","x":)" << theX << R"(,"y":120,"layers":[
    {"qid":")" << theQid << R"(_sun_1","layer_type":"timetext","kind":"sunrise","day":1,"format":"%-H:%M","longitude":)"
    << theLon << R"(,"latitude":)" << theLat << R"(,"x":0,"y":20.12,"attributes":{"class":"c6"}},
    {"qid":")" << theQid << R"(_sun_2","layer_type":"timetext","kind":"sunset","day":1,"format":"%-H:%M","longitude":)"
    << theLon << R"(,"latitude":)" << theLat << R"(,"x":0,"y":28.12,"attributes":{"class":"c6"}},
    {"qid":")" << theQid << R"(_table_1","layer_type":"table","cells":[],"locations":[{"name":")" << theName
    << R"(","longitude":)" << theLon << R"(,"latitude":)" << theLat << R"(}],
     "row_header":{"class":"c7","dx":0,"dy":12.12}}]})";
  return s.str();
}

std::string sunProduct(double theX3)
{
  std::ostringstream s;
  s << R"({"defs":{"styles":{
      ".c6":{"font-family":"Caslon Doric","font-size":"6px","font-weight":"300","text-anchor":"start"},
      ".c7":{"font-family":"Caslon Doric","font-size":"6px","font-weight":"600","text-anchor":"start"}}},
    "views":[{"qid":"page","layers":[
    {"layer_type":"group","qid":"segment_1","x":0,"y":0,"layers":[
      {"qid":"segment_1_text_1_text","layer_type":"tag","tags":[{"tag":"text","cdata":"AURINGON NOUSU JA LASKU",
        "attributes":{"font-family":"Caslon Doric","font-size":"7px","x":"227","y":"122.47"}}]}]},)"
    << sunColumn("segment_2", 228, "Varkaus", 27.886, 62.3126) << ","
    << sunColumn("segment_3", 294, "Helsinki", 24.95, 60.18) << ","
    << sunColumn("segment_4", theX3, "Oulu", 25.5082, 64.9939) << R"(,
    {"layer_type":"group","qid":"fixedsymbollocations_1","x":0,"y":0,"layers":[
      {"qid":"fixedsymbollocations_1_1_symbol","layer_type":"image","symbol":"converted/images/FMI/Dots/1x1_dot",
       "x":227,"y":141.4,"width":219,"height":0.6}]}
  ]}]})";
  return s.str();
}
}  // namespace

BOOST_AUTO_TEST_CASE(sun_time_section_becomes_a_sun_times_superblock)
{
  Json::Value product = parse(sunProduct(360));  // spacing 66, 66
  DaliBlocks::Result result;
  DaliBlocks::Convert(product, "prod", result);

  const auto& layers = product["views"][0]["layers"];
  BOOST_REQUIRE_EQUAL(layers.size(), 1u);
  const auto& sb = layers[0];
  BOOST_CHECK_EQUAL(sb["layer_type"].asString(), "superblock");
  BOOST_CHECK_EQUAL(sb["definition"].asString(), "sun_times");
  BOOST_CHECK_EQUAL(sb["x"].asInt(), 227);
  BOOST_CHECK_EQUAL(sb["y"].asInt(), 120);
  const auto& set = sb["settings"];
  BOOST_CHECK_EQUAL(set["title"].asString(), "AURINGON NOUSU JA LASKU");
  BOOST_CHECK_EQUAL(set["day"].asInt(), 1);
  BOOST_CHECK_EQUAL(set["format"].asString(), "%-H:%M");
  BOOST_CHECK_EQUAL(set["font"].asString(), "Caslon Doric");
  BOOST_CHECK_EQUAL(set["size"].asString(), "6px");
  BOOST_CHECK_EQUAL(set["title_size"].asString(), "7px");
  BOOST_CHECK_EQUAL(set["step"].asInt(), 66);
  BOOST_CHECK_EQUAL(set["width"].asInt(), 219);
  BOOST_REQUIRE_EQUAL(set["towns"].size(), 3u);
  BOOST_CHECK_EQUAL(set["towns"][0]["name"].asString(), "Varkaus");
  BOOST_CHECK_EQUAL(set["towns"][2]["name"].asString(), "Oulu");
  BOOST_CHECK_EQUAL(result.sunTimes, 1u);
  BOOST_CHECK(result.notes.empty());
}

BOOST_AUTO_TEST_CASE(sun_time_section_with_unequal_spacing_gets_town_offsets)
{
  Json::Value product = parse(sunProduct(357));  // spacing 66, 63
  DaliBlocks::Result result;
  DaliBlocks::Convert(product, "prod", result);

  const auto& layers = product["views"][0]["layers"];
  BOOST_REQUIRE_EQUAL(layers.size(), 1u);
  const auto& set = layers[0]["settings"];
  BOOST_CHECK_EQUAL(set["step"].asInt(), 66);  // the first spacing, unused when all have x
  BOOST_CHECK_EQUAL(set["width"].asInt(), 219);
  BOOST_REQUIRE_EQUAL(set["towns"].size(), 3u);
  BOOST_CHECK_EQUAL(set["towns"][0]["x"].asInt(), 0);
  BOOST_CHECK_EQUAL(set["towns"][1]["x"].asInt(), 66);
  BOOST_CHECK_EQUAL(set["towns"][2]["x"].asInt(), 129);
  BOOST_CHECK_EQUAL(result.sunTimes, 1u);
  BOOST_CHECK(result.notes.empty());
}

BOOST_AUTO_TEST_CASE(sun_time_section_with_equal_spacing_has_no_town_offsets)
{
  Json::Value product = parse(sunProduct(360));
  DaliBlocks::Result result;
  DaliBlocks::Convert(product, "prod", result);
  for (const auto& town : product["views"][0]["layers"][0]["settings"]["towns"])
    BOOST_CHECK(!town.isMember("x"));
}

BOOST_AUTO_TEST_CASE(sun_time_section_with_a_grey_rule_stays)
{
  Json::Value product = parse(sunProduct(360));
  product["views"][0]["layers"][4]["layers"][0]["symbol"] = "converted/images/FMI/Dots/1x1_dot_grey";
  DaliBlocks::Result result;
  DaliBlocks::Convert(product, "prod", result);
  BOOST_CHECK_EQUAL(result.sunTimes, 0u);
  BOOST_REQUIRE_EQUAL(result.notes.size(), 1u);
  BOOST_CHECK(result.notes[0].find("no rule") != std::string::npos);
}

BOOST_AUTO_TEST_CASE(sun_time_section_out_of_order_stays)
{
  Json::Value product = parse(sunProduct(290));  // spacing 66, -4
  DaliBlocks::Result result;
  DaliBlocks::Convert(product, "prod", result);
  BOOST_CHECK_EQUAL(product["views"][0]["layers"].size(), 5u);
  BOOST_CHECK_EQUAL(result.sunTimes, 0u);
  BOOST_REQUIRE_EQUAL(result.notes.size(), 1u);
  BOOST_CHECK(result.notes[0].find("left to right") != std::string::npos);
}

BOOST_AUTO_TEST_CASE(sun_time_section_without_rule_stays)
{
  Json::Value product = parse(sunProduct(360));
  product["views"][0]["layers"].removeIndex(4, nullptr);  // the rule
  DaliBlocks::Result result;
  DaliBlocks::Convert(product, "prod", result);
  BOOST_CHECK_EQUAL(result.sunTimes, 0u);
  BOOST_REQUIRE_EQUAL(result.notes.size(), 1u);
  BOOST_CHECK(result.notes[0].find("no rule") != std::string::npos);
}

// ---- repeat layers ----

namespace
{
std::string timetext(const std::string& theQid, int theDay, int theHour, double theX)
{
  std::ostringstream s;
  s << R"({"qid":")" << theQid << R"(","layer_type":"timetext","x":)" << theX
    << R"(,"y":12,"day":)" << theDay << R"(,"hour":)" << theHour
    << R"(,"hour_tz":"UTC","format":"%a","condition":{"data":{"producer":"p","day":)" << theDay
    << R"(,"hour":)" << theHour << R"(,"hour_tz":"UTC","require":"time"}}})";
  return s.str();
}

Json::Value repeats(const std::string& theExclude = "")
{
  Json::Value config(Json::objectValue);
  config["enabled"] = true;
  config["exclude"] = Json::Value(Json::objectValue);
  if (!theExclude.empty())
    config["exclude"][theExclude] = "renders differently";
  return config;
}
}  // namespace

BOOST_AUTO_TEST_CASE(timetext_row_is_a_repeat)
{
  Json::Value product = parse(R"({"views":[{"qid":"page","layers":[)" +
                              timetext("seg_t1", 1, 15, 10) + "," + timetext("seg_t2", 2, 15, 42) +
                              "," + timetext("seg_t3", 3, 15, 74) + "]}]}");
  DaliBlocks::Result result;
  DaliBlocks::Convert(product, "prod", result, Json::Value(), repeats());
  BOOST_CHECK_EQUAL(result.repeats, 1u);
  BOOST_CHECK_EQUAL(result.repeatLayers, 3u);
  const auto& layers = product["views"][0]["layers"];
  BOOST_REQUIRE_EQUAL(layers.size(), 1u);
  const auto& r = layers[0];
  BOOST_CHECK_EQUAL(r["layer_type"].asString(), "repeat");
  BOOST_CHECK_EQUAL(r["qid"].asString(), "seg_repeat");
  Json::StreamWriterBuilder b;
  b["indentation"] = "";
  BOOST_CHECK_EQUAL(Json::writeString(b, r["times"]), R"([{"days":[1,2,3],"hour":15,"hour_tz":"UTC"}])");
  BOOST_CHECK_EQUAL(Json::writeString(b, r["grid"]), R"({"dx":32})");
  BOOST_CHECK(!r.isMember("copies"));
  BOOST_CHECK_EQUAL(r["layers"][0]["qid"].asString(), "seg_t1");
}

BOOST_AUTO_TEST_CASE(repeat_steps_blocks_and_sets)
{
  // Two layers per copy (a text and a dot), 8 hour steps, the text format differs in one copy
  auto t = [](const std::string& q, int d, int h, double x, const std::string& fmt)
  {
    auto s = timetext(q, d, h, x);
    const auto pos = s.find("\"%a\"");
    return s.replace(pos, 4, "\"" + fmt + "\"");
  };
  auto dot = [](const std::string& q, double x)
  {
    std::ostringstream s;
    s << R"({"qid":")" << q << R"(","layer_type":"image","symbol":"dot","x":)" << x + 5
      << R"(,"y":30,"width":4,"height":4})";
    return s.str();
  };
  Json::Value product = parse(R"({"views":[{"qid":"page","layers":[)" + t("a_t1", 1, 14, 0, "%a") +
                              "," + dot("a_d1", 0) + "," + t("a_t2", 1, 22, 50, "%a") + "," +
                              dot("a_d2", 50) + "," + t("a_t3", 2, 6, 100, "%A") + "," +
                              dot("a_d3", 100) + "]}]}");
  DaliBlocks::Result result;
  DaliBlocks::Convert(product, "prod", result, Json::Value(), repeats());
  BOOST_CHECK_EQUAL(result.repeats, 1u);
  const auto& r = product["views"][0]["layers"][0];
  Json::StreamWriterBuilder b;
  b["indentation"] = "";
  BOOST_CHECK_EQUAL(Json::writeString(b, r["times"]),
                    R"([{"count":3,"every":8,"from":{"day":1,"hour":14},"hour_tz":"UTC"}])");
  BOOST_CHECK_EQUAL(r["layers"].size(), 2u);
  BOOST_CHECK_EQUAL(Json::writeString(b, r["copies"]), R"([{},{},{"set":{"a_t1.format":"%A"}}])");
}

BOOST_AUTO_TEST_CASE(position_only_copies_and_exclusion)
{
  const std::string layers =
      R"({"views":[{"qid":"page","layers":[
        {"qid":"s1","layer_type":"image","symbol":"dot","x":0,"y":0,"width":4,"height":4},
        {"qid":"s2","layer_type":"image","symbol":"dot","x":0,"y":20,"width":4,"height":4},
        {"qid":"s3","layer_type":"image","symbol":"dot","x":13,"y":7,"width":4,"height":4},
        {"qid":"other","layer_type":"timetext","x":0,"y":0}]}]})";
  Json::Value product = parse(layers);
  DaliBlocks::Result result;
  DaliBlocks::Convert(product, "prod", result, Json::Value(), repeats());
  const auto& r = product["views"][0]["layers"][0];
  BOOST_CHECK_EQUAL(r["layer_type"].asString(), "repeat");
  BOOST_CHECK_EQUAL(r["count"].asInt(), 3);
  Json::StreamWriterBuilder b;
  b["indentation"] = "";
  BOOST_CHECK_EQUAL(Json::writeString(b, r["copies"]), R"([{},{"y":20},{"x":13,"y":7}])");
  BOOST_CHECK_EQUAL(product["views"][0]["layers"][1]["qid"].asString(), "other");

  // Excluded products and products without the configuration are not folded
  Json::Value excluded = parse(layers);
  DaliBlocks::Result r2;
  DaliBlocks::Convert(excluded, "prod", r2, Json::Value(), repeats("prod"));
  BOOST_CHECK_EQUAL(r2.repeats, 0u);
  BOOST_REQUIRE_EQUAL(r2.notes.size(), 1u);
  BOOST_CHECK(r2.notes[0].find("renders differently") != std::string::npos);
  Json::Value plain = parse(layers);
  DaliBlocks::Result r3;
  DaliBlocks::Convert(plain, "prod", r3);
  BOOST_CHECK_EQUAL(r3.repeats, 0u);
  BOOST_CHECK_EQUAL(plain["views"][0]["layers"].size(), 4u);
}

BOOST_AUTO_TEST_CASE(clipped_maps_share_one_clip)
{
  // The Iisalmi 2x2 maps: the copies' clips are one clip moved with the copy
  auto copy = [](int n, double tx, double ty, int day)
  {
    std::ostringstream s;
    s << "{\"qid\":\"m" << n << "_group\",\"layer_type\":\"group\",\"attributes\":{\"clip-path\":\"url(#c"
      << n << ")\"},\"layers\":[{\"qid\":\"m" << n
      << "\",\"layer_type\":\"weathermap\",\"area\":\"finland\",\"width\":400,\"height\":656,"
      << "\"attributes\":{\"transform\":\"translate(" << tx << "," << ty << ") scale(0.28,0.27)\"},"
      << "\"contours\":[{\"qid\":\"contour\",\"parameter\":\"Temperature\",\"isobands\":\"json:isobands/f"
      << day << ".json\",\"at\":{\"day\":" << day << ",\"hour\":12,\"localtime\":\"utc\"}}]}]}";
    return s.str();
  };
  auto clip = [](int n, double x, double y)
  {
    std::ostringstream s;
    s << R"({"layer_type":"tag","tag":"clipPath","attributes":{"id":"c)" << n
      << R"("},"layers":[{"layer_type":"tag","tag":"rect","attributes":{"x":")" << x << R"(","y":")" << y
      << R"(","width":"69","height":"133"}}]})";
    return s.str();
  };
  Json::Value product = parse(R"({"defs":{"layers":[)" + clip(1, 27, -120) + "," + clip(2, 96.5, 15) +
                              "," + clip(3, 27, 15) + "," + clip(4, 96.5, -120) +
                              R"(]},"views":[{"qid":"page","layers":[)" + copy(1, 0, -141.62, 1) +
                              "," + copy(2, 69.5, -6.62, 4) + "," + copy(3, 0, -6.62, 3) + "," +
                              copy(4, 69.5, -141.62, 2) + "]}]}");
  DaliBlocks::Result result;
  DaliBlocks::Convert(product, "prod", result, Json::Value(), repeats());
  BOOST_REQUIRE_EQUAL(result.repeats, 1u);
  const auto& r = product["views"][0]["layers"][0];
  Json::StreamWriterBuilder b;
  b["indentation"] = "";
  BOOST_CHECK_EQUAL(Json::writeString(b, r["times"]),
                    R"([{"days":[1,4,3,2],"hour":12,"localtime":"utc"}])");
  BOOST_CHECK_EQUAL(Json::writeString(b, r["copies"][1]),
                    R"({"set":{"m1.contours.0.isobands":"json:isobands/f4.json"},"x":69.5,"y":135})");
  // the unused clips are gone
  BOOST_CHECK_EQUAL(product["defs"]["layers"].size(), 1u);
}

BOOST_AUTO_TEST_CASE(moved_copies_must_move_everything)
{
  // The reviewer's case: a timetext moved 60 points per day with a pointgrid projected from
  // longitude and latitude, which a translation would move off its place
  Json::Value product = parse(R"({"views":[{"layers":[
   {"qid":"t_1","layer_type":"timetext","x":10,"y":20,"day":1,"hour":12},
   {"qid":"p_1","layer_type":"pointgrid","at":{"day":1},"locations":[{"longitude":25,"latitude":60}]},
   {"qid":"t_2","layer_type":"timetext","x":70,"y":20,"day":2,"hour":12},
   {"qid":"p_2","layer_type":"pointgrid","at":{"day":2},"locations":[{"longitude":25,"latitude":60}]},
   {"qid":"t_3","layer_type":"timetext","x":130,"y":20,"day":3,"hour":12},
   {"qid":"p_3","layer_type":"pointgrid","at":{"day":3},"locations":[{"longitude":25,"latitude":60}]}]}]})");
  DaliBlocks::Result result;
  DaliBlocks::ConvertRepeats(product, result);
  // the copies are not moved: the timetext positions are set per copy, the pointgrid stays
  BOOST_REQUIRE_EQUAL(result.repeats, 1u);
  Json::StreamWriterBuilder w;
  w["indentation"] = "";
  const auto& r = product["views"][0]["layers"][0];
  BOOST_CHECK(!r.isMember("grid"));
  BOOST_CHECK_EQUAL(Json::writeString(w, r["copies"]),
                    R"([{},{"set":{"t_1.x":70}},{"set":{"t_1.x":130}}])");

  // Circles move by cx/cy (a fold), paths do not (no fold)
  Json::Value circles = parse(R"({"views":[{"layers":[
   {"qid":"c_1","tag":"circle","attributes":{"cx":"5","cy":"5","r":"2"}},
   {"qid":"c_2","tag":"circle","attributes":{"cx":"25","cy":"5","r":"2"}},
   {"qid":"c_3","tag":"circle","attributes":{"cx":"45","cy":"5","r":"2"}}]}]})");
  DaliBlocks::Result r2;
  DaliBlocks::ConvertRepeats(circles, r2);
  BOOST_REQUIRE_EQUAL(r2.repeats, 1u);
  BOOST_CHECK_EQUAL(circles["views"][0]["layers"][0]["grid"]["dx"].asInt(), 20);
  Json::Value lines = parse(R"({"views":[{"layers":[
   {"qid":"l_1","tag":"path","attributes":{"x":"0","d":"M0 0L5 5"}},
   {"qid":"l_2","tag":"path","attributes":{"x":"20","d":"M0 0L5 5"}}]}]})");
  DaliBlocks::Result r3;
  DaliBlocks::ConvertRepeats(lines, r3);
  // the path is not moved: its x is set per copy
  BOOST_REQUIRE_EQUAL(r3.repeats, 1u);
  BOOST_CHECK(!lines["views"][0]["layers"][0].isMember("grid"));
  BOOST_CHECK_EQUAL(lines["views"][0]["layers"][0]["copies"][1]["set"]["l_1.attributes.x"].asString(), "20");
}

BOOST_AUTO_TEST_CASE(several_keys_and_nesting)
{
  // Images that differ in symbol, width and height: one repeat with three keys set per copy
  Json::Value images = parse(R"({"views":[{"layers":[
   {"qid":"i_1","layer_type":"image","symbol":"a","x":0,"y":0,"width":4,"height":4},
   {"qid":"i_2","layer_type":"image","symbol":"b","x":0,"y":20,"width":5,"height":6},
   {"qid":"i_3","layer_type":"image","symbol":"c","x":0,"y":40,"width":7,"height":8}]}]})");
  DaliBlocks::Result r1;
  DaliBlocks::ConvertRepeats(images, r1);
  BOOST_REQUIRE_EQUAL(r1.repeats, 1u);
  Json::StreamWriterBuilder b;
  b["indentation"] = "";
  BOOST_CHECK_EQUAL(Json::writeString(b, images["views"][0]["layers"][0]["copies"][2]),
                    R"({"set":{"i_1.height":8,"i_1.symbol":"c","i_1.width":7}})");

  // Columns of dots in groups 50 points apart: each column a repeat, the row a repeat of them
  std::string layers;
  for (int c = 0; c < 3; c++)
  {
    std::ostringstream g;
    g << (c ? "," : "") << R"({"qid":"col_)" << c << R"(","layer_type":"group","layers":[)";
    for (int r = 0; r < 4; r++)
      g << (r ? "," : "") << R"({"qid":"d_)" << c << "_" << r
        << R"(","layer_type":"image","symbol":"dot","width":4,"height":4,"x":)" << 50 * c
        << R"(,"y":)" << 10 * r << "}";
    g << "]}";
    layers += g.str();
  }
  Json::Value product = parse(R"({"views":[{"layers":[)" + layers + "]}]}");
  DaliBlocks::Result r2;
  DaliBlocks::ConvertRepeats(product, r2);
  const auto& outer = product["views"][0]["layers"];
  BOOST_REQUIRE_EQUAL(outer.size(), 1u);
  BOOST_CHECK_EQUAL(outer[0]["layer_type"].asString(), "repeat");
  BOOST_CHECK_EQUAL(outer[0]["count"].asInt(), 3);
  BOOST_CHECK_EQUAL(Json::writeString(b, outer[0]["grid"]), R"({"dx":50})");
  const auto& inner = outer[0]["layers"][0]["layers"][0];
  BOOST_CHECK_EQUAL(inner["layer_type"].asString(), "repeat");
  BOOST_CHECK_EQUAL(inner["count"].asInt(), 4);
  BOOST_CHECK_EQUAL(Json::writeString(b, inner["grid"]), R"({"columns":1,"dy":10})");
}

BOOST_AUTO_TEST_CASE(scattered_copies)
{
  // Copies that are not consecutive: the repeat takes the place of the first one
  Json::Value product = parse(R"({"views":[{"layers":[
   {"qid":"a_1","layer_type":"image","symbol":"s","x":0,"y":0,"width":4,"height":4},
   {"qid":"other","layer_type":"timetext","x":50,"y":50},
   {"qid":"a_2","layer_type":"image","symbol":"s","x":100,"y":0,"width":4,"height":4}]}]})");
  DaliBlocks::Result r1;
  DaliBlocks::ConvertRepeats(product, r1);
  const auto& layers = product["views"][0]["layers"];
  BOOST_REQUIRE_EQUAL(layers.size(), 2u);
  BOOST_CHECK_EQUAL(layers[0]["layer_type"].asString(), "repeat");
  BOOST_CHECK_EQUAL(layers[1]["qid"].asString(), "other");
  // a layer listed as changing the render is not folded with scattered copies
  Json::Value again = parse(R"({"views":[{"layers":[
   {"qid":"a_1","layer_type":"image","symbol":"s","x":0,"y":0,"width":4,"height":4},
   {"qid":"other","layer_type":"timetext","x":50,"y":50},
   {"qid":"a_2","layer_type":"image","symbol":"s","x":100,"y":0,"width":4,"height":4}]}]})");
  DaliBlocks::Result r2;
  DaliBlocks::ConvertRepeats(again, r2, {"a_2"});
  BOOST_CHECK_EQUAL(r2.repeats, 0u);
}

BOOST_AUTO_TEST_CASE(structure_sets_and_plain_copies)
{
  Json::StreamWriterBuilder b;
  b["indentation"] = "";
  // A tags array of another size is set as a whole
  Json::Value tags = parse(R"x({"views":[{"layers":[
   {"qid":"t_1","tag":"g","attributes":{"transform":"translate(0,0)"},"tags":[{"tag":"text","cdata":"A"}]},
   {"qid":"t_2","tag":"g","attributes":{"transform":"translate(0,20)"},"tags":[{"tag":"text","cdata":"B"},{"tag":"text","cdata":"C"}]}]}]})x");
  DaliBlocks::Result r1;
  DaliBlocks::ConvertRepeats(tags, r1);
  BOOST_REQUIRE_EQUAL(r1.repeats, 1u);
  BOOST_CHECK_EQUAL(Json::writeString(b, tags["views"][0]["layers"][0]["copies"][1]["set"]),
                    R"({"t_1.tags":[{"cdata":"B","tag":"text"},{"cdata":"C","tag":"text"}]})");

  // Times in different zones: no time step, the times are set (plain)
  Json::Value plain = parse(R"({"views":[{"layers":[
   {"qid":"a_1","layer_type":"timetext","x":0,"day":1,"hour":12,"hour_tz":"UTC"},
   {"qid":"a_2","layer_type":"timetext","x":0,"day":2,"hour":15,"hour_tz":"Europe/Helsinki"}]}]})");
  DaliBlocks::Result r2;
  DaliBlocks::ConvertRepeats(plain, r2);
  BOOST_REQUIRE_EQUAL(r2.repeats, 1u);
  const auto& r = plain["views"][0]["layers"][0];
  BOOST_CHECK_EQUAL(r["count"].asInt(), 2);
  BOOST_CHECK_EQUAL(r["copies"][1]["set"]["a_1.day"].asInt(), 2);

  // The reason why layers are not one repeat
  Json::Value why = parse(R"([{"qid":"x","layer_type":"image","a":1},{"qid":"y","layer_type":"image","b":1}])");
  BOOST_CHECK(DaliBlocks::WhyNotRepeat(Json::Value(), why).find("the keys of the layer differ") !=
              std::string::npos);
}

BOOST_AUTO_TEST_CASE(missing_keys_with_a_default)
{
  // A condition only on the second copy: the first gets "condition": {} (always holds)
  Json::Value product = parse(R"({"views":[{"layers":[
   {"qid":"a_1","layer_type":"image","symbol":"s","x":0,"y":0,"width":4,"height":4},
   {"qid":"a_2","layer_type":"image","symbol":"s","x":0,"y":20,"width":4,"height":4,
    "condition":{"switch":"summer"}}]}]})");
  DaliBlocks::Result r;
  DaliBlocks::ConvertRepeats(product, r);
  BOOST_REQUIRE_EQUAL(r.repeats, 1u);
  const auto& rep = product["views"][0]["layers"][0];
  BOOST_CHECK(rep["layers"][0]["condition"].isObject() && rep["layers"][0]["condition"].empty());
  BOOST_CHECK_EQUAL(rep["copies"][1]["set"]["a_1.condition"]["switch"].asString(), "summer");
}

BOOST_AUTO_TEST_CASE(inner_layers_and_inner_counts)
{
  Json::StreamWriterBuilder b;
  b["indentation"] = "";
  // The inner timetexts differ in their keys (one has a second time, which has no "absent" value)
  Json::Value product = parse(R"({"views":[{"layers":[
   {"qid":"g_1","layer_type":"group","x":10,"y":5,"layers":[{"qid":"g_1_t","layer_type":"timetext","format":"%a"}]},
   {"qid":"g_2","layer_type":"group","x":120,"y":5,"layers":[{"qid":"g_2_t","layer_type":"timetext","format":"%a","second":{"day":3}}]}]}]})");
  DaliBlocks::Result r1;
  DaliBlocks::ConvertRepeats(product, r1);
  // a layer list is never a set (its layers could not be edited): not folded
  BOOST_CHECK_EQUAL(r1.repeats, 0u);
  BOOST_CHECK(DaliBlocks::WhyNotRepeat(product, product["views"][0]["layers"]).find("layer") !=
              std::string::npos);

  // Inner repeats with another number of position-only copies: the count and copies are set
  Json::Value counts = parse(R"({"views":[{"layers":[
   {"qid":"c_1","layer_type":"group","x":0,"y":0,"layers":[{"qid":"r_1","layer_type":"repeat","count":2,
     "copies":[{},{"y":10}],"layers":[{"qid":"d_1","layer_type":"image","symbol":"s","width":4,"height":4}]}]},
   {"qid":"c_2","layer_type":"group","x":50,"y":0,"layers":[{"qid":"r_2","layer_type":"repeat","count":3,
     "copies":[{},{"y":10},{"y":30}],"layers":[{"qid":"d_2","layer_type":"image","symbol":"s","width":4,"height":4}]}]}]}]})");
  DaliBlocks::Result r2;
  DaliBlocks::ConvertRepeats(counts, r2);
  const auto& outer = counts["views"][0]["layers"][0];
  BOOST_REQUIRE_EQUAL(outer["layer_type"].asString(), "repeat");
  BOOST_CHECK_EQUAL(outer["copies"][1]["set"]["r_1.count"].asInt(), 3);
  BOOST_CHECK_EQUAL(outer["copies"][1]["set"]["r_1.copies"].size(), 3u);
}

BOOST_AUTO_TEST_CASE(missing_key_in_a_later_copy)
{
  // The first copy has a condition, the second not: the second sets it to {} (never null)
  Json::Value product = parse(R"({"views":[{"layers":[
   {"qid":"a_1","layer_type":"image","symbol":"s","x":0,"y":0,"width":4,"height":4,
    "condition":{"switch":"summer"}},
   {"qid":"a_2","layer_type":"image","symbol":"s","x":0,"y":20,"width":4,"height":4}]}]})");
  DaliBlocks::Result r;
  DaliBlocks::ConvertRepeats(product, r);
  BOOST_REQUIRE_EQUAL(r.repeats, 1u);
  const auto& set = product["views"][0]["layers"][0]["copies"][1]["set"]["a_1.condition"];
  BOOST_CHECK(set.isObject() && set.empty());
}
