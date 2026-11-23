// Unit tests of the JSON emitter helpers of qdpress -J

#define BOOST_TEST_MODULE DaliJsonTest
#include "DaliJson.h"
#include <boost/test/included/unit_test.hpp>
#include <list>
#include <string>

std::list<std::string> errors;  // defined by qdpress.cpp in the program

BOOST_AUTO_TEST_CASE(latin1_to_utf8)
{
  BOOST_CHECK_EQUAL(DaliJson::Latin1ToUtf8("abc"), "abc");
  // "Jämsä" and "Kööpenhamina" in ISO-8859-1
  BOOST_CHECK_EQUAL(DaliJson::Latin1ToUtf8("J\xe4ms\xe4"), "J\xc3\xa4ms\xc3\xa4");
  BOOST_CHECK_EQUAL(DaliJson::Latin1ToUtf8("K\xf6\xf6penhamina"), "K\xc3\xb6\xc3\xb6penhamina");
  // Å, ß, ÿ and the degree sign
  BOOST_CHECK_EQUAL(DaliJson::Latin1ToUtf8("\xc5\xdf\xff\xb0"), "\xc3\x85\xc3\x9f\xc3\xbf\xc2\xb0");
}

BOOST_AUTO_TEST_CASE(latin1_to_lower)
{
  BOOST_CHECK_EQUAL(DaliJson::Latin1ToLower("#Segmentti"), "#segmentti");
  BOOST_CHECK_EQUAL(DaliJson::Latin1ToLower("P\xc4IV\xc4"), "p\xe4iv\xe4");  // PÄIVÄ
  BOOST_CHECK_EQUAL(DaliJson::Latin1ToLower("\xd7"), "\xd7");                // multiplication sign
}

BOOST_AUTO_TEST_CASE(escaping)
{
  Json::Value v(Json::objectValue);
  v["text"] = "a\"b\\c\nd\te\x01";
  BOOST_CHECK_EQUAL(DaliJson::ToString(v), "{\n  \"text\" : \"a\\\"b\\\\c\\nd\\te\\u0001\"\n}\n");

  // non-ASCII stays UTF-8, not \u escapes
  Json::Value w(Json::objectValue);
  w["name"] = DaliJson::Latin1ToUtf8("Lumikausi \xe4\xf6");
  BOOST_CHECK_EQUAL(DaliJson::ToString(w), "{\n  \"name\" : \"Lumikausi \xc3\xa4\xc3\xb6\"\n}\n");
}

BOOST_AUTO_TEST_CASE(deterministic)
{
  Json::Value a(Json::objectValue);
  a["b"] = 1;
  a["a"] = 2;
  Json::Value b(Json::objectValue);
  b["a"] = 2;
  b["b"] = 1;
  BOOST_CHECK_EQUAL(DaliJson::ToString(a), DaliJson::ToString(b));
}

BOOST_AUTO_TEST_CASE(numbers)
{
  BOOST_CHECK_EQUAL(DaliJson::FormatNumber(163), "163");
  BOOST_CHECK_EQUAL(DaliJson::FormatNumber(74.5), "74.5");
  BOOST_CHECK_EQUAL(DaliJson::FormatNumber(17.93), "17.93");
  BOOST_CHECK_EQUAL(DaliJson::FormatNumber(1.0 / 3), "0.33");
  BOOST_CHECK_EQUAL(DaliJson::FormatNumber(-0.001), "0");
  BOOST_CHECK_EQUAL(DaliJson::FormatNumber(-21.5), "-21.5");
  BOOST_CHECK_EQUAL(DaliJson::Translate(160, 291), "translate(160,291)");
  BOOST_CHECK_EQUAL(DaliJson::Translate(-22, 272.004), "translate(-22,272)");

  BOOST_CHECK(DaliJson::Number(448).isIntegral());
  BOOST_CHECK_EQUAL(DaliJson::Number(448).asInt(), 448);
  BOOST_CHECK_CLOSE(DaliJson::Number(595.276).asDouble(), 595.28, 1e-9);
  BOOST_CHECK_EQUAL(DaliJson::ToString(DaliJson::Number(-0.0001)), "0\n");
}
