// ======================================================================
/*!
 * \file
 * \brief Implementation of class NFmiDaliWriter (qdpress -J)
 */
// ======================================================================

#include "NFmiDaliWriter.h"
#include "DaliBlocks.h"

#include "DaliJson.h"
#include "DaliTimeFormat.h"
#include "NFmiNamedQueryData.h"
#include "NFmiPressErrors.h"
#include "NFmiPressImage.h"
#include "NFmiPressParam.h"
#include "NFmiPressProduct.h"
#include "NFmiPressSameSymbols.h"
#include "NFmiPressScaling.h"
#include "NFmiSettings.h"
#include "NFmiStationPoint.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace
{
// Classes whose keywords are valid on the top level of a product
const std::set<std::string> kProductClasses = {
    "NFmiPressProduct", "NFmiPressTimeDescription", "NFmiPressDescription", "NFmiDescription"};

// Page level keywords the writer converts (or uses for the coordinates)
const std::set<std::string> kHandledPage = {"NFmiPressProduct::dUniBoundingBorder",
                                            "NFmiPressProduct::dBoundingBorder",
                                            "NFmiPressProduct::dPageSize",
                                            "NFmiPressProduct::dDataFile",
                                            // the climatology year of YearData segments
                                            // (MakeCell: aggregate years)
                                            "NFmiPressProduct::dYearDataFile",
                                            "NFmiPressProduct::dProductSizeFactor",
                                            "NFmiPressProduct::dMapDefSize",
                                            "NFmiPressProduct::dPlottingView",
                                            "NFmiPressProduct::dEncoding",
                                            "NFmiPressDescription::dLanguage",
                                            "NFmiPressProduct::dMapFile",
                                            // text defaults inherited by the converted texts
                                            "NFmiPressDescription::dDescFont",
                                            "NFmiPressDescription::dDescTextSize",
                                            "NFmiPressDescription::dDescTextAlignment",
                                            "NFmiPressDescription::dColor",
                                            "NFmiPressDescription::dRGBColor"};

// Page level keywords that do not affect rendering (file naming, delivery, failure policy)
const std::set<std::string> kIgnoredPage = {"NFmiPressProduct::dProduct",
                                            "NFmiPressProduct::dProductNameFormat",
                                            "NFmiPressProduct::dProductNameTimeFormat",
                                            "NFmiPressProduct::dSecondProductNameTimeFormat",
                                            "NFmiPressProduct::dProductWithPressTimeStamp",
                                            "NFmiPressProduct::dProductWithTimeStamp",
                                            "NFmiPressProduct::dProductWithDataTimeStamp",
                                            "NFmiPressProduct::dTimeStampFormat",
                                            "NFmiPressProduct::dOutDir",
                                            "NFmiPressProduct::dNumberAddingToName",
                                            "NFmiPressProduct::dChangeScandinavian",
                                            "NFmiPressProduct::dMagicSavePath",
                                            "NFmiPressProduct::dAllDataFilesCritical",
                                            "NFmiPressProduct::dDataFilesNotCritical",
                                            "NFmiPressProduct::dMandatoryDataFile"};

// Values that are syntax, not features
const std::set<std::string> kSyntax = {"dComment", "dEndComment", "dEnd"};

// Top level object keywords -> block kind
std::string ObjectKind(int theKeyword)
{
  switch (theKeyword)
  {
    case dPressParam:
      return "segment";
    case dTextObject:
      return "text";
    case dColumnTextObject:
      return "columntext";
    case dTimeTextObject:
      return "timetext";
    case dOrigTimeObject:
      return "analysistime";
    case dComputerTimeTextObject:
      return "computertime";
    case dNameDay:
      return "nameday";
    case dImageObject:
      return "fixedsymbol";
    case dSubImage:
      return "subimage";
    case dSymbolPlaces:
      return "fixedsymbollocations";
    case dMapArea:
      return "map";
    case dMapFile:
      return "background";
    default:
      return "";
  }
}

std::vector<void*> Items(NFmiVoidPtrList& theList)
{
  std::vector<void*> items;
  NFmiVoidPtrIterator iter(theList);
  iter.Reset();
  void* item = iter.Next();
  while (item != nullptr)
  {
    items.push_back(item);
    item = iter.Next();
  }
  return items;
}

std::string LanguageCode(FmiLanguage theLanguage)
{
  switch (theLanguage)
  {
    case kFinnish:
      return "fi";
    case kSwedish:
      return "sv";
    case kEnglish:
      return "en";
    case kSpanish:
      return "es";
    case kGermany:
      return "de";
    case kFrench:
      return "fr";
    case kSaame:
      return "se";
    case kLatvian:
      return "lv";
    default:
      return "";
  }
}

// Markdown table cell from ISO-8859-1 source text
std::string Cell(const std::string& theLatin1)
{
  std::string text = DaliJson::Latin1ToUtf8(theLatin1);
  std::string out;
  for (char c : text)
  {
    if (c == '|')
      out += "\\|";
    else if (c == '`')
      out += '\'';
    else if (c == '\t' || c == '\r')
      out += ' ';
    else
      out += c;
  }
  // trim
  const auto first = out.find_first_not_of(' ');
  if (first == std::string::npos)
    return "";
  const auto last = out.find_last_not_of(' ');
  out = out.substr(first, last - first + 1);
  if (out.size() > 160)
    out = out.substr(0, 157) + "...";
  return out;
}

std::string ReadWholeFile(const std::string& theFileName)
{
  std::ifstream in(theFileName, std::ios::in | std::ios::binary);
  if (!in)
    throw std::runtime_error("Cannot read " + theFileName);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

void WriteWholeFile(const std::string& theFileName, const std::string& theContents)
{
  std::ofstream out(theFileName, std::ios::out | std::ios::binary | std::ios::trunc);
  if (!out)
    throw std::runtime_error("Cannot write " + theFileName);
  out << theContents;
  if (!out)
    throw std::runtime_error("Failed writing " + theFileName);
}

}  // namespace

bool DaliIsEndMarker(const std::string& theLatin1Token)
{
  auto lower = DaliJson::Latin1ToLower(theLatin1Token);
  if (lower.empty() || lower.front() != '#')
    return false;
  auto endsWith = [&lower](const std::string& suffix)
  {
    return lower.size() > suffix.size() &&
           lower.compare(lower.size() - suffix.size(), suffix.size(), suffix) == 0;
  };
  return lower == "#" || endsWith("end") || endsWith("loppu");
}

namespace
{
// %%BoundingBox of a start EPS file
bool StartEpsBoundingBox(const std::string& theFileName, double box[4])
{
  std::ifstream in(theFileName);
  std::string line;
  while (std::getline(in, line))
  {
    if (line.rfind("%%BoundingBox:", 0) == 0)
    {
      std::istringstream s(line.substr(14));
      return static_cast<bool>(s >> box[0] >> box[1] >> box[2] >> box[3]);
    }
  }
  return false;
}

// "/Tolerance 10 def" of a start EPS: the width a paragraph line may miss before the next word is
// hyphenated
bool StartEpsTolerance(const std::string& theFileName, double& theTolerance)
{
  std::ifstream in(theFileName);
  std::string line;
  while (std::getline(in, line))
  {
    if (line.rfind("/Tolerance", 0) == 0)
    {
      std::istringstream s(line.substr(10));
      return static_cast<bool>(s >> theTolerance);
    }
  }
  return false;
}

}  // namespace

// ======================================================================
// DaliPageTransform
// ======================================================================

DaliPageTransform::DaliPageTransform(double theX1, double theY1, double theX2, double theY2)
    : itsX1(std::min(theX1, theX2)),
      itsY1(std::min(theY1, theY2)),
      itsX2(std::max(theX1, theX2)),
      itsY2(std::max(theY1, theY2))
{
}

// ======================================================================
// DaliProducerTable
// ======================================================================

void DaliProducerTable::Load(const std::string& theFileName)
{
  Set(DaliJson::ReadFile(theFileName));
}

void DaliProducerTable::Set(const Json::Value& theTable)
{
  itsPrefixes.clear();
  itsOriginalPrefixes.clear();
  itsProducers.clear();
  for (const auto& prefix : theTable["prefixes"])
  {
    itsOriginalPrefixes.push_back(prefix.asString());
    itsPrefixes.push_back(DaliJson::Latin1ToLower(prefix.asString()));
  }
  const auto& producers = theTable["producers"];
  for (const auto& name : producers.getMemberNames())
    itsProducers[Relative(name)] = producers[name].asString();
}

void DaliProducerTable::AddPrefix(const std::string& thePrefix)
{
  if (std::find(itsOriginalPrefixes.begin(), itsOriginalPrefixes.end(), thePrefix) !=
      itsOriginalPrefixes.end())
    return;
  itsOriginalPrefixes.push_back(thePrefix);
  itsPrefixes.push_back(DaliJson::Latin1ToLower(thePrefix));
}

std::string DaliProducerTable::Relative(const std::string& theDirectory) const
{
  std::string dir = DaliJson::Latin1ToLower(theDirectory);
  while (dir.size() > 1 && dir.back() == '/')
    dir.pop_back();
  for (const auto& prefix : itsPrefixes)
  {
    if (dir.rfind(prefix, 0) == 0)
    {
      dir = dir.substr(prefix.size());
      break;
    }
  }
  return dir;
}

std::string DaliProducerTable::Find(const std::string& theDirectory) const
{
  auto it = itsProducers.find(Relative(theDirectory));
  if (it == itsProducers.end())
    return "";
  return it->second;
}

std::string DaliProducerTable::Producer(const std::string& theDirectory) const
{
  auto producer = Find(theDirectory);
  if (!producer.empty())
    return producer;
  return "unmapped:" + DaliJson::Latin1ToUtf8(Relative(theDirectory));
}

// ======================================================================
// DaliAliasTable
// ======================================================================

void DaliAliasTable::Load(const std::string& theFileName)
{
  Set(DaliJson::ReadFile(theFileName));
}

void DaliAliasTable::Set(const Json::Value& theTable)
{
  itsAliases.clear();
  const auto& aliases = theTable["aliases"];
  for (const auto& alias : aliases.getMemberNames())
  {
    std::vector<std::string> values;
    for (const auto& value : aliases[alias])
      values.push_back(value.asString());
    std::sort(values.begin(), values.end());
    itsAliases[alias] = values;
  }
}

const std::vector<std::string>* DaliAliasTable::Find(const std::string& theLatin1Token) const
{
  auto key = DaliJson::Latin1ToUtf8(DaliJson::Latin1ToLower(theLatin1Token));
  auto it = itsAliases.find(key);
  if (it == itsAliases.end())
    return nullptr;
  return &it->second;
}

std::string DaliAliasTable::Canonical(const std::vector<std::string>& theValues,
                                      const std::set<std::string>& theClasses)
{
  std::set<std::string> names;
  if (!theClasses.empty())
  {
    for (const auto& value : theValues)
    {
      auto pos = value.find("::");
      if (pos != std::string::npos && theClasses.count(value.substr(0, pos)) > 0)
        names.insert(value.substr(pos + 2));
    }
  }
  if (names.empty())
  {
    for (const auto& value : theValues)
    {
      auto pos = value.find("::");
      names.insert(pos == std::string::npos ? value : value.substr(pos + 2));
    }
  }
  std::string out;
  for (const auto& name : names)
  {
    if (!out.empty())
      out += '/';
    out += name;
  }
  return out;
}

// ======================================================================
// Keyword scanner
// ======================================================================

std::vector<DaliKeywordToken> DaliScanKeywordTokens(const std::string& theText)
{
  std::vector<DaliKeywordToken> result;
  std::size_t pos = 0;
  std::size_t line = 1;
  while (pos < theText.size())
  {
    auto eol = theText.find('\n', pos);
    if (eol == std::string::npos)
      eol = theText.size();

    // tokens of this line, quoted strings removed
    struct Tok
    {
      std::size_t offset;
      std::string text;
      bool quoted;
    };
    std::vector<Tok> toks;
    bool inQuote = false;
    std::size_t i = pos;
    while (i < eol)
    {
      while (i < eol && std::isspace(static_cast<unsigned char>(theText[i])) != 0)
        ++i;
      if (i >= eol)
        break;
      std::size_t j = i;
      while (j < eol && std::isspace(static_cast<unsigned char>(theText[j])) == 0)
        ++j;
      std::string text = theText.substr(i, j - i);
      bool quoted = inQuote || text.front() == '"';
      if (!inQuote && text.front() == '"')
        inQuote = !(text.size() > 1 && text.back() == '"');
      else if (inQuote && text.back() == '"')
        inQuote = false;
      toks.push_back(Tok{i, text, quoted});
      i = j;
    }

    for (std::size_t k = 0; k < toks.size(); k++)
    {
      const auto& tok = toks[k];
      if (tok.quoted || tok.text == "=")
        continue;
      if (tok.text.front() == '=')
        continue;
      const bool next = (k + 1 < toks.size() && toks[k + 1].text.front() == '=');
      const bool first = (k == 0);
      const bool hash = (tok.text.front() == '#');
      if (!first && !hash && !next)
        continue;
      // numbers are values even at the start of a line
      const char c = tok.text.front();
      if ((std::isdigit(static_cast<unsigned char>(c)) != 0) || c == '-' || c == '+' || c == '.')
        continue;
      DaliKeywordToken out;
      out.offset = tok.offset;
      out.line = line;
      out.token = tok.text;
      out.beforeEqual = next;
      result.push_back(out);
    }

    pos = eol + 1;
    ++line;
  }
  return result;
}

// ======================================================================
// NFmiDaliWriter
// ======================================================================

NFmiDaliWriter::NFmiDaliWriter(NFmiPressProduct& theProduct,
                               std::string theProductName,
                               std::string theDefinitionFile,
                               std::string theConverterDataDir)
    : itsProduct(theProduct),
      itsProductName(std::move(theProductName)),
      itsDefinitionFile(std::move(theDefinitionFile)),
      itsDataDir(std::move(theConverterDataDir))
{
}

std::string NFmiDaliWriter::DefaultDataDir()
{
  if (NFmiSettings::IsSet("press::converterpath"))
    return NFmiSettings::Require<std::string>("press::converterpath");

  std::error_code ec;
  auto exe = std::filesystem::read_symlink("/proc/self/exe", ec);
  if (!ec)
  {
    auto dir = exe.parent_path() / "data" / "converter";
    if (std::filesystem::exists(dir / "producers.json", ec))
      return dir.string();
  }
  return "/usr/share/smartmet/press/converter";
}

std::string NFmiDaliWriter::DefaultPrivateDataDir()
{
  return NFmiSettings::Optional<std::string>("press::converterprivatepath", "");
}

std::string NFmiDaliWriter::DataFile(const std::string& theName, bool thePrivate) const
{
  std::error_code ec;
  if (!itsPrivateDataDir.empty())
  {
    const std::string file = itsPrivateDataDir + "/" + theName;
    if (std::filesystem::exists(file, ec))
      return file;
  }
  if (thePrivate)
    itsMissingPrivate.insert(theName);
  return itsDataDir + "/" + theName;
}

const Json::Value& NFmiDaliWriter::CustomerTable() const
{
  if (!itsCustomerTableRead)
  {
    itsCustomerTableRead = true;
    std::error_code ec;
    const std::string file = DataFile("customers.json", true);
    if (std::filesystem::exists(file, ec))
      itsCustomerTable = DaliJson::ReadFile(file);
  }
  return itsCustomerTable;
}

std::string NFmiDaliWriter::Customer() const
{
  const auto& customer = CustomerTable()["customers"][itsProductName];
  return customer.isString() ? customer.asString() : itsProductName;
}

// The reference rewrites of customers.json ([{"from": ..., "to": ...}], in order) on the
// serialised JSON: material shared by several customers referred to by its shared location
std::string NFmiDaliWriter::Rewrite(std::string theText) const
{
  for (const auto& rewrite : CustomerTable()["rewrites"])
  {
    const std::string from = rewrite["from"].asString();
    const std::string to = rewrite["to"].asString();
    if (from.empty())
      continue;
    for (auto pos = theText.find(from); pos != std::string::npos;
         pos = theText.find(from, pos + to.size()))
      theText.replace(pos, from.size(), to);
  }
  return theText;
}

std::size_t NFmiDaliWriter::LineOf(std::size_t theOffset) const
{
  auto it = std::upper_bound(itsLineStarts.begin(), itsLineStarts.end(), theOffset);
  return static_cast<std::size_t>(std::distance(itsLineStarts.begin(), it));  // 1-based
}

std::string NFmiDaliWriter::LineText(std::size_t theLine) const
{
  if (theLine == 0 || theLine > itsLineStarts.size())
    return "";
  auto start = itsLineStarts[theLine - 1];
  auto end = itsText.find('\n', start);
  if (end == std::string::npos)
    end = itsText.size();
  return itsText.substr(start, end - start);
}

// Index of the block containing the offset, or itsBlocks.size() for the text before the first
// top level keyword (the "#!PressProduct" line)
std::size_t NFmiDaliWriter::BlockOf(std::size_t theOffset) const
{
  for (std::size_t i = itsBlocks.size(); i > 0; i--)
    if (itsBlocks[i - 1].start <= theOffset)
      return i - 1;
  return itsBlocks.size();
}

bool NFmiDaliWriter::BlockHasKeyword(const Block& theBlock, const std::string& theEnumName) const
{
  for (const auto& tok : itsTokens)
  {
    if (tok.offset < theBlock.start || tok.offset >= theBlock.end)
      continue;
    const auto* values = itsAliases.Find(tok.token);
    if (values == nullptr)
      continue;
    for (const auto& value : *values)
    {
      const auto pos = value.find("::");
      if ((pos == std::string::npos ? value : value.substr(pos + 2)) == theEnumName)
        return true;
    }
  }
  return false;
}

void NFmiDaliWriter::ReadPreprocessed()
{
  const auto& pss = itsProduct.GetPreprocessedFileName();
  if (pss.empty())
    throw std::runtime_error("The preprocessed definition file name is not known");
  itsText = ReadWholeFile(pss);
  itsLineStarts.clear();
  itsLineStarts.push_back(0);
  for (std::size_t i = 0; i < itsText.size(); i++)
    if (itsText[i] == '\n' && i + 1 < itsText.size())
      itsLineStarts.push_back(i + 1);
}

// The Tolerance of the start EPS of the page size, read when a paragraph text needs it
double NFmiDaliWriter::ParagraphTolerance()
{
  if (!itsToleranceRead)
  {
    itsToleranceRead = true;
    const auto inc = NFmiSettings::Optional<std::string>("press::incpath", "");
    if (inc.empty() || !StartEpsTolerance(inc + "/" + itsStartEpsName, itsTolerance))
      itsNotes.push_back("No Tolerance in " + itsStartEpsName + ": paragraph texts use " +
                         DaliJson::FormatNumber(itsTolerance));
  }
  return itsTolerance;
}

DaliDrawPhase DaliDrawPhaseOf(const std::string& theKind, bool theWriteLast)
{
  if (theKind == "background" || theKind == "map")
    return kDaliPhaseBackground;
  if (theKind == "segment")
    return kDaliPhaseSegments;
  if (theKind == "fixedsymbollocations")
    return theWriteLast ? kDaliPhaseSymbolsAfter : kDaliPhaseSymbolsBefore;
  return theWriteLast ? kDaliPhaseObjectsLast : kDaliPhaseObjects;
}

void NFmiDaliWriter::MakePage()
{
  // The start EPS of the page size: its bounding box is the page (without BoundingBox) and its
  // Tolerance the one of the paragraph texts
  std::string name;
  switch (itsProduct.itsPageSize)
  {
    case kA3Maisema:
      name = "startEpsA3Maisema.ps";
      break;
    case kA3:
      name = "startEpsA3Potretti.ps";
      break;
    case kLetter:
      name = "startEpsLetter.ps";
      break;
    case kA4Maisema:
      name = "startEpsA4Maisema.ps";
      break;
    case kA4:
      name = "startEpsA4Potretti.ps";
      break;
    default:
      name = "startEpsUniversal.ps";
      break;
  }
  itsStartEpsName = name;

  const NFmiRect& bb = itsProduct.itsBoundingBorder;
  if (!bb.IsEmpty())
  {
    // The EPS page is the BoundingBox truncated to whole points (NFmiWriteBoundingBox)
    itsPage = DaliPageTransform(std::trunc(bb.Left()),
                                std::trunc(bb.Top()),
                                std::trunc(bb.Right()),
                                std::trunc(bb.Bottom()));
    itsPageSource = "BoundingBox/GifRectangle";
  }
  else
  {
    double box[4] = {0, 0, 0, 0};
    const std::string file = NFmiSettings::Require<std::string>("press::incpath") + "/" + name;
    if (StartEpsBoundingBox(file, box))
      itsPage = DaliPageTransform(box[0], box[1], box[2], box[3]);
    itsPageSource = "PageSize (" + name + ")";
  }
  if (!itsPage.IsValid())
    itsNotes.push_back(
        "No page size: neither BoundingBox nor a PageSize with a start EPS bounding box. "
        "press.page is omitted and coordinates are not transformed.");

  itsLanguage = LanguageCode(itsProduct.itsLanguage);
  if (itsLanguage.empty())
  {
    itsNotes.push_back("Unknown product language; using fi");
    itsLanguage = "fi";
  }

  for (void* item : Items(itsProduct.itsDatas))
  {
    auto* data = static_cast<NFmiNamedQueryData*>(item);
    auto name = static_cast<std::string>(data->GetName());
    if (std::find(itsDataDirs.begin(), itsDataDirs.end(), name) == itsDataDirs.end())
      itsDataDirs.push_back(name);
    if (itsGridDataDir.empty() && data->GetData() != nullptr && data->GetData()->IsGrid())
      itsGridDataDir = name;
  }
}

void NFmiDaliWriter::MakeBlocks()
{
  const auto& events = itsProduct.GetBlockEvents();
  auto objects = Items(itsProduct.itsObjects);
  auto params = Items(itsProduct.itsParams);
  auto sameSymbols = Items(itsProduct.itsSameSymbols);

  std::map<std::string, int> counters;

  for (std::size_t i = 0; i < events.size(); i++)
  {
    const auto& event = events[i];
    Block block;
    block.event = i;
    block.keyword = event.token;

    // Start of the keyword: the recorded position is right after it
    std::size_t end = (event.offset < 0 ? itsText.size() : static_cast<std::size_t>(event.offset));
    end = std::min(end, itsText.size());
    std::size_t start = end;
    if (!event.token.empty())
    {
      if (end >= event.token.size() &&
          itsText.compare(end - event.token.size(), event.token.size(), event.token) == 0)
        start = end - event.token.size();
      else
      {
        auto pos = itsText.rfind(event.token, end);
        if (pos != std::string::npos)
          start = pos;
      }
    }
    // The end event (#End or end of file) may repeat the last position
    if (!itsBlocks.empty() && start < itsBlocks.back().start)
      start = itsBlocks.back().start;
    block.start = start;
    block.line = LineOf(start);

    const bool last = (i + 1 == events.size());
    if (!last)
    {
      block.kind = ObjectKind(event.keyword);
      if (!block.kind.empty())
      {
        const auto& next = events[i + 1];
        int n = ++counters[block.kind];
        block.qid = block.kind + "_" + std::to_string(n);
        if (block.kind == "segment")
        {
          if (next.params > event.params)
            block.object = params[next.params - 1];
        }
        else if (block.kind == "fixedsymbollocations")
        {
          if (next.sameSymbols > event.sameSymbols)
            block.object = sameSymbols[next.sameSymbols - 1];
        }
        else if (block.kind == "map")
          block.object = &itsProduct.itsArea;
        else if (block.kind == "background")
          block.object = nullptr;
        else if (next.objects > event.objects)
        {
          // The object itself is added last, after copies made by NewFileMoving
          block.object = objects[next.objects - 1];
          for (std::size_t k = event.objects; k + 1 < next.objects; k++)
            block.extras.push_back(objects[k]);
        }
        if (block.object == nullptr && block.kind != "background")
          block.notes.push_back("The parser did not create the object (definition error?)");
      }
    }
    itsBlocks.push_back(block);
  }

  // End offsets and last lines
  for (std::size_t i = 0; i < itsBlocks.size(); i++)
  {
    itsBlocks[i].end = (i + 1 < itsBlocks.size() ? itsBlocks[i + 1].start : itsText.size());
    if (itsBlocks[i].end < itsBlocks[i].start)
      itsBlocks[i].end = itsBlocks[i].start;
    itsBlocks[i].lastLine =
        LineOf(itsBlocks[i].end > itsBlocks[i].start ? itsBlocks[i].end - 1 : itsBlocks[i].start);
    // Do not count trailing empty lines
    while (itsBlocks[i].lastLine > itsBlocks[i].line &&
           Cell(LineText(itsBlocks[i].lastLine)).empty())
      itsBlocks[i].lastLine--;
  }

  for (auto& block : itsBlocks)
    if (!block.kind.empty())
      Place(block);
}

// The conditions of the top level objects from the markers of the #if blocks (the parser sees
// them between the objects, DaliConditions.h)
void NFmiDaliWriter::MakeConditions()
{
  const DaliConditionMarker* marker = itsProduct.itsDaliConditions;
  for (const auto& tok : itsTokens)
    if (DaliConditionMarker::IsMarker(tok.token))
      ++itsMarkerTokens;
  if (marker == nullptr)
    return;
  const auto& blocks = marker->Blocks();

  std::vector<std::pair<int, bool>> open;  // block, in the else branch
  bool localHour = false;
  // page level Data declared inside blocks: directory -> conditions and their sources
  std::map<std::string, std::pair<std::vector<DaliCondition>, std::vector<std::string>>>
      conditionalData;
  std::set<std::string> unconditionalData;
  for (auto& block : itsBlocks)
  {
    char role = 0;
    int id = -1;
    if (block.kind.empty() && DaliConditionMarker::ParseMarker(block.keyword, role, id))
    {
      ++itsMarkerEvents;
      if (role == 'n')
        localHour = true;
      else if (id < 0 || static_cast<std::size_t>(id) >= blocks.size())
        itsNotes.push_back("Unknown condition marker " + block.keyword);
      else if (role == 'i')
        open.emplace_back(id, false);
      else
      {
        auto it = std::find_if(open.rbegin(),
                               open.rend(),
                               [id](const std::pair<int, bool>& o) { return o.first == id; });
        if (it == open.rend())
          itsNotes.push_back("Condition marker " + block.keyword + " without its begin");
        else if (role == 'e')
          it->second = true;
        else
          open.erase(std::next(it).base());
      }
      continue;
    }
    if (block.kind.empty())
    {
      const auto& events = itsProduct.GetBlockEvents();
      const bool data = (block.event < events.size() && events[block.event].keyword == dDataFile);
      std::string dir;
      if (data)
      {
        // Data = <dir>: the value after '='
        const auto eq = itsText.find('=', block.start);
        if (eq != std::string::npos && eq < block.end)
        {
          std::istringstream in(itsText.substr(eq + 1, block.end - eq - 1));
          in >> dir;
          dir = DaliJson::Latin1ToLower(dir);
          while (dir.size() > 1 && dir.back() == '/')
            dir.pop_back();
        }
      }
      if (open.empty())
      {
        if (!dir.empty())
          unconditionalData.insert(dir);
        continue;
      }
      if (!dir.empty())
      {
        // A segment using data declared only inside a block draws nothing in qdpress when the
        // block is not active: the segment gets the block's condition
        auto& entry = conditionalData[dir];
        for (const auto& o : open)
        {
          const auto& b = blocks[o.first];
          entry.first.push_back(o.second ? b.condition.Not() : b.condition);
          entry.second.push_back("Data " + DaliJson::Latin1ToUtf8(dir) + " declared under " +
                                 DaliJson::Latin1ToUtf8(b.directive) +
                                 (o.second ? " (else branch)" : ""));
        }
      }
      else
        itsNotes.push_back("The page level keyword `" + DaliJson::Latin1ToUtf8(block.keyword) +
                           "` (line " + std::to_string(block.line) +
                           ") is inside an #if block: the parser applies it for every branch "
                           "(the last one wins)");
      continue;
    }
    for (const auto& o : open)
    {
      const auto& b = blocks[o.first];
      block.conditions.push_back(o.second ? b.condition.Not() : b.condition);
      block.conditionSources.push_back(DaliJson::Latin1ToUtf8(b.directive) +
                                       (o.second ? " (else branch)" : ""));
    }
    if (block.kind == "segment" && block.object != nullptr)
    {
      auto* param = static_cast<const NFmiPressParam*>(block.object);
      std::string dir = DaliJson::Latin1ToLower(param->itsDataName.CharPtr());
      while (dir.size() > 1 && dir.back() == '/')
        dir.pop_back();
      auto it = conditionalData.find(dir);
      if (it != conditionalData.end() && unconditionalData.count(dir) == 0)
      {
        block.conditions.insert(
            block.conditions.end(), it->second.first.begin(), it->second.first.end());
        block.conditionSources.insert(
            block.conditionSources.end(), it->second.second.begin(), it->second.second.end());
      }
    }
    block.localHour = localHour;
    localHour = false;
  }
  if (itsMarkerEvents != itsMarkerTokens)
    itsNotes.push_back("Only " + std::to_string(itsMarkerEvents) + " of " +
                       std::to_string(itsMarkerTokens) +
                       " condition markers were seen between the top level objects: the "
                       "conditions of some objects may be wrong");
}

// The group origin of a top level object in page coordinates
void NFmiDaliWriter::Place(Block& theBlock) const
{
  double x = 0;
  double y = 0;
  bool ok = false;
  const auto& kind = theBlock.kind;

  if (theBlock.object == nullptr)
  {
  }
  else if (kind == "segment")
  {
    auto* param = static_cast<NFmiPressParam*>(const_cast<void*>(theBlock.object));
    bool dummy = false;
    if (param->itsStations.GetSize() == 1)
    {
      auto station = param->GetFirstStationPoint();
      dummy = (station.GetIdent() == 1 && station.Point().X() == 100. &&
               station.Point().Y() == 100. && station.GetName() == NFmiString("Helsinki"));
    }
    if (dummy)
      theBlock.notes.push_back(
          "No stations: qdpress uses a dummy station, the origin is the page origin");
    else
    {
      NFmiPoint p = param->GetFirstPoint();  // already in page points
      x = p.X();
      y = p.Y();
      ok = true;
    }
  }
  else if (kind == "subimage")
  {
    auto* image = static_cast<NFmiPressImage*>(const_cast<void*>(theBlock.object));
    NFmiRect rect = itsProduct.itsScale.ScaleRect(image->itsImageScale.GetEndScales());
    x = std::min(rect.Left(), rect.Right());
    y = std::max(rect.Top(), rect.Bottom());  // top left corner of the image
    ok = true;
  }
  else if (kind == "map" || kind == "fixedsymbollocations")
  {
    theBlock.notes.push_back("No drawn origin; the group is placed at the page origin");
  }
  else
  {
    // texts, time texts, name days, fixed symbols: NFmiPressScaling place, scaled by the
    // product scale at write time (NFmiPressProduct::WriteScalingObjects)
    auto* scaling = static_cast<NFmiPressScaling*>(const_cast<void*>(theBlock.object));
    NFmiPoint p =
        scaling->fScaleNotPlace ? scaling->itsPlace : itsProduct.itsScale.Scale(scaling->itsPlace);
    x = p.X();
    y = p.Y();
    ok = true;
  }

  if (ok && itsPage.IsValid())
  {
    theBlock.x = itsPage.X(x);
    theBlock.y = itsPage.Y(y);
  }
  else if (ok)
  {
    theBlock.x = x;
    theBlock.y = y;
  }
}

void NFmiDaliWriter::ScanKeywords()
{
  itsFindings.assign(itsBlocks.size() + 1, {});
  for (const auto& tok : itsTokens)
  {
    const std::size_t index = BlockOf(tok.offset);
    const bool page = (index >= itsBlocks.size() || itsBlocks[index].kind.empty());

    Finding finding;
    finding.line = tok.line;
    finding.spelling = tok.token;

    if (DaliConditionMarker::IsMarker(tok.token))
      continue;  // condition markers of the converter (#if blocks)
    const auto* values = itsAliases.Find(tok.token);
    if (values == nullptr)
    {
      // A keyword joined to its '=' (TextSize=9) is not recognised by qdpress, which ignores
      // it silently: report it. Other tokens at the start of a line are continuation values.
      const bool joined = (tok.token.front() != '#' && tok.token.find('=') != std::string::npos);
      if (tok.token.front() != '#' && !tok.beforeEqual && !joined)
        continue;
      if (tok.token.rfind("#!", 0) == 0)
        continue;  // #!PressProduct
      if (DaliIsEndMarker(tok.token))
        continue;  // #End, #MapEnd, #SegmenttiLoppu, ...
      finding.canonical = DaliJson::Latin1ToUtf8(tok.token);
      finding.status = "unknown";
    }
    else
    {
      finding.canonical =
          DaliAliasTable::Canonical(*values, page ? kProductClasses : std::set<std::string>{});
      // syntax only (comments, #End)
      bool syntax = true;
      for (const auto& v : *values)
        if (kSyntax.count(v.substr(v.find("::") + 2)) == 0)
          syntax = false;
      if (syntax)
        continue;

      finding.status = "unhandled";
      for (const auto& range : itsHandled)
      {
        if (tok.offset < range.start || tok.offset >= range.end)
          continue;
        for (const auto& v : *values)
          if (range.names->count(v.substr(v.find("::") + 2)) > 0)
            finding.status = "handled";
      }
      if (page)
      {
        for (const auto& v : *values)
        {
          if (kHandledPage.count(v) > 0)
            finding.status = "handled";
          else if (kIgnoredPage.count(v) > 0 && finding.status != "handled")
            finding.status = "ignored";
        }
      }
    }
    itsFindings[index].push_back(finding);
  }
}

Json::Value NFmiDaliWriter::MakeProduct() const
{
  Json::Value product(Json::objectValue);
  product["title"] = DaliJson::Latin1ToUtf8(itsProductName + " (converted from " + itsProductName +
                                            ".pre by qdpress -J)");
  product["language"] = itsLanguage;
  // The product producer gives the projection (crs "data"): the first gridded Data
  if (!itsGridDataDir.empty())
    product["producer"] = itsProducers.Producer(itsGridDataDir);
  else if (!itsDataDirs.empty())
    product["producer"] = itsProducers.Producer(itsDataDirs.front());

  Json::Value press(Json::objectValue);
  press["compat"] = "qdpress";
  press["tz"] = HostZone();
  press["decimal_separator"] = ",";
  press["zero_sign"] = true;
  // the customer settings: switches and $ variables (settings.json from season_status.txt)
  press["settings"] = "press/settings.json";
  if (itsPage.IsValid())
  {
    Json::Value page(Json::objectValue);
    page["width"] = DaliJson::Number(itsPage.Width());
    page["height"] = DaliJson::Number(itsPage.Height());
    page["unit"] = "pt";
    press["page"] = page;
  }
  // qdpress prints the English weekday of Ww with two letters; Www (three letters) is Dali's
  // own %a, so a product using both keeps the Dali names
  const auto& english = DaliEnglishWeekdays();
  if (english.twoLetters && !english.threeLetters)
  {
    Json::Value weekdays(Json::arrayValue);
    for (const char* day : {"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"})
      weekdays.append(day);
    press["names"]["en"]["weekdays_abbr"] = weekdays;
  }
  // screen previews (svg, png): the hairlines of the converted EPS artwork at least 0.75 px wide,
  // print (pdf) is unchanged
  press["preview"]["min_stroke_width"] = 0.75;
  product["press"] = press;

  Json::Value projection(Json::objectValue);
  if (!itsGridDataDir.empty())
    projection["crs"] = "data";
  else
  {
    // no gridded data: a fixed CRS whose metres are the page points (the layers do not use it)
    projection["crs"] = "EPSG:3067";
    projection["bboxcrs"] = "EPSG:3067";
    projection["x1"] = 0;
    projection["y1"] = 0;
    projection["x2"] = static_cast<Json::Int>(std::ceil(DaliJson::Round(itsPage.Width())));
    projection["y2"] = static_cast<Json::Int>(std::ceil(DaliJson::Round(itsPage.Height())));
  }
  if (itsPage.IsValid())
  {
    projection["xsize"] = static_cast<Json::Int>(std::ceil(DaliJson::Round(itsPage.Width())));
    projection["ysize"] = static_cast<Json::Int>(std::ceil(DaliJson::Round(itsPage.Height())));
  }
  product["projection"] = projection;

  if (!itsStyles.empty())
  {
    Json::Value styles(Json::objectValue);
    for (const auto& style : itsStyles)
      styles[style.first] = style.second;
    product["defs"]["styles"] = styles;
  }

  // Live partial views (and their clip paths and includes)
  if (!itsRefs.empty())
  {
    Json::Value refs(Json::objectValue);
    for (const auto& ref : itsRefs)
      refs[ref.first] = ref.second;
    product["refs"] = refs;
  }
  if (!itsDefsLayers.empty())
    product["defs"]["layers"] = itsDefsLayers;

  // The group of (a part of) a block
  auto makeGroup =
      [](const Block& theBlock, const std::string& theQid, const Json::Value& theLayers)
  {
    Json::Value layer(Json::objectValue);
    layer["layer_type"] = "group";
    layer["qid"] = theQid;
    layer["x"] = DaliJson::Number(theBlock.x);
    layer["y"] = DaliJson::Number(theBlock.y);
    auto conditions = DaliConditionJson(theBlock.conditions);
    for (const auto& dataCondition : theBlock.dataConditions)
      conditions.push_back(dataCondition);
    if (conditions.empty())
      layer["layers"] = theLayers;
    else
    {
      // one Dali condition per group: further ones on nested groups
      layer["condition"] = conditions.front();
      Json::Value inner = theLayers;
      for (std::size_t i = conditions.size() - 1; i > 0; i--)
      {
        Json::Value group(Json::objectValue);
        group["layer_type"] = "group";
        group["qid"] = theQid + "_condition_" + std::to_string(i);
        group["condition"] = conditions[i];
        group["layers"] = inner;
        inner = Json::Value(Json::arrayValue);
        inner.append(group);
      }
      layer["layers"] = inner;
    }
    return layer;
  };

  // The page is one view, split at the live partial views so that each keeps its place in the
  // drawing order: page, partial, page_2, ...
  Json::Value views(Json::arrayValue);
  Json::Value layers(Json::arrayValue);
  std::size_t pages = 0;
  auto flushPage = [&]()
  {
    if (layers.empty())
      return;
    Json::Value view(Json::objectValue);
    view["qid"] = (pages == 0 ? std::string("page") : "page_" + std::to_string(pages + 1));
    view["layers"] = layers;
    views.append(view);
    layers = Json::Value(Json::arrayValue);
    ++pages;
  };

  // qdpress writes the product level objects, the fixed symbols and the segments in the order of
  // NFmiPressProduct::WritePS, not in the order of the definition (stable within a phase)
  std::vector<const Block*> ordered;
  for (const auto& block : itsBlocks)
    if (!block.kind.empty())
      ordered.push_back(&block);
  auto phaseOf = [](const Block* theBlock)
  {
    bool writeLast = false;
    if (theBlock->object != nullptr)
    {
      if (theBlock->kind == "fixedsymbollocations")
      {
        auto* symbols = static_cast<NFmiPressSameSymbols*>(const_cast<void*>(theBlock->object));
        writeLast = symbols->GetPsSymbol()->IsToWriteLast();
      }
      else if (theBlock->kind != "segment" && theBlock->kind != "map")
      {
        auto* object = static_cast<NFmiPressScaling*>(const_cast<void*>(theBlock->object));
        writeLast = object->IsToWriteLast();
      }
    }
    return DaliDrawPhaseOf(theBlock->kind, writeLast);
  };
  std::stable_sort(ordered.begin(),
                   ordered.end(),
                   [&](const Block* a, const Block* b) { return phaseOf(a) < phaseOf(b); });

  for (const Block* blockPtr : ordered)
  {
    const Block& block = *blockPtr;
    if (block.views.empty())
    {
      layers.append(makeGroup(block, block.qid, block.layers));
      continue;
    }
    Json::ArrayIndex from = 0;
    std::size_t part = 0;
    auto chunk = [&](Json::ArrayIndex theEnd)
    {
      Json::Value part_layers(Json::arrayValue);
      for (Json::ArrayIndex i = from; i < theEnd; i++)
        part_layers.append(block.layers[i]);
      from = theEnd;
      if (part_layers.empty())
        return;
      layers.append(
          makeGroup(block,
                    part == 0 ? block.qid : block.qid + "_part_" + std::to_string(part + 1),
                    part_layers));
      ++part;
    };
    for (const auto& view : block.views)
    {
      chunk(view.first);
      flushPage();
      views.append(view.second);
    }
    chunk(block.layers.size());
  }
  flushPage();

  product["views"] = views;

  // Blocks and superblocks (weathermap, superblock), the files they need
  itsBlockResult = DaliBlocks::Result();
  Json::Value repeats;
  {
    std::error_code ec;
    const std::string file = DataFile("repeats.json", true);
    if (std::filesystem::exists(file, ec))
      repeats = DaliJson::ReadFile(file);
  }
  DaliBlocks::Convert(product, itsProductName, itsBlockResult, SymbolSets(), repeats);
  return product;
}

const Json::Value& NFmiDaliWriter::SymbolSets() const
{
  if (!itsSymbolSetsRead)
  {
    itsSymbolSetsRead = true;
    std::error_code ec;
    const std::string file = DataFile("symbolsets.json", true);
    if (std::filesystem::exists(file, ec))
      itsSymbolSets = DaliJson::ReadFile(file);
  }
  return itsSymbolSets;
}

std::string NFmiDaliWriter::ConditionsReport() const
{
  std::ostringstream out;
  out << "## Conditions (#if blocks)\n\n";
  const DaliConditionMarker* marker = itsProduct.itsDaliConditions;
  if (marker == nullptr || marker->Blocks().empty())
  {
    out << "None.\n\n";
    for (const auto& note : marker != nullptr ? marker->Notes() : std::vector<std::string>())
      out << "- " << note << "\n";
    return out.str();
  }
  out << "Every block of the definition (in definition order). `condition`: its objects have the "
         "condition; `hoisted`: an attribute level block, the enclosing objects were duplicated "
         "once per branch; `empty`: a declaration without contents, dropped; `idiom`: the winter "
         "time hour idiom, one object with a local hour; `pruned`: never holds inside its "
         "enclosing blocks (e.g. #ifSaturday inside #ifConditionDayMoWeFr), dropped; "
         "`resolved`: resolved as qdpress for the run day (see the notes). Copies: the "
         "occurrences in the final definition.\n\n";
  out << "| # | Directive | Condition | Else | Disposition | Copies |\n|---|---|---|---|---|---|\n";
  Json::StreamWriterBuilder builder;
  builder["indentation"] = "";
  for (std::size_t i = 0; i < marker->Blocks().size(); i++)
  {
    const auto& b = marker->Blocks()[i];
    out << "| " << i << " | `" << Cell(b.directive) << "` | `"
        << Json::writeString(builder, DaliConditionToJson(b.condition)) << "` | "
        << (b.hasElse ? "yes" : "no") << " | " << b.disposition << " | " << b.copies << " |\n";
  }
  out << "\n";
  for (const auto& note : marker->Notes())
    out << "- " << note << "\n";
  for (const auto& v : marker->VariableUses())
    out << "- `" << Cell(v.first) << "` substituted " << v.second
        << " time(s) by the value of season_status.txt; multisymbol cells whose rows match the "
           "include file keep it as a settings variable (see their notes)\n";
  for (const auto& note : itsSettingsNotes)
    out << "- settings.json: " << note << "\n";
  out << "\n";
  return out.str();
}

std::string NFmiDaliWriter::MakeReport() const
{
  std::ostringstream out;

  // Totals
  std::size_t objectBlocks = 0;
  std::size_t unknownObjects = 0;
  std::map<std::string, std::size_t> unhandledCounts;
  std::size_t unhandled = 0;
  for (std::size_t i = 0; i < itsFindings.size(); i++)
    for (const auto& f : itsFindings[i])
      if (f.status == "unhandled" || f.status == "unknown")
      {
        ++unhandled;
        ++unhandledCounts[f.canonical];
      }
  for (const auto& block : itsBlocks)
    if (!block.kind.empty())
    {
      ++objectBlocks;
      if (block.object == nullptr && block.kind != "background")
        ++unknownObjects;
    }
  std::size_t unmapped = 0;
  for (const auto& dir : itsDataDirs)
    if (itsProducers.Find(dir).empty())
      ++unmapped;

  out << "# " << itsProductName << ": qdpress -J conversion report\n\n";
  out << "- Definition: `" << DaliJson::Latin1ToUtf8(itsDefinitionFile) << "`\n";
  out << "- Preprocessed definition (line numbers below refer to it): `"
      << DaliJson::Latin1ToUtf8(itsProduct.GetPreprocessedFileName()) << "`\n";
  if (itsPage.IsValid())
    out << "- Page: " << DaliJson::FormatNumber(itsPage.Width()) << " x "
        << DaliJson::FormatNumber(itsPage.Height()) << " pt from " << itsPageSource << "\n";
  else
    out << "- Page: unknown\n";
  out << "- Language: " << itsLanguage << "\n";
  out << "- Top level objects: " << objectBlocks << " (each a `group` with its translate)\n";
  for (const auto& note : itsBlockResult.notes)
    out << "- Note: " << note << "\n";
  out << "- Weathermap blocks: " << itsBlockResult.weathermaps << ", superblock instances: "
      << itsBlockResult.superblocks << " of " << itsBlockResult.definitions
      << " definitions; layers in the product " << itsBlockResult.layersBefore << " -> "
      << itsBlockResult.layersAfter << " (+ " << itsBlockResult.definitionLayers
      << " in the definitions)\n";
  if (itsBlockResult.repeats > 0)
    out << "- Repeat layers: " << itsBlockResult.repeats << " (folding "
        << itsBlockResult.repeatLayers << " layers)\n";
  out << "- Converted layers: " << itsLayerCount
      << " (texts, time texts, images, tables, pointgrids, extremes, charts)\n";
  out << "- Objects the parser did not create: " << unknownObjects << "\n";
  out << "- Unsupported keyword occurrences: " << unhandled
      << " (distinct: " << unhandledCounts.size() << ")\n";
  out << "- Unmapped data directories: " << unmapped << "\n";
  for (const auto& note : itsNotes)
    out << "- Note: " << note << "\n";
  out << "\n";

  out << "## Data producers\n\n";
  if (itsDataDirs.empty())
    out << "No data.\n\n";
  else
  {
    out << "| Directory | Producer |\n|---|---|\n";
    for (const auto& dir : itsDataDirs)
    {
      auto producer = itsProducers.Find(dir);
      out << "| `" << Cell(dir) << "` | "
          << (producer.empty() ? "**unmapped** (`" + itsProducers.Producer(dir) + "`)"
                               : "`" + producer + "`")
          << " |\n";
    }
    out << "\n";
  }

  // Page level keywords
  out << "## Page level keywords\n\n";
  out << "| Line | Keyword | Canonical | Status | Source |\n|---|---|---|---|---|\n";
  for (std::size_t i = 0; i < itsFindings.size(); i++)
  {
    const bool page = (i >= itsBlocks.size() || itsBlocks[i].kind.empty());
    if (!page)
      continue;
    for (const auto& f : itsFindings[i])
      out << "| " << f.line << " | `" << Cell(f.spelling) << "` | " << f.canonical << " | "
          << f.status << " | `" << Cell(LineText(f.line)) << "` |\n";
  }
  out << "\n";

  // Blocks
  out << "## Top level objects\n\n";
  for (std::size_t i = 0; i < itsBlocks.size(); i++)
  {
    const auto& block = itsBlocks[i];
    if (block.kind.empty())
      continue;
    out << "### " << block.qid << ": `" << Cell(block.keyword) << "`, lines " << block.line << "-"
        << block.lastLine << ", " << DaliJson::Translate(block.x, block.y) << "\n\n";
    if (!block.conditions.empty())
    {
      std::string sources;
      for (const auto& src : block.conditionSources)
        sources += (sources.empty() ? "" : ", ") + std::string("`") + src + "`";
      std::string json;
      for (const auto& c : DaliConditionJson(block.conditions))
      {
        Json::StreamWriterBuilder builder;
        builder["indentation"] = "";
        json +=
            (json.empty() ? "" : " AND ") + std::string("`") + Json::writeString(builder, c) + "`";
      }
      out << "- Condition: " << json << " (from " << sources << ")\n";
    }
    if (block.localHour)
      out << "- `#ifWinterTime Hour = 22 #else Hour = 21`: 00 local time, converted as a local "
             "hour\n";
    for (const auto& note : block.notes)
      out << "- " << note << "\n";
    if (!block.extras.empty())
      out << "- Creates " << block.extras.size()
          << " further image(s) by NewFileMoving (converted as further image layers)\n";
    if (block.layers.size() > 0)
    {
      std::string kinds;
      for (const auto& layer : block.layers)
        kinds += (kinds.empty() ? "" : ", ") + std::string("`") + layer["qid"].asString() + "` (" +
                 layer.get("layer_type", "tag").asString() + ")";
      out << "- Layers: " << kinds << "\n";
    }
    if (block.kind == "background")
      out << "- `" << Cell(LineText(block.line)) << "`\n";

    // aggregate the block's findings
    struct Agg
    {
      std::size_t count = 0;
      std::vector<std::size_t> lines;
      std::set<std::string> spellings;
      std::string status;
    };
    std::map<std::string, Agg> agg;
    std::vector<std::string> order;
    for (const auto& f : itsFindings[i])
    {
      if (agg.count(f.canonical) == 0)
        order.push_back(f.canonical);
      auto& a = agg[f.canonical];
      a.count++;
      if (a.lines.size() < 5)
        a.lines.push_back(f.line);
      a.spellings.insert(DaliJson::Latin1ToUtf8(f.spelling));
      a.status = f.status;
    }
    if (order.empty())
    {
      out << "\n";
      continue;
    }
    out << "\n| Keyword | Canonical | Status | Count | Lines | First source line |\n"
           "|---|---|---|---|---|---|\n";
    for (const auto& name : order)
    {
      const auto& a = agg[name];
      std::string spellings;
      for (const auto& s : a.spellings)
        spellings += (spellings.empty() ? "" : ", ") + std::string("`") + s + "`";
      std::string lines;
      for (auto l : a.lines)
        lines += (lines.empty() ? "" : ", ") + std::to_string(l);
      if (a.count > a.lines.size())
        lines += ", ...";
      out << "| " << spellings << " | " << name << " | " << a.status << " | " << a.count << " | "
          << lines << " | `" << Cell(LineText(a.lines.front())) << "` |\n";
    }
    out << "\n";
  }

  out << ConditionsReport();

  // What the server must provide for the product
  std::set<std::string> producers;
  std::set<std::string> texts;
  std::set<std::string> views;
  const Json::Value product = MakeProduct();
  std::function<void(const Json::Value&)> walk = [&](const Json::Value& theValue)
  {
    if (theValue.isObject())
    {
      const auto& producer = theValue["producer"];
      if (producer.isString() && producer.asString().rfind("ref:", 0) != 0)
        producers.insert(producer.asString());
      if (theValue["layer_type"].asString() == "textblock" && theValue["source"].isString())
        texts.insert(theValue["source"].asString());
      // a live partial without a Dali view stays an image of the live file
      if (theValue["layer_type"].asString() == "image" && theValue["symbol"].isString() &&
          theValue["symbol"].asString().rfind("converted/partials/", 0) == 0)
        views.insert("symbols/" + theValue["symbol"].asString() + ".svg");
      for (const auto& name : theValue.getMemberNames())
        walk(theValue[name]);
    }
    else if (theValue.isArray())
      for (const auto& v : theValue)
        walk(v);
  };
  walk(product);
  for (const auto& ref : itsRefs)
  {
    views.insert("layers/" + ref.second.substr(5));  // "json:"
    // the producers of the view (partials.json)
    for (const auto& group : {"views", "stamped"})
      for (const auto& entry : itsPartials[group])
        if (entry["view"].asString() + ".json" == ref.second.substr(5))
          for (const auto& p : entry["producers"])
            producers.insert(p.asString());
  }
  out << "## Server requirements\n\n";
  out << "- Querydata producers (querydata engine): ";
  if (producers.empty())
    out << "none";
  for (auto it = producers.begin(); it != producers.end(); ++it)
    out << (it == producers.begin() ? "" : ", ") << "`" << *it << "`";
  out << "\n- Text sources (`press.texts` of the WMS plugin configuration; without them the "
         "server fails with \"Textblock layer: unknown source\"): ";
  if (texts.empty())
    out << "none";
  for (auto it = texts.begin(); it != texts.end(); ++it)
    out << (it == texts.begin() ? "" : ", ") << "`" << *it << "`";
  out << "\n- Customer files: `press/settings.json`";
  for (const auto& v : views)
    out << ", `" << v << "`";
  out << "\n\n";

  // Overall
  out << "## Unsupported keywords in this product\n\n";
  if (unhandledCounts.empty())
    out << "None.\n\n";
  else
  {
    std::vector<std::pair<std::string, std::size_t>> sorted(unhandledCounts.begin(),
                                                            unhandledCounts.end());
    std::stable_sort(sorted.begin(),
                     sorted.end(),
                     [](const auto& a, const auto& b) { return a.second > b.second; });
    out << "| Canonical keyword | Occurrences |\n|---|---|\n";
    for (const auto& kv : sorted)
      out << "| " << kv.first << " | " << kv.second << " |\n";
    out << "\n";
  }

  out << "## Parser messages\n\n";
  if (errors.empty())
    out << "None.\n\n";
  else
  {
    for (const auto& e : errors)
      out << "- " << Cell(e) << "\n";
    out << "\n";
  }

  // Machine readable summary for the batch script
  Json::Value summary(Json::objectValue);
  summary["product"] = DaliJson::Latin1ToUtf8(itsProductName);
  summary["objects"] = static_cast<Json::UInt64>(objectBlocks);
  summary["unknown_objects"] = static_cast<Json::UInt64>(unknownObjects);
  summary["unsupported"] = static_cast<Json::UInt64>(unhandled);
  summary["distinct"] = static_cast<Json::UInt64>(unhandledCounts.size());
  summary["unmapped"] = static_cast<Json::UInt64>(unmapped);
  summary["layers"] = static_cast<Json::UInt64>(itsLayerCount);
  if (itsBlockResult.repeats > 0)
  {
    summary["repeats"] = static_cast<Json::UInt64>(itsBlockResult.repeats);
    summary["repeat_layers"] = static_cast<Json::UInt64>(itsBlockResult.repeatLayers);
  }
  Json::Value keywords(Json::objectValue);
  for (const auto& kv : unhandledCounts)
    keywords[kv.first] = static_cast<Json::UInt64>(kv.second);
  summary["keywords"] = keywords;
  Json::Value producerList(Json::arrayValue);
  for (const auto& p : producers)
    producerList.append(p);
  summary["producers"] = producerList;
  Json::Value textList(Json::arrayValue);
  for (const auto& t : texts)
    textList.append(t);
  summary["texts"] = textList;
  Json::StreamWriterBuilder builder;
  builder["indentation"] = "";
  builder["emitUTF8"] = true;
  out << "<!-- dalipress-summary " << Json::writeString(builder, summary) << " -->\n";
  return out.str();
}

void NFmiDaliWriter::Write(const std::string& theOutDir, const std::string& theCustomersRoot)
{
  DaliEnglishWeekdays() = DaliEnglishWeekdayUse();
  itsProducers.Load(DataFile("producers.json", false));
  // Extra querydata prefixes of the host, e.g. the root of a local copy of the production data
  {
    std::stringstream prefixes(NFmiSettings::Optional<std::string>("press::converterprefixes", ""));
    std::string prefix;
    while (std::getline(prefixes, prefix, ','))
    {
      prefix.erase(0, prefix.find_first_not_of(" \t"));
      prefix.erase(prefix.find_last_not_of(" \t") + 1);
      if (!prefix.empty())
        itsProducers.AddPrefix(prefix);
    }
  }
  itsAliases.Load(DataFile("aliases.json", false));
  itsFonts.Load(DataFile("fonts.json", false));

  ReadPreprocessed();
  itsTokens = DaliScanKeywordTokens(itsText);
  // The product scale as NFmiPressProduct::WritePS sets it for the first map
  itsProduct.itsCurrentMap = 1;
  itsProduct.Scale();
  MakePage();
  MakeBlocks();
  MakeConditions();
  for (auto& block : itsBlocks)
  {
    if (block.kind.empty())
      continue;
    try
    {
      Convert(block);
    }
    catch (const std::exception& e)
    {
      // One object the converter cannot handle must not lose the product: its group stays
      // empty and the report says why
      block.layers = Json::Value(Json::arrayValue);
      block.notes.push_back(std::string("Conversion of the object failed, the group is empty: ") +
                            e.what());
    }
    catch (...)
    {
      block.layers = Json::Value(Json::arrayValue);
      block.notes.push_back("Conversion of the object failed, the group is empty");
    }
  }
  ScanKeywords();

  std::filesystem::create_directories(theOutDir);

  // The customer settings (written by every conversion, the same for all products)
  {
    const std::string inc = NFmiSettings::Optional<std::string>("press::incpath", "");
    std::ifstream in(inc + "/season_status.txt", std::ios::in | std::ios::binary);
    std::stringstream buffer;
    if (in)
      buffer << in.rdbuf();
    else
      itsSettingsNotes.push_back("no season_status.txt in " + DaliJson::Latin1ToUtf8(inc));
    const Json::Value settings = DaliSettings(buffer.str(), itsSettingsNotes);
    const std::string name = theOutDir + "/settings.json";
    const std::string tmp = name + "." + itsProductName + ".tmp";
    WriteWholeFile(tmp, DaliJson::ToString(settings));
    std::filesystem::rename(tmp, name);
  }

  if (DaliEnglishWeekdays().twoLetters && DaliEnglishWeekdays().threeLetters)
    itsNotes.push_back(
        "English Ww (two letters, Mo) and Www (three letters) in one product: Dali has one short "
        "weekday name list, both print three letters (no press.names override)");

  // With a customers root the product and its superblocks go to the customer directory
  const std::string customerDir =
      theCustomersRoot.empty() ? std::string() : theCustomersRoot + "/" + Customer();
  const std::string base = theOutDir + "/" + itsProductName;
  {
    const std::string product = Rewrite(DaliJson::ToString(MakeProduct()));
    if (customerDir.empty())
      WriteWholeFile(base + ".json", product);
    else
    {
      const std::string dir = customerDir + "/products/converted";
      std::filesystem::create_directories(dir);
      WriteWholeFile(dir + "/" + itsProductName + ".json", product);
    }
  }
  for (const auto& name : itsMissingPrivate)
    itsNotes.push_back("`" + name + "` is not in the private converter data directory (" +
                       (itsPrivateDataDir.empty() ? std::string("press::converterprivatepath not set")
                                                  : DaliJson::Latin1ToUtf8(itsPrivateDataDir)) +
                       "): generic defaults");
  if (!customerDir.empty())
    itsNotes.push_back("Written to the customer `" + Customer() + "` (" +
                       DaliJson::Latin1ToUtf8(customerDir) + ")");
  WriteWholeFile(base + ".report.md", MakeReport());
  std::string assets;
  if (!itsAssets.empty())
    assets = "# kind\tsymbol\tsource\tviewbox (llx lly urx ury)\n";
  for (const auto& line : itsAssets)
    assets += line + "\n";
  WriteWholeFile(base + ".assets.txt", assets);

  // The files of the blocks: symbol-set mappings, superblock definitions, areas, isoband files
  // (shared ones have the same contents from every product, written like the rules files)
  std::map<std::string, Json::Value> blockFiles = itsExtraFiles;
  for (const auto& file : itsBlockResult.files)
    blockFiles[file.first] = file.second;
  const std::string ownSuperblocks = "superblocks/converted/" + itsProductName + "/";
  for (const auto& file : blockFiles)
  {
    const bool own = (!customerDir.empty() && file.first.rfind(ownSuperblocks, 0) == 0);
    const std::string name = (own ? customerDir : theOutDir) + "/" + file.first;
    std::filesystem::create_directories(std::filesystem::path(name).parent_path());
    const std::string tmp = name + "." + itsProductName + ".tmp";
    WriteWholeFile(tmp, Rewrite(DaliJson::ToString(file.second)));
    std::filesystem::rename(tmp, name);
  }

  // Shared MultiMapping rules files (the same contents from every product using them; written
  // through a temporary file so that parallel conversions do not see partial files)
  for (const auto& file : itsMappingFiles)
  {
    const std::string name = theOutDir + "/mappings/" + file.first + ".json";
    std::filesystem::create_directories(std::filesystem::path(name).parent_path());
    const std::string tmp = name + "." + itsProductName + ".tmp";
    WriteWholeFile(tmp, Rewrite(DaliJson::ToString(file.second)));
    std::filesystem::rename(tmp, name);
  }
}

// ======================================================================

// ----------------------------------------------------------------------
/*!
 * The time zone of the qdpress host. qdpress counts the product days from the local date of the
 * host it runs on, and production hosts run in their local time (not necessarily Helsinki):
 * press::tz in the qdpress configuration, else the TZ environment variable, else the system zone
 * (/etc/localtime), else UTC.
 */
// ----------------------------------------------------------------------

std::string NFmiDaliWriter::HostZone() const
{
  std::string zone = NFmiSettings::Optional<std::string>("press::tz", "");
  if (zone.empty())
  {
    const char* tz = std::getenv("TZ");
    if (tz != nullptr && *tz != '\0')
      zone = (*tz == ':' ? tz + 1 : tz);
  }
  if (zone.empty())
  {
    std::error_code ec;
    const auto target = std::filesystem::read_symlink("/etc/localtime", ec).string();
    const auto pos = target.find("zoneinfo/");
    if (!ec && pos != std::string::npos)
      zone = target.substr(pos + 9);
  }
  return zone.empty() ? std::string("UTC") : zone;
}
