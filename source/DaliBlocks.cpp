#include "DaliBlocks.h"
#include <algorithm>
#include <cmath>
#include <set>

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
             const Json::Value& theSymbolSets)
{
  gSymbolSets = theSymbolSets;
  if (!theProduct.isMember("views") || !theProduct["views"].isArray())
    return;
  for (auto& view : theProduct["views"])
    theResult.layersBefore += CountLayers(view["layers"]);

  for (auto& view : theProduct["views"])
    ConvertWeatherMaps(view["layers"], theResult);
  for (auto& view : theProduct["views"])
    ConvertSuperBlocks(view["layers"], theProductName, theResult);

  for (auto& view : theProduct["views"])
    theResult.layersAfter += CountLayers(view["layers"]);
}

}  // namespace DaliBlocks
