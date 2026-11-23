// ======================================================================
/*!
 * \file
 * \brief Interface of class NFmiDaliWriter, the qdpress -J converter
 *
 * NFmiDaliWriter walks the object tree of a parsed NFmiPressProduct
 * (after ReadDescriptionFile, instead of WritePS) and writes the
 * equivalent Dali press product JSON, a report of the keywords it does
 * not convert yet, and the asset manifest. See docs/Converter.md.
 */
// ======================================================================

#pragma once

#include <json/json.h>
#include <cstddef>
#include <map>
#include <set>
#include <string>
#include <vector>

class NFmiPressProduct;

// ----------------------------------------------------------------------
/*!
 * PostScript page coordinates (y up, BoundingBox bx1 by1 bx2 by2) to the
 * Dali page (y down, origin at the top left corner of the trim):
 * X = x - bx1, Y = by2 - y.
 */
// ----------------------------------------------------------------------

class DaliPageTransform
{
 public:
  DaliPageTransform() = default;
  DaliPageTransform(double theX1, double theY1, double theX2, double theY2);

  bool IsValid() const { return Width() > 0 && Height() > 0; }
  double Width() const { return itsX2 - itsX1; }
  double Height() const { return itsY2 - itsY1; }
  double X(double theX) const { return theX - itsX1; }
  double Y(double theY) const { return itsY2 - theY; }

 private:
  double itsX1 = 0;
  double itsY1 = 0;
  double itsX2 = 0;
  double itsY2 = 0;
};

// ----------------------------------------------------------------------
/*!
 * Querydata directory -> Dali producer (data/converter/producers.json).
 * Both the production prefix /smartmet/data/ and the local snapshot
 * prefix are accepted.
 */
// ----------------------------------------------------------------------

class DaliProducerTable
{
 public:
  void Load(const std::string& theFileName);
  void Set(const Json::Value& theTable);

  // Lower case directory relative to the first matching prefix, no trailing '/'
  std::string Relative(const std::string& theDirectory) const;
  // The producer, or an empty string if the directory is not mapped
  std::string Find(const std::string& theDirectory) const;
  // The producer, or "unmapped:<relative directory>"
  std::string Producer(const std::string& theDirectory) const;

 private:
  std::vector<std::string> itsPrefixes;
  std::map<std::string, std::string> itsProducers;
};

// ----------------------------------------------------------------------
/*!
 * Keyword alias table (data/converter/aliases.json, generated from the
 * ConvertDefText functions): lower case alias -> "Class::dEnum" values.
 */
// ----------------------------------------------------------------------

class DaliAliasTable
{
 public:
  void Load(const std::string& theFileName);
  void Set(const Json::Value& theTable);

  // The "Class::dEnum" values of a token as written in a .pss (ISO-8859-1, any case),
  // nullptr if the token is not a keyword
  const std::vector<std::string>* Find(const std::string& theLatin1Token) const;

  // Canonical keyword: the enum names (without the class) of the values, sorted and
  // joined with '/'. If theClasses is not empty and some values belong to those classes,
  // only those values are used.
  static std::string Canonical(const std::vector<std::string>& theValues,
                               const std::set<std::string>& theClasses = {});

  std::size_t Size() const { return itsAliases.size(); }

 private:
  std::map<std::string, std::vector<std::string>> itsAliases;
};

// ----------------------------------------------------------------------
/*!
 * A token of a preprocessed definition that is in a keyword position: the
 * first token of a line, a token starting with '#', or a token followed by
 * '='. Quoted strings are skipped.
 */
// ----------------------------------------------------------------------

struct DaliKeywordToken
{
  std::size_t offset = 0;  // byte offset in the text
  std::size_t line = 0;    // 1-based line number
  std::string token;       // as written (ISO-8859-1)
  bool beforeEqual = false;
};

std::vector<DaliKeywordToken> DaliScanKeywordTokens(const std::string& theText);

// A block end marker: "#", or '#' and a word ending in "end" or "loppu" (#End, #MapEnd,
// #SegmenttiLoppu; NFmiPressDescription::ConvertDefText). Other '#' words unknown to the alias
// table also end the current object in qdpress (NFmiDescription::ConvertDefText); the report
// lists them as unknown.
bool DaliIsEndMarker(const std::string& theLatin1Token);

// ----------------------------------------------------------------------
/*!
 * The converter
 */
// ----------------------------------------------------------------------

class NFmiDaliWriter
{
 public:
  NFmiDaliWriter(NFmiPressProduct& theProduct,
                 std::string theProductName,
                 std::string theDefinitionFile,
                 std::string theConverterDataDir);

  // Writes <outdir>/<product>.json, .report.md and .assets.txt. Throws on failure.
  void Write(const std::string& theOutDir);

  // The directory of producers.json and aliases.json: press::converterpath if set, else
  // data/converter next to the executable, else /usr/share/smartmet/press/converter
  static std::string DefaultDataDir();

 private:
  struct Block
  {
    std::size_t event = 0;  // index in the product's block events
    std::size_t start = 0;  // byte range in the .pss
    std::size_t end = 0;
    std::size_t line = 0;  // first line
    std::size_t lastLine = 0;
    std::string kind;  // segment, text, ... ("" = page level keyword)
    std::string qid;
    std::string keyword;  // as written
    const void* object = nullptr;
    std::size_t extraObjects = 0;  // objects created besides the block's own (NewFileMoving)
    double x = 0;
    double y = 0;
    std::string note;
  };

  struct Finding
  {
    std::string canonical;
    std::string status;  // handled, ignored, unhandled, unknown
    std::size_t line = 0;
    std::string spelling;
  };

  void ReadPreprocessed();
  void MakePage();
  void MakeBlocks();
  void Place(Block& theBlock) const;
  void ScanKeywords();
  Json::Value MakeProduct() const;
  std::string MakeReport() const;
  std::string LineText(std::size_t theLine) const;
  std::size_t LineOf(std::size_t theOffset) const;
  std::size_t BlockOf(std::size_t theOffset) const;

  NFmiPressProduct& itsProduct;
  std::string itsProductName;
  std::string itsDefinitionFile;
  std::string itsDataDir;

  DaliProducerTable itsProducers;
  DaliAliasTable itsAliases;

  std::string itsText;  // the .pss (ISO-8859-1)
  std::vector<std::size_t> itsLineStarts;
  DaliPageTransform itsPage;
  std::string itsPageSource;
  std::vector<Block> itsBlocks;
  std::vector<std::vector<Finding>> itsFindings;  // per block
  std::vector<std::string> itsDataDirs;
  std::string itsLanguage;
  std::vector<std::string> itsNotes;  // product level report notes
};

// ======================================================================
