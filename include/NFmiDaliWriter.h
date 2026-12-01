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

#include "DaliBlocks.h"
#include "DaliConditions.h"
#include "DaliText.h"

#include <json/json.h>
#include <newbase/NFmiMetTime.h>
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
struct FmiGenericColor;

// ----------------------------------------------------------------------
/*!
 * PostScript page coordinates (y up, BoundingBox bx1 by1 bx2 by2) to the
 * Dali page (y down, origin at the top left corner of the trim):
 * X = x - bx1, Y = by2 - y.
 */
// ----------------------------------------------------------------------

// The place of a top level block in qdpress's write order (NFmiPressProduct::WritePS): the
// background pass (background, map), the product level objects (subimages, images, texts, ...)
// not written last, the fixed symbol locations "before segments", the segments, the fixed symbol
// locations after them, and the objects written last (#MakeAsLast, after #MakeElementsAfterSegments).
// A segment does not take #SubImage, so a subimage after a segment is a product level object.
enum DaliDrawPhase
{
  kDaliPhaseBackground = 0,
  kDaliPhaseObjects,
  kDaliPhaseSymbolsBefore,
  kDaliPhaseSegments,
  kDaliPhaseSymbolsAfter,
  kDaliPhaseObjectsLast
};
DaliDrawPhase DaliDrawPhaseOf(const std::string& theKind, bool theWriteLast);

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
  // An extra prefix after those of the table (press::converterprefixes), ignored if present
  void AddPrefix(const std::string& thePrefix);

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

// The figure of a matplotlib EPS (graph partials): "x y translate" and "w h 0 0 clipbox" after
// %%EndProlog give the page box {x, y, x + w, y + h}; the %%BoundingBox is that box rounded to
// whole points. False (theBox unchanged) if the file is not such an EPS.
bool DaliMatplotlibFigure(const std::string& theFile, double theBox[4]);

// The chart margins of the matplotlib axes [left, bottom, width, height] (figure fractions) in a
// chart of the given size: {left, right, top, bottom}
Json::Value DaliChartMargins(const Json::Value& theAxes, double theWidth, double theHeight);

// The layer projection of a segment map (#Map) over its page rectangle: theArea = the area XY
// rectangle {left, top, right, bottom} (y up from the page bottom, as qdpress places the grid
// points of StationsFromData), theWorld = its world corners {x1, y1, x2, y2}, the page top left
// corner and the segment group origin (Dali page points, y down). Returns the projection (whole
// pixels; the world box grows right and down by the rounding) and sets theX, theY to the map's
// top left corner in the group; null if the rectangle is empty.
Json::Value DaliMapBox(const std::string& theCrs,
                       const double theArea[4],
                       const double theWorld[4],
                       double thePageLeft,
                       double thePageTop,
                       double theGroupX,
                       double theGroupY,
                       double& theX,
                       double& theY);

// The place of a pointgrid location in time step (theStepDx, theStepDy): theX, theY = the page
// point of the station in the first step, relative to the segment group at (theGroupX,
// theGroupY). Normally the step shift is in x and y. With isoline labels the layer projection is
// the segment map of the first step and the data is sampled around x, y: the shift is the offset
// dx, dy (drawing and thinning only), written when not zero.
Json::Value DaliPointPlace(double theX,
                           double theY,
                           double theStepDx,
                           double theStepDy,
                           double theGroupX,
                           double theGroupY,
                           bool theIsolineLabels);

