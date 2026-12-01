#include "DaliBlocks.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <sstream>

namespace DaliBlocks
{
namespace
{
// ----------------------------------------------------------------------
// helpers
// ----------------------------------------------------------------------

std::string Kind(const Json::Value& theLayer)
{
  if (!theLayer.isObject())
    return {};
  return theLayer.get("layer_type", "tag").asString();
}

bool IsGroup(const Json::Value& theLayer)
{
  return Kind(theLayer) == "group";
}

std::size_t CountLayers(const Json::Value& theLayers)
{
  std::size_t count = 0;
  if (!theLayers.isArray())
    return 0;
  for (const auto& layer : theLayers)
  {
    if (!layer.isObject())
      continue;
    ++count;
    if (layer.isMember("layers"))
      count += CountLayers(layer["layers"]);
  }
  return count;
}

bool OnlyKeys(const Json::Value& theJson, const std::set<std::string>& theKeys)
{
  if (!theJson.isObject())
    return false;
  for (const auto& name : theJson.getMemberNames())
    if (theKeys.find(name) == theKeys.end())
      return false;
  return true;
}

double Num(const Json::Value& theJson)
{
  return theJson.asDouble();
}

Json::Value Rounded(double theValue)
{
  const double r = std::round(theValue * 100.0) / 100.0;
  if (r == std::floor(r) && std::fabs(r) < 1e9)
    return Json::Value(static_cast<Json::Int64>(r));
  return Json::Value(r);
}

// ----------------------------------------------------------------------
// symbol tables -> symbol-set mappings
// ----------------------------------------------------------------------

// The cell `symbols` array as a set name when every entry is {value, symbol} with symbols of one
// directory. Writes (or checks) the mapping file.
Json::Value gSymbolSets;  // the canonical mappings of the conversion in progress

bool SymbolSet(Json::Value& theCell, Json::Value& theSymbols, DaliBlocks::Result& theResult)
{
  if (!theSymbols.isArray() || theSymbols.size() < 10 || !theCell.isMember("parameter"))
    return false;
  std::string dir;
  Json::Value values(Json::objectValue);
  for (const auto& e : theSymbols)
  {
    if (!OnlyKeys(e, {"value", "symbol"}) || !e.isMember("value") || !e["value"].isNumeric() ||
        !e["symbol"].isString())
      return false;
    const std::string symbol = e["symbol"].asString();
    const auto slash = symbol.rfind('/');
    if (slash == std::string::npos || slash == 0)
      return false;
    const std::string d = symbol.substr(0, slash);
    if (dir.empty())
      dir = d;
    else if (dir != d)
      return false;
    const double v = e["value"].asDouble();
    const std::string key = (v == std::floor(v)) ? std::to_string(static_cast<long long>(v))
                                                 : std::to_string(v);
    values[key] = symbol.substr(slash + 1);
  }
  Json::Value mapping(Json::objectValue);
  mapping["parameter"] = theCell["parameter"];
  mapping["values"] = values;
  const std::string file = "symbols/" + dir + "/mapping.json";
  // the same set converted by another product with another table: not shared
  // the table must equal the canonical one (the canonical scale is a default for the items)
  Json::Value canonical;
  if (gSymbolSets.isObject() && gSymbolSets.isMember(dir))
  {
    canonical = gSymbolSets[dir];
    canonical.removeMember("scale");
  }
  if (!canonical.isNull() && !(canonical == mapping))
  {
    theResult.notes.push_back("symbol set `" + dir +
                              "` has another table in other products (data/converter/"
                              "symbolsets.json): the symbols stay in the cells");
    return false;
  }
  // the default scale of the items without one: the canonical, else this cell's
  Json::Value written = mapping;
  if (!canonical.isNull() && gSymbolSets[dir].isMember("scale"))
    written["scale"] = gSymbolSets[dir]["scale"];
  else if (theCell.isMember("scale") && theCell["scale"].isNumeric())
    written["scale"] = theCell["scale"];
  const auto old = theResult.files.find(file);
  if (old != theResult.files.end())
  {
    Json::Value a = old->second;
    a.removeMember("scale");
    if (!(a == mapping))
      return false;
  }
  theResult.files[file] = written;
  theSymbols = Json::Value(dir);
  return true;
}

// ----------------------------------------------------------------------
// weathermap
// ----------------------------------------------------------------------

bool SamePointgrids(const std::vector<const Json::Value*>& theGrids)
{
  const auto& first = *theGrids[0];
  for (const auto* g : theGrids)
  {
    if (g->isMember("condition"))
      return false;
    if (!OnlyKeys(*g, {"qid", "layer_type", "producer", "at", "locations", "cells", "projection"}))
      return false;
    if (!(*g)["cells"].isArray() || !(*g)["locations"].isArray() || (*g)["locations"].empty())
      return false;
    if ((*g)["cells"] != first["cells"] || g->get("producer", "") != first.get("producer", "") ||
        g->get("projection", Json::Value()) != first.get("projection", Json::Value()) ||
        (*g)["locations"].size() != first["locations"].size())
      return false;
  }
  return true;
}

// The town of a location: only a hand-placed {x, y} place is converted
bool ConvertTown(const Json::Value& theLocation, Json::Value& theTown)
{
  if (!OnlyKeys(theLocation, {"name", "display", "longitude", "latitude", "place", "tz"}))
    return false;
  if (!theLocation.isMember("place") ||
      !OnlyKeys(theLocation["place"], {"x", "y", "dx", "dy"}) ||
      !theLocation["place"]["x"].isNumeric() || !theLocation["place"]["y"].isNumeric())
    return false;
  theTown = theLocation;
  return true;
}

// The weathermap of the pointgrids, null if they are not a map of one set of towns. The
// pointgrids differ only in the time and a constant offset of the places.
bool MakeWeatherMap(const std::vector<const Json::Value*>& theGrids,
                    const std::string& theQid,
                    DaliBlocks::Result& theResult,
                    Json::Value& theMap)
{
  if (theGrids.empty() || !SamePointgrids(theGrids))
    return false;
  const auto& first = *theGrids[0];

  Json::Value towns(Json::arrayValue);
  for (const auto& location : first["locations"])
  {
    Json::Value town;
    if (!ConvertTown(location, town))
      return false;
    towns.append(town);
  }

  Json::Value times(Json::arrayValue);
  for (std::size_t i = 0; i < theGrids.size(); i++)
  {
    const auto& g = *theGrids[i];
    double dx = 0;
    double dy = 0;
    for (Json::ArrayIndex k = 0; k < g["locations"].size(); k++)
    {
      Json::Value town;
      if (!ConvertTown(g["locations"][k], town))
        return false;
      // the same town: all keys but the place equal, the place offset constant
      Json::Value a = towns[k];
      Json::Value b = town;
      a.removeMember("place");
      b.removeMember("place");
      if (!(a == b))
        return false;
      const auto& pa = first["locations"][k]["place"];
      const auto& pb = g["locations"][k]["place"];
      if (!(pa.get("dx", 0) == pb.get("dx", 0) && pa.get("dy", 0) == pb.get("dy", 0)))
        return false;
      const double ox = Num(pb["x"]) - Num(pa["x"]);
      const double oy = Num(pb["y"]) - Num(pa["y"]);
      if (k == 0)
      {
        dx = ox;
        dy = oy;
      }
      else if (std::fabs(ox - dx) > 0.011 || std::fabs(oy - dy) > 0.011)
        return false;
    }
    Json::Value t(Json::objectValue);
    if (g.isMember("at"))
      t["at"] = g["at"];
    if (std::fabs(dx) > 0.005)
      t["dx"] = Rounded(dx);
    if (std::fabs(dy) > 0.005)
      t["dy"] = Rounded(dy);
    times.append(t);
  }

  theMap = Json::Value(Json::objectValue);
  theMap["qid"] = theQid;
  theMap["layer_type"] = "weathermap";
  if (first.isMember("producer"))
    theMap["producer"] = first["producer"];
  theMap["towns"] = towns;

  Json::Value items = first["cells"];
  for (auto& cell : items)
    if (cell.isObject() && cell.get("type", "number").asString() == "symbol" &&
        cell.isMember("symbols"))
    {
      Json::Value symbols = cell["symbols"];
      if (SymbolSet(cell, symbols, theResult))
        cell["symbols"] = symbols;
    }
  theMap["items"] = items;

  if (times.size() == 1 && !times[0].isMember("dx") && !times[0].isMember("dy"))
  {
    if (times[0].isMember("at"))
      theMap["at"] = times[0]["at"];
  }
  else
    theMap["times"] = times;

  if (first.isMember("projection"))
  {
    // the dummy projection of the page (the north of rotated symbols): an inline area
    Json::Value area = first["projection"];
    if (!area["xsize"].isNumeric() || !area["ysize"].isNumeric())
      return false;
    theMap["width"] = area["xsize"];
    theMap["height"] = area["ysize"];
    area.removeMember("xsize");
    area.removeMember("ysize");
    theMap["area"] = area;
  }
  return true;
}

// Replace the pointgrids of a group by a weathermap
void ConvertWeatherMaps(Json::Value& theLayers, DaliBlocks::Result& theResult)
{
  if (!theLayers.isArray())
    return;
  for (auto& layer : theLayers)
  {
    if (!layer.isObject() || !layer.isMember("layers"))
      continue;
    ConvertWeatherMaps(layer["layers"], theResult);
    if (!IsGroup(layer) || !layer["layers"].isArray())
      continue;

    auto& children = layer["layers"];
    std::vector<const Json::Value*> grids;
    std::vector<Json::ArrayIndex> index;
    for (Json::ArrayIndex i = 0; i < children.size(); i++)
      if (Kind(children[i]) == "pointgrid")
      {
        grids.push_back(&children[i]);
        index.push_back(i);
      }
    if (grids.empty())
      continue;
    // a layer between the pointgrids would change its drawing order: the pointgrids stay
    bool contiguous = true;
    for (std::size_t i = 1; i < index.size(); i++)
      contiguous = contiguous && index[i] == index[i - 1] + 1;
    if (!contiguous)
      continue;

    const std::string qid = layer.get("qid", "").asString();
    // a group of nothing but an optional artwork and the pointgrids is the map itself
    const bool plain = (children.size() == grids.size() ||
                        (children.size() == grids.size() + 1 && Kind(children[0]) == "image"));
    Json::Value map;
    if (plain)
    {
      if (!OnlyKeys(layer, {"qid", "layer_type", "x", "y", "condition", "attributes", "layers"}))
        continue;
      const bool image = (children.size() != grids.size());
      if (!MakeWeatherMap(grids, qid, theResult, map))
        continue;
      Json::Value x = layer.get("x", 0);
      Json::Value y = layer.get("y", 0);
      if (image)
      {
        const auto& img = children[0];
        if (!OnlyKeys(img, {"qid", "layer_type", "symbol", "x", "y", "width", "height"}) ||
            !img["symbol"].isString() || !img["width"].isNumeric() || !img["x"].isNumeric() ||
            !img["y"].isNumeric() || map.isMember("area"))
          continue;
        // the block origin is the corner of the artwork: the places move by the other way
        const double ox = Num(img["x"]);
        const double oy = Num(img["y"]);
        for (auto& town : map["towns"])
        {
          town["place"]["x"] = Rounded(Num(town["place"]["x"]) - ox);
          town["place"]["y"] = Rounded(Num(town["place"]["y"]) - oy);
        }
        x = Rounded(Num(x) + ox);
        y = Rounded(Num(y) + oy);
        map["width"] = img["width"];
        if (img.isMember("height"))
          map["height"] = img["height"];
        Json::Value background(Json::objectValue);
        background["symbol"] = img["symbol"];
        map["background"] = background;
      }
      map["x"] = x;
      map["y"] = y;
      for (const char* key : {"condition", "attributes"})
        if (layer.isMember(key))
          map[key] = layer[key];
      layer = map;
      ++theResult.weathermaps;
    }
    else
    {
      // the name of the map: a free one among the children
      std::string name = qid.empty() ? std::string() : qid + "_map";
      for (int n = 2; !name.empty(); n++)
      {
        bool used = false;
        for (const auto& child : children)
          used = used || child.get("qid", "").asString() == name;
        if (!used)
          break;
        name = qid + "_map" + std::to_string(n);
      }
      if (!MakeWeatherMap(grids, name, theResult, map))
        continue;
      Json::Value converted(Json::arrayValue);
      bool placed = false;
      for (Json::ArrayIndex i = 0; i < children.size(); i++)
      {
        if (std::find(index.begin(), index.end(), i) == index.end())
          converted.append(children[i]);
        else if (!placed)
        {
          converted.append(map);
          placed = true;
        }
      }
      children = converted;
      ++theResult.weathermaps;
    }
  }
}

// ----------------------------------------------------------------------
// superblocks
// ----------------------------------------------------------------------

std::string ParameterType(const std::vector<Json::Value>& theValues)
{
  bool allInt = true;
  bool allNumber = true;
  bool allString = true;
  bool allBool = true;
  bool allObject = true;
  bool allArray = true;
  for (const auto& v : theValues)
  {
    allInt = allInt && v.isIntegral();
    allNumber = allNumber && v.isNumeric();
    allString = allString && v.isString();
    allBool = allBool && v.isBool();
    allObject = allObject && v.isObject();
    allArray = allArray && v.isArray();
  }
  if (allInt)
    return "int";
  if (allNumber)
    return "number";
  if (allString)
    return "string";
  if (allBool)
    return "bool";
  if (allObject)
    return "object";
  if (allArray)
    return "array";
  return {};
}

bool AllEqual(const std::vector<const Json::Value*>& theValues)
{
  for (const auto* v : theValues)
    if (!(*v == *theValues[0]))
      return false;
  return true;
}

std::string SafeName(const std::string& theName)
{
  std::string name;
  for (const char c : theName)
    name += (std::isalnum(static_cast<unsigned char>(c)) || c == '_') ? c : '_';
  if (name.empty() || std::isdigit(static_cast<unsigned char>(name[0])))
    name = "p" + name;
  return name;
}

}  // namespace

bool Unify(const std::vector<const Json::Value*>& theValues,
           const std::string& theName,
           Json::Value& theTemplate,
           std::vector<std::pair<std::string, std::vector<Json::Value>>>& theParameters)
{
  if (AllEqual(theValues))
  {
    theTemplate = *theValues[0];
    // a text that the substitution would read: escape it ("$$"), or give up if it cannot be
    if (theTemplate.isString())
    {
      const std::string text = theTemplate.asString();
      if (!text.empty() && text[0] == '$')
        theTemplate = Json::Value("$" + text);
      else if (text.find("${") != std::string::npos)
        return false;
    }
    return true;
  }

  bool objects = true;
  bool arrays = true;
  for (const auto* v : theValues)
  {
    objects = objects && v->isObject();
    arrays = arrays && v->isArray();
  }

  if (objects)
  {
    const auto keys = theValues[0]->getMemberNames();
    bool same = true;
    for (const auto* v : theValues)
      same = same && v->getMemberNames() == keys;
    if (same)
    {
      theTemplate = Json::Value(Json::objectValue);
      for (const auto& key : keys)
      {
        std::vector<const Json::Value*> parts;
        for (const auto* v : theValues)
          parts.push_back(&(*v)[key]);
        if (key == "qid" && !AllEqual(parts))
          return false;  // the qids of the parts must be equal
        if (!Unify(parts, key, theTemplate[key], theParameters))
          return false;
      }
      return true;
    }
  }
  else if (arrays)
  {
    const auto size = theValues[0]->size();
    bool same = true;
    for (const auto* v : theValues)
      same = same && v->size() == size;
    if (same)
    {
      theTemplate = Json::Value(Json::arrayValue);
      for (Json::ArrayIndex i = 0; i < size; i++)
      {
        std::vector<const Json::Value*> parts;
        for (const auto* v : theValues)
          parts.push_back(&(*v)[i]);
        Json::Value item;
        if (!Unify(parts, theName, item, theParameters))
          return false;
        theTemplate.append(item);
      }
      return true;
    }
  }

  // a differing value: a parameter
  std::vector<Json::Value> values;
  for (const auto* v : theValues)
    values.push_back(*v);
  if (ParameterType(values).empty())
    return false;
  std::string name = SafeName(theName);
  std::set<std::string> used;
  for (const auto& p : theParameters)
    used.insert(p.first);
  if (used.count(name) != 0)
  {
    int n = 2;
    while (used.count(name + "_" + std::to_string(n)) != 0)
      ++n;
    name += "_" + std::to_string(n);
  }
  theParameters.emplace_back(name, values);
  theTemplate = Json::Value("$" + name);
  return true;
}

namespace
{
// Remove the prefix "<group qid>_" of the qids of the layers (recursively); false if a qid does
// not have it
bool StripQids(Json::Value& theLayers, const std::string& thePrefix)
{
  if (!theLayers.isArray())
    return true;
  for (auto& layer : theLayers)
  {
    if (!layer.isObject())
      continue;
    if (layer.isMember("qid"))
    {
      const std::string q = layer["qid"].asString();
      if (q.rfind(thePrefix, 0) != 0 || q.size() == thePrefix.size())
        return false;
      layer["qid"] = q.substr(thePrefix.size());
    }
    if (layer.isMember("layers") && !StripQids(layer["layers"], thePrefix))
      return false;
  }
  return true;
}

// A weathermap with contours inside: its contour times ('at') are resolved by the server only
// for the layers of the product JSON, not for those of a superblock definition
bool HasContours(const Json::Value& theLayers)
{
  if (!theLayers.isArray())
    return false;
  for (const auto& layer : theLayers)
  {
    if (!layer.isObject())
      continue;
    if (layer.isMember("contours") || HasContours(layer["layers"]))
      return true;
  }
  return false;
}

std::string Signature(const Json::Value& theGroup)
{
  std::string s = std::to_string(theGroup["layers"].size()) + ":";
  for (const auto& child : theGroup["layers"])
    s += Kind(child) + ",";
  return s;
}


// ----------------------------------------------------------------------
// Sun time sections: a title, the town columns (a segment each with a sunrise and a sunset
// timetext and the town name) and a rule become one instance of the sun_times superblock of the
// press customer (superblocks/sun_times.json, docs/press-layers.md 8.6). The geometry of the
// superblock: the title baseline 2.45, the name 12.1, the times 20.1 and 28.1 and the rule 21.4
// below the origin, the columns 1 right of the origin and a step apart.
// ----------------------------------------------------------------------

const double SunTol = 0.1;  // the converter rounds to 0.01, the superblock constants to 0.05

bool Near(double theA, double theB, double theTol = SunTol)
{
  return std::fabs(theA - theB) <= theTol;
}

std::string StyleOf(const Json::Value& theProduct, const Json::Value& theClass, const char* theKey)
{
  const auto& styles = theProduct["defs"]["styles"];
  const std::string name = "." + theClass.asString();
  if (!styles.isObject() || !styles.isMember(name))
    return {};
  return styles[name].get(theKey, "").asString();
}

// The black 1x1_dot (not 1x1_dot_grey, 1x1_dot_blue ...): the superblock draws a black rule
bool IsBlackDot(const std::string& theSymbol)
{
  const std::string dot = "1x1_dot";
  return theSymbol == dot || (theSymbol.size() > dot.size() &&
                              theSymbol.compare(theSymbol.size() - dot.size(), dot.size(), dot) == 0 &&
                              theSymbol[theSymbol.size() - dot.size() - 1] == '/');
}

// One town column: a group {sunrise timetext, sunset timetext, the table with the name}
struct SunColumn
{
  Json::ArrayIndex index = 0;
  double x = 0;
  double y = 0;
  std::string name;
  double lon = 0;
  double lat = 0;
  std::string qid;
};

// Why the group is not a plain town column, or an empty string and the column
std::string SunColumnOf(const Json::Value& theProduct, const Json::Value& theGroup, SunColumn& theColumn)
{
  const auto& layers = theGroup["layers"];
  if (!layers.isArray() || layers.size() != 3 || Kind(layers[0]) != "timetext" ||
      Kind(layers[1]) != "timetext" || Kind(layers[2]) != "table")
    return "not a sunrise, sunset and name table";
  const auto& rise = layers[0];
  const auto& set = layers[1];
  const auto& table = layers[2];
  if (rise.get("kind", "").asString() != "sunrise" || set.get("kind", "").asString() != "sunset")
    return "the times are not a sunrise and a sunset in this order";
  if (!table["locations"].isArray() || table["locations"].size() != 1 ||
      !table["cells"].isArray() || !table["cells"].empty() || !table.isMember("row_header"))
    return "the name table is not a lone station name";
  if (!OnlyKeys(theGroup, {"qid", "layer_type", "x", "y", "condition", "layers"}))
    return "the group has other keys";
  if (!OnlyKeys(rise, {"qid", "layer_type", "kind", "day", "format", "longitude", "latitude", "x", "y", "attributes"}) ||
      !OnlyKeys(set, {"qid", "layer_type", "kind", "day", "format", "longitude", "latitude", "x", "y", "attributes"}))
    return "the times have other keys";
  const auto& loc = table["locations"][0];
  if (!Near(Num(rise["longitude"]), Num(loc["longitude"]), 1e-6) ||
      !Near(Num(rise["latitude"]), Num(loc["latitude"]), 1e-6) ||
      !Near(Num(set["longitude"]), Num(loc["longitude"]), 1e-6) ||
      !Near(Num(set["latitude"]), Num(loc["latitude"]), 1e-6))
    return "the times are not those of the named station";
  if (!Near(Num(rise["x"]), 0) || !Near(Num(set["x"]), 0) || !Near(Num(rise["y"]), 20.1) ||
      !Near(Num(set["y"]), 28.1) || !Near(Num(table["row_header"].get("dx", 0)), 0) ||
      !Near(Num(table["row_header"].get("dy", 0)), 12.1))
    return "the columns differ in layout from the sun_times superblock";
  if (rise["day"] != set["day"] || rise["format"] != set["format"] || rise["attributes"] != set["attributes"])
    return "the sunrise and the sunset differ in day, format or style";
  // fonts: the superblock draws the name at weight 600 and the times at 300, one font and size
  const auto& cls = rise["attributes"]["class"];
  const auto& name = table["row_header"]["class"];
  const auto family = StyleOf(theProduct, cls, "font-family");
  const auto size = StyleOf(theProduct, cls, "font-size");
  if (family.empty() || size.empty() || StyleOf(theProduct, name, "font-family") != family ||
      StyleOf(theProduct, name, "font-size") != size ||
      StyleOf(theProduct, cls, "font-weight") != "300" ||
      StyleOf(theProduct, name, "font-weight") != "600" ||
      StyleOf(theProduct, cls, "text-anchor") != "start" ||
      StyleOf(theProduct, name, "text-anchor") != "start" ||
      !StyleOf(theProduct, cls, "fill").empty() || !StyleOf(theProduct, name, "fill").empty())
    return "the fonts of the name and the times differ from the superblock (one font and size, "
           "weights 600 and 300, black)";
  theColumn.x = Num(theGroup["x"]);
  theColumn.y = Num(theGroup["y"]);
  theColumn.name = loc["name"].asString();
  theColumn.lon = Num(loc["longitude"]);
  theColumn.lat = Num(loc["latitude"]);
  theColumn.qid = theGroup["qid"].asString();
  return {};
}

void ConvertSunTimes(Json::Value& theProduct, Json::Value& theLayers, DaliBlocks::Result& theResult)
{
  if (!theLayers.isArray())
    return;
  std::vector<bool> remove(theLayers.size(), false);
  std::map<Json::ArrayIndex, Json::Value> replace;
  int counter = 0;

  for (Json::ArrayIndex i = 0; i < theLayers.size();)
  {
    // a run of groups that are sunrise and sunset columns
    std::vector<SunColumn> columns;
    std::string why;
    Json::ArrayIndex j = i;
    for (; j < theLayers.size(); j++)
    {
      const auto& g = theLayers[j];
      const auto& ls = g["layers"];
      if (!IsGroup(g) || !ls.isArray() || ls.empty() || Kind(ls[0]) != "timetext" ||
          ls[0].get("kind", "") != "sunrise")
        break;
      SunColumn column;
      const auto reason = SunColumnOf(theProduct, g, column);
      if (!reason.empty())
      {
        if (why.empty())
          why = g["qid"].asString() + ": " + reason;
        columns.clear();
        j++;
        break;
      }
      column.index = j;
      columns.push_back(column);
    }
    if (j == i)
    {
      i++;
      continue;
    }
    const Json::ArrayIndex first = i;
    i = j;
    const std::string where = theLayers[first]["qid"].asString() + " ... " + theLayers[j - 1]["qid"].asString();
    if (columns.empty())
    {
      theResult.notes.push_back("Sun times " + where + " kept as segments (not the sun_times superblock): " + why);
      continue;
    }

    // equal columns: the same condition, row, and style; unequal spacing gives every town its
    // own column offset "x" (step = the first spacing)
    const auto& head = theLayers[first];
    std::string problem;
    double step = 0;
    bool unequal = false;
    for (std::size_t k = 0; k < columns.size() && problem.empty(); k++)
    {
      const auto& g = theLayers[columns[k].index];
      if (g.get("condition", Json::Value()) != head.get("condition", Json::Value()))
        problem = "the columns have different conditions";
      else if (g["layers"][0]["format"] != head["layers"][0]["format"] ||
               g["layers"][0]["day"] != head["layers"][0]["day"] ||
               g["layers"][0]["attributes"] != head["layers"][0]["attributes"] ||
               g["layers"][2]["row_header"]["class"] != head["layers"][2]["row_header"]["class"])
        problem = "the columns differ in format, day or style";
      else if (!Near(columns[k].y, columns[0].y))
        problem = "the columns are not on one row";
      else if (k == 1)
        step = columns[1].x - columns[0].x;
      else if (k > 1 && !Near(columns[k].x - columns[k - 1].x, step, 0.01))
        unequal = true;
      if (k > 0 && problem.empty() && columns[k].x - columns[k - 1].x <= 0)
        problem = "the columns are not in left to right order";
    }

    // the title right before the columns and the rule
    const double ox = columns[0].x - 1;
    const double oy = columns[0].y;
    Json::ArrayIndex titleIndex = 0;
    Json::ArrayIndex ruleIndex = 0;
    Json::Value title;
    if (problem.empty())
    {
      if (first == 0)
        problem = "no title before the columns";
      else
      {
        const auto& t = theLayers[first - 1];
        const bool ok = IsGroup(t) && t["layers"].isArray() && t["layers"].size() == 1 &&
                        Kind(t["layers"][0]) == "tag" && t["layers"][0]["tags"].isArray() &&
                        t["layers"][0]["tags"].size() == 1 &&
                        t["layers"][0]["tags"][0].get("tag", "") == "text" &&
                        t.get("condition", Json::Value()) == head.get("condition", Json::Value()) &&
                        OnlyKeys(t, {"qid", "layer_type", "x", "y", "condition", "layers"});
        if (!ok)
          problem = "no plain title text before the columns";
        else
        {
          const auto& a = t["layers"][0]["tags"][0]["attributes"];
          const double tx = Num(t.get("x", 0)) + std::stod(a.get("x", "0").asString());
          const double ty = Num(t.get("y", 0)) + std::stod(a.get("y", "0").asString());
          if (!OnlyKeys(a, {"x", "y", "font-family", "font-size"}) || !Near(tx, ox) || !Near(ty, oy + 2.45))
            problem = "the title is not at the superblock title position or has other styles";
          else
          {
            titleIndex = first - 1;
            title = t;
          }
        }
      }
    }
    Json::Value rule;
    double ruleWidth = 0;
    if (problem.empty())
    {
      // the rule: any plain dot image of the page at the superblock rule position
      bool found = false;
      for (Json::ArrayIndex r = 0; r < theLayers.size() && !found; r++)
      {
        const auto& g = theLayers[r];
        if (!IsGroup(g) || !g["layers"].isArray() || g["layers"].size() != 1)
          continue;
        const auto& img = g["layers"][0];
        if (Kind(img) != "image" || !img.isMember("height") || !Near(Num(img["height"]), 0.6) ||
            !img["symbol"].isString() || !IsBlackDot(img["symbol"].asString()))
          continue;
        if (Near(Num(g.get("x", 0)) + Num(img["x"]), ox) &&
            Near(Num(g.get("y", 0)) + Num(img["y"]), oy + 21.4))
        {
          ruleIndex = r;
          ruleWidth = Num(img["width"]);
          found = true;
        }
      }
      if (!found)
        problem = "no rule (1x1_dot image) at the superblock rule position";
    }
    if (!problem.empty())
    {
      theResult.notes.push_back("Sun times " + where + " kept as segments (not the sun_times superblock): " + problem);
      continue;
    }

    // the instance
    const auto& rise = head["layers"][0];
    const auto& cls = rise["attributes"]["class"];
    Json::Value settings(Json::objectValue);
    settings["title"] = title["layers"][0]["tags"][0]["cdata"];
    settings["day"] = rise["day"];
    settings["format"] = rise["format"];
    settings["font"] = StyleOf(theProduct, cls, "font-family");
    settings["title_size"] = title["layers"][0]["tags"][0]["attributes"]["font-size"];
    settings["size"] = StyleOf(theProduct, cls, "font-size");
    if (columns.size() > 1)
      settings["step"] = Rounded(step);
    settings["width"] = Rounded(ruleWidth);
    Json::Value towns(Json::arrayValue);
    for (const auto& c : columns)
    {
      Json::Value town(Json::objectValue);
      town["name"] = c.name;
      town["longitude"] = c.lon;
      town["latitude"] = c.lat;
      if (unequal)
        town["x"] = Rounded(c.x - columns[0].x);
      towns.append(town);
      if (c.lon < 19 || c.lon > 32 || c.lat < 59.5 || c.lat > 70.2)
        theResult.notes.push_back("Sun times " + where + ": " + c.name +
                                  " is outside Finland: its time is now in its own local time zone (tz location), qdpress showed Finnish time");
    }
    settings["towns"] = towns;
    Json::Value instance(Json::objectValue);
    instance["qid"] = "suntimes_" + std::to_string(++counter);
    instance["layer_type"] = "superblock";
    instance["definition"] = "sun_times";
    instance["x"] = Rounded(ox);
    instance["y"] = Rounded(oy);
    if (head.isMember("condition"))
      instance["condition"] = head["condition"];
    instance["settings"] = settings;

    replace[titleIndex] = instance;
    for (Json::ArrayIndex k = first; k < j; k++)
      remove[k] = true;
    remove[ruleIndex] = true;
    ++theResult.superblocks;
    ++theResult.sunTimes;
  }

  Json::Value out(Json::arrayValue);
  for (Json::ArrayIndex i = 0; i < theLayers.size(); i++)
  {
    const auto it = replace.find(i);
    if (it != replace.end())
      out.append(it->second);
    else if (!remove[i])
      out.append(theLayers[i]);
  }
  theLayers = out;
}

const std::size_t MaxParameters = 8;

void ConvertSuperBlocks(Json::Value& theLayers,
                        const std::string& theProductName,
                        DaliBlocks::Result& theResult)
{
  if (!theLayers.isArray())
    return;

  // classes of sibling groups of one structure
  std::map<std::string, std::vector<Json::ArrayIndex>> classes;
  for (Json::ArrayIndex i = 0; i < theLayers.size(); i++)
  {
    const auto& layer = theLayers[i];
    if (IsGroup(layer) && layer["layers"].isArray() && layer["layers"].size() >= 2 &&
        CountLayers(layer["layers"]) >= 4 && !HasContours(layer["layers"]) && !layer.get("qid", "").asString().empty() &&
        layer.isMember("x") && layer.isMember("y") &&
        OnlyKeys(layer, {"qid", "layer_type", "x", "y", "condition", "attributes", "layers"}))
      classes[Signature(layer)].push_back(i);
  }

  std::vector<Json::Value> result(theLayers.size());
  std::vector<bool> replaced(theLayers.size(), false);
  int counter = 0;

  for (const auto& [signature, members] : classes)
  {
    if (members.size() < 2)
      continue;

    std::vector<Json::Value> stripped;
    bool ok = true;
    for (const auto i : members)
    {
      Json::Value layers = theLayers[i]["layers"];
      ok = ok && StripQids(layers, theLayers[i]["qid"].asString() + "_");
      stripped.push_back(layers);
    }
    if (!ok)
      continue;

    std::vector<const Json::Value*> values;
    for (const auto& s : stripped)
      values.push_back(&s);
    Json::Value tmpl;
    std::vector<std::pair<std::string, std::vector<Json::Value>>> parameters;
    if (!Unify(values, "value", tmpl, parameters) || parameters.size() > MaxParameters)
      continue;
    if (parameters.empty())
      continue;  // identical groups: a plain copy, nothing to parameterise

    ++counter;
    const std::string name = "block" + std::to_string(counter);
    const std::string file = "superblocks/converted/" + theProductName + "/" + name + ".json";

    Json::Value definition(Json::objectValue);
    definition["title"] = "Converted " + theProductName + " " + name;
    std::string qids;
    for (const auto i : members)
      qids += (qids.empty() ? "" : ", ") + theLayers[i]["qid"].asString();
    definition["description"] =
        "The structure repeated by the groups " + qids + " of " + theProductName + ".";
    Json::Value params(Json::objectValue);
    for (std::size_t p = 0; p < parameters.size(); p++)
    {
      Json::Value spec(Json::objectValue);
      spec["type"] = ParameterType(parameters[p].second);
      spec["default"] = parameters[p].second[0];
      params[parameters[p].first] = spec;
    }
    definition["parameters"] = params;
    definition["layers"] = tmpl;
    theResult.files[file] = definition;
    ++theResult.definitions;
    theResult.definitionLayers += CountLayers(tmpl);

    for (std::size_t m = 0; m < members.size(); m++)
    {
      const auto& group = theLayers[members[m]];
      Json::Value instance(Json::objectValue);
      instance["qid"] = group["qid"];
      instance["layer_type"] = "superblock";
      instance["definition"] = "converted/" + theProductName + "/" + name;
      instance["x"] = group["x"];
      instance["y"] = group["y"];
      for (const char* key : {"condition", "attributes"})
        if (group.isMember(key))
          instance[key] = group[key];
      Json::Value settings(Json::objectValue);
      for (const auto& p : parameters)
        if (!(p.second[m] == p.second[0]))
          settings[p.first] = p.second[m];
      if (!settings.empty())
        instance["settings"] = settings;
      result[members[m]] = instance;
      replaced[members[m]] = true;
      ++theResult.superblocks;
    }
  }

  Json::Value out(Json::arrayValue);
  for (Json::ArrayIndex i = 0; i < theLayers.size(); i++)
    out.append(replaced[i] ? result[i] : theLayers[i]);
  theLayers = out;
}
}  // namespace

void Convert(Json::Value& theProduct,
             const std::string& theProductName,
             Result& theResult,
             const Json::Value& theSymbolSets,
             const Json::Value& theRepeats)
{
  gSymbolSets = theSymbolSets;
  if (!theProduct.isMember("views") || !theProduct["views"].isArray())
    return;
  for (auto& view : theProduct["views"])
    theResult.layersBefore += CountLayers(view["layers"]);

  for (auto& view : theProduct["views"])
    ConvertWeatherMaps(view["layers"], theResult);
  for (auto& view : theProduct["views"])
    ConvertSunTimes(theProduct, view["layers"], theResult);
  for (auto& view : theProduct["views"])
    ConvertSuperBlocks(view["layers"], theProductName, theResult);

  if (theRepeats.isObject() && theRepeats.get("enabled", false).asBool())
  {
    const auto& exclude = theRepeats["exclude"];
    if (exclude.isObject() && exclude.isMember(theProductName))
      theResult.notes.push_back("Repeated layers are not folded into repeat layers: " +
                                exclude[theProductName].asString());
    else
    {
      // repeats.json (private converter data) "folds": {"<product>": ["<qid of a first copy>", ...]}
      std::set<std::string> excluded;
      const auto& folds = theRepeats["folds"];
      if (folds.isObject() && folds[theProductName].isArray())
        for (const auto& q : folds[theProductName])
          excluded.insert(q.asString());
      ConvertRepeats(theProduct, theResult, excluded);
    }
  }

  for (auto& view : theProduct["views"])
    theResult.layersAfter += CountLayers(view["layers"]);
}

}  // namespace DaliBlocks
