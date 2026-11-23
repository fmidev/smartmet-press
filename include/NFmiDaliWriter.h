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

#include "DaliConditions.h"
#include "DaliText.h"

#include <json/json.h>
#include <cstddef>
#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>

class NFmiPressProduct;
class NFmiPressParam;
class NFmiParamRect;
class NFmiPressScaling;
class NFmiPressText;
class NFmiPressImage;
class NFmiPsSymbol;
class NFmiRectScale;
class NFmiPoint;
class NFmiMetTime;
struct FmiGenericColor;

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
  // The prefixes as written in the table
  const std::vector<std::string>& Prefixes() const { return itsOriginalPrefixes; }

 private:
  std::vector<std::string> itsOriginalPrefixes;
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

  // Enum names (without the class) of the keywords converted per object kind (text, timetext,
  // subimage, fixedsymbol)
  static const std::map<std::string, std::set<std::string>>& HandledKeywords();

 private:
  // A converted child layer needs the group origin (rounded as written) and a name
  struct Group
  {
    double x = 0;  // page coordinates of the group origin
    double y = 0;
    std::string qid;
    std::size_t start = 0;  // the object's source range in the .pss (0, 0: unknown)
    std::size_t end = 0;
  };

  // The time a segment time text shows (the segment time of the time step)
  struct StepTime
  {
    const NFmiMetTime* time = nullptr;
    std::string producer;  // the segment's data
  };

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
    std::vector<const void*> extras;  // objects created besides the block's own (NewFileMoving)
    double x = 0;
    double y = 0;
    std::vector<std::string> notes;
    Json::Value layers{Json::arrayValue};  // the converted contents of the group
    // #if blocks: the conditions of the open blocks (AND) and their directives
    std::vector<DaliCondition> conditions;
    std::vector<std::string> conditionSources;
    bool localHour = false;  // #ifWinterTime Hour = 22 #else Hour = 21: 00 local time
  };

  // Keywords in [start, end) whose Class::dEnum values have one of the enum names are handled
  struct HandledRange
  {
    std::size_t start = 0;
    std::size_t end = 0;
    const std::set<std::string>* names = nullptr;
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
  void MakeConditions();
  std::string ConditionsReport() const;
  void Place(Block& theBlock) const;
  void ScanKeywords();

  // A keyword range of a segment's sub object (NFmiDaliWriterObjects.cpp scan)
  struct SubRange
  {
    std::size_t start = 0;
    std::size_t end = 0;
    std::string kind;    // text, timetext, fixedsymbol, nameday, stationtext, group, member
    std::string member;  // the NFmiSymbolGroup enum of a group member (dNumber, ...)
  };

  // A converted cell of a table (NFmiDaliWriterTables.cpp)
  struct TableCell;

  // Object conversion (NFmiDaliWriterObjects.cpp)
  void Convert(Block& theBlock);
  void ConvertSegment(Block& theBlock);
  void AddObject(Block& theBlock,
                 const Group& theGroup,
                 NFmiPressScaling* theObject,
                 const NFmiRectScale& theScale,
                 const NFmiPoint& thePlace,
                 const StepTime* theStepTime);
  void AddText(Block& theBlock,
               const Group& theGroup,
               NFmiPressText* theText,
               const NFmiRectScale& theScale,
               const NFmiPoint& thePlace,
               const StepTime* theStepTime);
  void AddImage(Block& theBlock,
                const Group& theGroup,
                NFmiPressImage* theImage,
                const NFmiRectScale& theScale);
  void AddSymbol(Block& theBlock,
                 const Group& theGroup,
                 NFmiPsSymbol* theSymbol,
                 const NFmiRectScale& theScale,
                 const NFmiPoint& thePlace);
  void AddBackground(Block& theBlock, const Group& theGroup, std::size_t theIndex);
  Json::Value FontAttributes(Block& theBlock, NFmiPressText* theText, double theSize) const;
  Json::Value FontStyle(Block& theBlock,
                        const std::string& thePostScriptFont,
                        const FmiGenericColor& theColor,
                        double theSize) const;

  // Segment cells -> table layers (NFmiDaliWriterTables.cpp)
  void ConvertTables(Block& theBlock,
                     NFmiPressParam* theParam,
                     const std::vector<SubRange>& theSubs);
  bool MakeCell(Block& theBlock,
                NFmiPressParam* theParam,
                NFmiParamRect* theRect,
                TableCell& theCell);
  bool MakeNumberCell(Block& theBlock, NFmiParamRect* theRect, TableCell& theCell);
  bool MakeLetterCell(Block& theBlock, NFmiParamRect* theRect, TableCell& theCell);
  bool MakeSymbolCell(Block& theBlock, NFmiParamRect* theRect, TableCell& theCell);
  bool MakeTimeCell(Block& theBlock, NFmiParamRect* theRect, TableCell& theCell);
  void AddAggregate(Block& theBlock, NFmiParamRect* theRect, TableCell& theCell);
  void AddColourClasses(NFmiParamRect* theRect, TableCell& theCell);
  std::string CellClass(Block& theBlock,
                        const std::string& thePostScriptFont,
                        const FmiGenericColor& theColor,
                        double theSize,
                        int theAlignment,
                        double theLetterSpacing = 0);
  std::string ColourClass(const FmiGenericColor& theColor);
  std::string SymbolName(const std::string& theSet, const std::string& theSymbol, bool& theFound);
  Json::Value MultiSymbolRules(Block& theBlock,
                               NFmiParamRect* theRect,
                               const std::string& theSet,
                               std::size_t theStart,
                               std::size_t theEnd,
                               TableCell& theCell);
  const std::map<std::string, double>& Variables();
  const std::set<std::string>* HandledSet(const std::set<std::string>& theNames);
  std::string EpsSymbol(const std::string& theFile, std::string& theKind) const;
  bool EpsBoundingBox(std::string& theFile, double theBox[4]) const;
  std::string BlockValue(const Block& theBlock,
                         std::size_t theStart,
                         std::size_t theEnd,
                         const std::set<std::string>& theNames) const;
  void DayAndHour(const NFmiMetTime& theTime, int& theDay, int& theHour) const;
  void MarkHandled(std::size_t theStart, std::size_t theEnd, const std::set<std::string>* theNames);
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
  std::vector<DaliKeywordToken> itsTokens;        // keyword tokens of the .pss
  std::vector<HandledRange> itsHandled;
  DaliFontTable itsFonts;
  std::set<std::string> itsAssets;  // asset manifest lines
  std::size_t itsLayerCount = 0;    // converted layers
  std::vector<std::string> itsDataDirs;
  std::string itsGridDataDir;  // the first gridded Data (the product producer)
  std::string itsLanguage;
  std::vector<std::string> itsNotes;          // product level report notes
  std::vector<std::string> itsSettingsNotes;  // season_status.txt -> settings.json
  std::size_t itsMarkerEvents = 0;            // condition markers seen by the parser
  std::size_t itsMarkerTokens = 0;            // condition markers in the definition

  // Tables
  std::map<std::string, Json::Value> itsStyles;        // CSS selector -> properties (defs.styles)
  std::map<std::string, std::string> itsStyleNames;    // style key -> class name
  std::map<std::string, std::string> itsColourNames;   // fill -> value class name
  std::map<std::string, Json::Value> itsMappingFiles;  // table name -> rules file contents
  std::deque<std::set<std::string>> itsHandledSets;    // owners of HandledRange::names
  std::map<std::string, double> itsVariables;          // $# variables of season_status.txt
  bool itsVariablesRead = false;
};

// ======================================================================
