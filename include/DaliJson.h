// ======================================================================
/*!
 * \file
 * \brief JSON emitter helpers of the qdpress -J converter (NFmiDaliWriter)
 */
// ======================================================================

#pragma once

#include <json/json.h>
#include <string>

namespace DaliJson
{
// ISO-8859-1 (the encoding of .pre/.inc files) to UTF-8
std::string Latin1ToUtf8(const std::string& theText);

// Lower case an ISO-8859-1 string (ASCII and the Latin-1 letters)
std::string Latin1ToLower(const std::string& theText);

// Round to the given number of decimals; negative zero becomes zero
double Round(double theValue, int theDecimals = 2);

// A number rounded to two decimals as JSON
Json::Value Number(double theValue);

// Shortest text of a number rounded to two decimals ("74.5", "163", "-0.25")
std::string FormatNumber(double theValue);

// "translate(x,y)"
std::string Translate(double theX, double theY);

// Deterministic, indented UTF-8 JSON text (no \u escapes for non-ASCII), ending in a newline
std::string ToString(const Json::Value& theValue);

// Parse a JSON file; throws std::runtime_error naming the file on failure
Json::Value ReadFile(const std::string& theFileName);

}  // namespace DaliJson
