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