// A centres layer of method persistence (Extremes = <max> <min>) in a group at (theX, theY)
Json::Value DaliCentresGroup(const std::string& theQid,
                             const std::string& theProducer,
                             const std::string& theParameter,
                             const Json::Value& theProjection,
                             const Json::Value& theAt,
                             const std::string& theMaxText,
                             const std::string& theMinText,
                             const std::string& theClass,
                             double theX,
                             double theY);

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
  // With a customers root the product and its superblock definitions go to
  // <root>/<customer>/products/converted/ and <root>/<customer>/superblocks/converted/<product>/,
  // the customer from customers.json (default: the product name).
  void Write(const std::string& theOutDir, const std::string& theCustomersRoot = "");

  // The directory of the public converter data (producers.json, aliases.json, ...):
  // press::converterpath if set, else data/converter next to the executable, else
  // /usr/share/smartmet/press/converter
  static std::string DefaultDataDir();

  // The directory of the private, product derived converter data (repeats.json, partials.json,
  // contourmaps.json, symbolsets.json, areas.json, customers.json): press::converterprivatepath,
  // empty if not set. A file found there is used instead of the public one of the same name.
  static std::string DefaultPrivateDataDir();
  void SetPrivateDataDir(const std::string& theDir) { itsPrivateDataDir = theDir; }

  // The customer of the product in customers.json (the product name if none) and the
  // reference rewrites of customers.json applied to the written JSON
  std::string Customer() const;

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
    // live partial views: (number of layers of the group before the view, the view); the page
    // view is split there so that the partial keeps its place in the drawing order
    std::vector<std::pair<Json::ArrayIndex, Json::Value>> views;
    // #if blocks: the conditions of the open blocks (AND) and their directives
    std::vector<DaliCondition> conditions;
    std::vector<std::string> conditionSources;
    bool localHour = false;  // #ifWinterTime Hour = 22 #else Hour = 21: 00 local time
    // data availability conditions of the whole group (a segment qdpress drops when its data
    // time is missing): Dali "condition" objects, nested groups like the #if conditions
    std::vector<Json::Value> dataConditions;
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

  // A converted cell of a table or pointgrid: one or more Dali cells at an offset from the
  // station point, plus what decides where it is drawn (NFmiDaliWriterTables.cpp)
  struct TableCell
  {
    struct Part
    {
      Json::Value json;  // the Dali cell without dx/dy/active_*
      double dx = 0;     // offset of the anchor from the station point (page, y down)
      double dy = 0;
    };

    std::string kind;  // number, text, symbol, multisymbol, time, suntime, image
    std::string qid;   // for notes
    std::vector<Part> parts;
    int relHour = 0;               // momentary cell hour relative to the segment hour
    bool stationActivity = false;  // StationTableActive applies (#Number, #Time)
    // rotating symbols: qdpress VerticalLongitude (map north correction), kFloatMissing if none;
    // a pointgrid rotates from true north on a polar stereographic map with this lon_0
    double verticalLongitude = kFloatMissing;
    std::set<std::string> handled;  // enum names of the converted keywords
    std::vector<std::string> notes;
    // EquidistanceMarking/EquidistanceAndAdjusting: the isoline_label of a pointgrid (else null)
    Json::Value isolineLabel;

    // time cells: the format and class
    std::string timeFormat;
    std::string timeClass;
    bool finnishTimezone = false;  // FinnishTimezone: Finnish time instead of the station's
    bool sunrise = false;          // suntime: sunrise (else sunset)

    // fixed symbols (#FixedSymbol in #Parameters): image layers
    std::string symbol;
    double x = 0;  // top left corner relative to the station point
    double y = 0;
    double width = 0;
    double height = 0;
  };

  // A station of a segment as qdpress draws it (NFmiPressParam::WritePS station loop)
  struct SegmentStation
  {
    std::size_t index = 0;  // 1-based, as qdpress counts (GetCurrentStationStep)
    double X = 0;           // page point (Dali coordinates)
    double Y = 0;
    std::string name;  // UTF-8
    double lon = 0;
    double lat = 0;
    double offX = 0;  // locations[].dx/dy: from the regular position in the table
    double offY = 0;
    unsigned long ident = 0;
    std::string defName;  // ISO-8859-1, as in the definition
  };

  // A time step of a segment (NFmiPressParam::WritePS time loop)
  struct SegmentStep
  {
    int index = 0;  // 1-based
    double dX = 0;  // offset of the station point (page)
    double dY = 0;
    NFmiMetTime time;
  };

  // #StationName: the text offset from the station point and its class
  struct NameText
  {
    double dx = 0;
    double dy = 0;
    std::string cls;
    Json::Value suffix;  // the name cell time_suffix (a #SubTimeText), null if none
  };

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
  // A live partial with a Dali view (partials.json (private converter data)): a view at the image
  // rectangle including the view file; false if the partial has no view
  bool AddPartialView(Block& theBlock,
                      NFmiPressImage* theImage,
                      const NFmiRectScale& theScale,
                      const std::string& theStem,
                      const std::string& theQid);
  const Json::Value& Partials();
  // contourmaps.json (private converter data) and areas.json: the live partials drawn as contourmap blocks
  const Json::Value& Contours();
  void AddContourMap(Block& theBlock,
                     const std::string& theKey,
                     const std::string& theQid,
                     const Json::Value& theAt,
                     const std::string& theTransform,
                     double theXsize,
                     double theYsize,
                     NFmiPressImage* theImage);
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
                TableCell& theCell,
                bool theAreaOperation = false);
  void PlaceCell(Block& theBlock,
                 NFmiPressParam* theParam,
                 NFmiParamRect* theRect,
                 std::size_t theStart,
                 std::size_t theEnd,
                 TableCell& theCell);
  Json::Value TimeCell(Block& theBlock,
                       const TableCell& theCell,
                       const SegmentStation& theStation,
                       double theDx,
                       double theDy);

  // Map placed segments -> pointgrid layers, sun times -> timetext layers, area operations ->
  // extreme layers, graph partials -> chart layers (NFmiDaliWriterPoints.cpp)
  void EmitPointgrids(Block& theBlock,
                      NFmiPressParam* theParam,
                      const std::vector<SegmentStation>& theStations,
                      const std::vector<SegmentStep>& theSteps,
                      const std::vector<TableCell>& theCells,
                      const std::vector<bool>& theMade,
                      const std::vector<NameText>& theNames,
                      const std::set<int>& theRelHours,
                      const std::string& theProducer);
  // Extremes = <max> <min> letters (NFmiPressParam::SetMaxMinPoints) -> centres layers of method
  // persistence, one per time step
  void EmitCentres(Block& theBlock,
                   NFmiPressParam* theParam,
                   const std::vector<SegmentStep>& theSteps,
                   const std::vector<TableCell>& theCells,
                   const std::vector<std::size_t>& theRects,
                   const std::string& theProducer);
  void EmitSunTime(Block& theBlock,
                   const TableCell& theCell,
                   const SegmentStation& theStation,
                   const SegmentStep& theStep,
                   int& theCounter);
  void EmitImageCell(
      Block& theBlock, const TableCell& theCell, double theX, double theY, int& theCounter);
  void ConvertExtremes(Block& theBlock,
                       NFmiPressParam* theParam,
                       const std::vector<SubRange>& theRectRanges,
                       bool theRangesOk);
  bool AddChart(Block& theBlock,
                const Group& theGroup,
                const std::string& theFile,
                const double theBox[4],
                double theLeft,
                double theTop,
                double theWidth,
                double theHeight);
  const Json::Value& Charts();
  // The time zone of the qdpress host (product day, local hours): press::tz, else TZ, else the
  // system zone (/etc/localtime), else UTC
  std::string HostZone() const;
  const Json::Value& Symbols();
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
  // The Dali condition "data" of a segment time (qdpress drops the segment when its time is
  // not in the data); null when qdpress has no such test or Dali cannot express it
  Json::Value DataCondition(NFmiPressParam& theParam,
                            const Block& theBlock,
                            const NFmiMetTime& theTime) const;
  void MarkHandled(std::size_t theStart, std::size_t theEnd, const std::set<std::string>* theNames);
  Json::Value MakeProduct() const;
  const Json::Value& SymbolSets() const;
  std::string MakeReport() const;
  std::string LineText(std::size_t theLine) const;
  std::size_t LineOf(std::size_t theOffset) const;
  std::size_t BlockOf(std::size_t theOffset) const;
  // True if a keyword with the enum name (e.g. "dHour") is written in the block
  bool BlockHasKeyword(const Block& theBlock, const std::string& theEnumName) const;

  NFmiPressProduct& itsProduct;
  std::string itsProductName;
  std::string itsDefinitionFile;
  std::string itsDataDir;
  std::string itsPrivateDataDir;

  // The path of a converter data file: the private directory first, then the public one. A
  // private (product derived) file missing from the private directory gets a report note.
  std::string DataFile(const std::string& theName, bool thePrivate) const;
  const Json::Value& CustomerTable() const;
  std::string Rewrite(std::string theText) const;
  mutable bool itsCustomerTableRead = false;
  mutable Json::Value itsCustomerTable;
  mutable std::set<std::string> itsMissingPrivate;

  DaliProducerTable itsProducers;
  DaliAliasTable itsAliases;

  std::string itsText;  // the .pss (ISO-8859-1)
  std::vector<std::size_t> itsLineStarts;
  DaliPageTransform itsPage;
  std::string itsPageSource;
  double itsTolerance = 10;  // Tolerance of the start EPS (paragraph line fitting)
  bool itsToleranceRead = false;
  std::string itsStartEpsName;
  double ParagraphTolerance();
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
  Json::Value itsCharts;  // data/converter/charts.json (graph partials -> chart templates)
  bool itsChartsRead = false;
  Json::Value itsSymbols;  // data/converter/symbols.json (substitutes of missing symbol files)
  bool itsSymbolsRead = false;
  Json::Value itsPartials;  // partials.json (private converter data) (live partials -> Dali views)
  bool itsPartialsRead = false;
  std::map<std::string, std::string> itsRefs;   // product refs: view name -> json: include
  Json::Value itsDefsLayers{Json::arrayValue};  // defs.layers (clip paths of partial views)
  // Contour maps of live partials (contourmaps.json (private converter data), areas.json)
  Json::Value itsContours;
  Json::Value itsAreas;
  bool itsContoursRead = false;
  std::map<std::string, Json::Value> itsExtraFiles;  // customer path -> contents (areas, isobands)
  mutable Json::Value itsSymbolSets;  // symbolsets.json (private converter data)
  mutable bool itsSymbolSetsRead = false;
  mutable DaliBlocks::Result itsBlockResult;         // the result of the last MakeProduct
};

// ======================================================================
