// ======================================================================
/*!
 * \file
 * \brief NFmiDaliWriter: map placed segments, sun times, area operations
 *        and graph partials (qdpress -J)
 *
 * - Map placed segments (PlaceOnMap, StationNameOnMap, StationLonLat,
 *   matrices, stations placed one by one) become pointgrid layers: the
 *   data point is the station's lon/lat, the place qdpress's resolved page
 *   point; one pointgrid per time step (and own cell hour).
 * - #SunTime cells become timetext layers (sunrise/sunset) per station
 *   and time step.
 * - Area operation segments (AreaMaximum/AreaMinimum, #ExtremePlace)
 *   become extreme layers, one per drawn cell.
 * - matplotlib graph partials become chart layers
 *   (data/converter/charts.json).
 */
// ======================================================================

#include "NFmiDaliWriter.h"

#include "DaliJson.h"
#include "DaliText.h"
#include "NFmiExtremePlaceParamRect.h"
#include "NFmiLetterParamRect.h"
#include "NFmiNumberParamRect.h"
#include "NFmiPressParam.h"
#include "NFmiPressProduct.h"
#include "NFmiSunTimeParamRect.h"
#include "NFmiTimeParamRect.h"

#include <newbase/NFmiEnumConverter.h>
#include <newbase/NFmiLocationFinder.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace
{
std::string Str(const NFmiString& theString)
{
  return static_cast<std::string>(theString);
}

std::string ParamName(unsigned long theParam)
{
  static NFmiEnumConverter converter;
  std::string name = converter.ToString(theParam);
  if (name.empty())
    name = std::to_string(theParam);
  return name;
}

// qdpress NFmiStationPoint::LocalTime uses Finnish time inside this box
bool InFinland(double theLon, double theLat)
{
  return theLon >= 19 && theLon <= 32 && theLat >= 59.5 && theLat <= 70.2;
}

// A companion name: lower case letters, digits and '_' of the parameter name
std::string CompanionName(const std::string& theParameter)
{
  std::string name;
  for (char c : theParameter)
    if (std::isalnum(static_cast<unsigned char>(c)) != 0)
      name += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  if (name.empty() || std::isdigit(static_cast<unsigned char>(name.front())) != 0)
    name = "p" + name;
  if (name == "value" || name == "place" || name == "time")
    name += "_";
  return name;
}

}  // namespace

bool DaliMatplotlibFigure(const std::string& theFile, double theBox[4])
{
  std::ifstream in(theFile, std::ios::in | std::ios::binary);
  std::string line;
  bool prolog = true;
  double tx = 0;
  double ty = 0;
  bool translated = false;
  while (in && std::getline(in, line))
  {
    if (prolog)
    {
      prolog = (line.rfind("%%EndProlog", 0) != 0);
      continue;
    }
    std::istringstream str(line);
    double a = 0;
    double b = 0;
    std::string op;
    if (!(str >> a >> b >> op))
      continue;
    if (op == "translate" && !translated)
    {
      tx = a;
      ty = b;
      translated = true;
    }
    else if (translated && op == "0" && line.find("clipbox") != std::string::npos)
    {
      theBox[0] = tx;
      theBox[1] = ty;
      theBox[2] = tx + a;
      theBox[3] = ty + b;
      return true;
    }
  }
  return false;
}

Json::Value DaliMapBox(const std::string& theCrs,
                       const double theArea[4],
                       const double theWorld[4],
                       double thePageLeft,
                       double thePageTop,
                       double theGroupX,
                       double theGroupY,
                       double& theX,
                       double& theY)
{
  // Area XY -> group pixels: x = ax - group x + page left, y = page top - (bottom + top - ay) -
  // group y (NFmiPressParam: the area y is switched within the area)
  const double left = theArea[0];
  const double top = theArea[1];
  const double right = theArea[2];
  const double bottom = theArea[3];
  const double px1 = left - theGroupX + thePageLeft;
  const double px2 = right - theGroupX + thePageLeft;
  const double pyTop = thePageTop - bottom - theGroupY;  // area y = top
  const double pyBottom = thePageTop - top - theGroupY;  // area y = bottom
  const double w = std::fabs(px2 - px1);
  const double h = std::fabs(pyBottom - pyTop);
  if (!(w > 0 && h > 0))
    return Json::Value();
  theX = std::min(px1, px2);
  theY = std::min(pyTop, pyBottom);

  const auto xsize = static_cast<Json::Int>(std::ceil(DaliJson::Round(w)));
  const auto ysize = static_cast<Json::Int>(std::ceil(DaliJson::Round(h)));
  const double wx1 = std::min(theWorld[0], theWorld[2]);
  const double wx2 = std::max(theWorld[0], theWorld[2]);
  const double wy1 = std::min(theWorld[1], theWorld[3]);
  const double wy2 = std::max(theWorld[1], theWorld[3]);
  Json::Value projection(Json::objectValue);
  projection["crs"] = theCrs;
  projection["bboxcrs"] = theCrs;
  projection["x1"] = DaliJson::Number(DaliJson::Round(wx1, 2));
  projection["y1"] = DaliJson::Number(DaliJson::Round(wy2 - (wy2 - wy1) * ysize / h, 2));
  projection["x2"] = DaliJson::Number(DaliJson::Round(wx1 + (wx2 - wx1) * xsize / w, 2));
  projection["y2"] = DaliJson::Number(DaliJson::Round(wy2, 2));
  projection["xsize"] = xsize;
  projection["ysize"] = ysize;
  return projection;
}

Json::Value DaliPointPlace(double theX,
                           double theY,
                           double theStepDx,
                           double theStepDy,
                           double theGroupX,
                           double theGroupY,
                           bool theIsolineLabels)
{
  Json::Value place(Json::objectValue);
  if (!theIsolineLabels)
  {
    place["x"] = DaliJson::Number(theX + theStepDx - theGroupX);
    place["y"] = DaliJson::Number(theY + theStepDy - theGroupY);
    return place;
  }
  place["x"] = DaliJson::Number(theX - theGroupX);
  place["y"] = DaliJson::Number(theY - theGroupY);
  if (theStepDx != 0 || theStepDy != 0)
  {
    place["dx"] = DaliJson::Number(theStepDx);
    place["dy"] = DaliJson::Number(theStepDy);
  }
  return place;
}

Json::Value DaliCentresGroup(const std::string& theQid,
                             const std::string& theProducer,
                             const std::string& theParameter,
                             const Json::Value& theProjection,
                             const Json::Value& theAt,
                             const std::string& theMaxText,
                             const std::string& theMinText,
                             const std::string& theClass,
                             double theX,
                             double theY)
{
  Json::Value layer(Json::objectValue);
  layer["qid"] = theQid;
  layer["layer_type"] = "centres";
  layer["method"] = "persistence";
  layer["producer"] = theProducer;
  layer["parameter"] = theParameter;
  layer["projection"] = theProjection;
  layer["at"] = theAt;
  Json::Value high(Json::objectValue);
  high["text"] = theMaxText;
  Json::Value low(Json::objectValue);
  low["text"] = theMinText;
  if (!theClass.empty())
  {
    high["class"] = theClass;
    low["class"] = theClass;
  }
  layer["high"] = high;
  layer["low"] = low;

  Json::Value group(Json::objectValue);
  group["qid"] = theQid + "_group";
  group["layer_type"] = "group";
  group["x"] = DaliJson::Number(DaliJson::Round(theX));
  group["y"] = DaliJson::Number(DaliJson::Round(theY));
  group["layers"] = Json::Value(Json::arrayValue);
  group["layers"].append(layer);
  return group;
}

Json::Value DaliChartMargins(const Json::Value& theAxes, double theWidth, double theHeight)
{
  // matplotlib add_axes([left, bottom, width, height]) in figure fractions
  const double l = theAxes[0].asDouble();
  const double b = theAxes[1].asDouble();
  const double w = theAxes[2].asDouble();
  const double h = theAxes[3].asDouble();
  Json::Value margins(Json::objectValue);
  margins["left"] = DaliJson::Round(l * theWidth, 2);
  margins["right"] = DaliJson::Round((1 - l - w) * theWidth, 2);
  margins["top"] = DaliJson::Round((1 - b - h) * theHeight, 2);
  margins["bottom"] = DaliJson::Round(b * theHeight, 2);
  return margins;
}

// ----------------------------------------------------------------------
/*!
 * A #Time cell as a Dali time cell: NFmiTimeParamRect::WritePS shows the
 * time in the station's local time (NFmiStationPoint::LocalTime, "legacy"),
 * or Finnish time with FinnishTimezone
 */
// ----------------------------------------------------------------------

Json::Value NFmiDaliWriter::TimeCell(Block& theBlock,
                                     const TableCell& theCell,
                                     const SegmentStation& theStation,
                                     double theDx,
                                     double theDy)
{
  Json::Value json(Json::objectValue);
  json["type"] = "time";
  json["format"] = theCell.timeFormat;
  json["class"] = theCell.timeClass;
  json["tz"] = (theCell.finnishTimezone ? "Europe/Helsinki" : "legacy");
  json["dx"] = DaliJson::Number(theDx);
  json["dy"] = DaliJson::Number(theDy);
  if (!theCell.finnishTimezone)
  {
    long wmo = static_cast<long>(theStation.ident);
    if (wmo < 1000 && itsProduct.itsNameToLonLat != nullptr)
      wmo = itsProduct.itsNameToLonLat->FindWmo(NFmiString(theStation.defName));
    const std::string note =
        theCell.qid + " (time): qdpress takes the local time of " +
        DaliJson::Latin1ToUtf8(theStation.defName) + " from its WMO number " + std::to_string(wmo) +
        "; the time cell uses the qdpress Finland box / longitude rule " + "(approximation)";
    if (wmo > 1000 &&
        std::find(theBlock.notes.begin(), theBlock.notes.end(), note) == theBlock.notes.end())
      theBlock.notes.push_back(note);
  }
  return json;
}

// ----------------------------------------------------------------------
/*!
 * #FixedSymbol in #Parameters: an image layer at a station point
 */
// ----------------------------------------------------------------------

void NFmiDaliWriter::EmitImageCell(
    Block& theBlock, const TableCell& theCell, double theX, double theY, int& theCounter)
{
  if (theCell.symbol.empty())
    return;  // the symbol file does not exist, qdpress draws nothing
  const double gx = DaliJson::Round(theBlock.x);
  const double gy = DaliJson::Round(theBlock.y);
  Json::Value image(Json::objectValue);
  image["qid"] = theBlock.qid + "_image_" + std::to_string(++theCounter);
  image["layer_type"] = "image";
  image["symbol"] = theCell.symbol;
  image["x"] = DaliJson::Number(theX + theCell.x - gx);
  image["y"] = DaliJson::Number(theY + theCell.y - gy);
  image["width"] = DaliJson::Number(theCell.width);
  image["height"] = DaliJson::Number(theCell.height);
  theBlock.layers.append(image);
  ++itsLayerCount;
}

// ----------------------------------------------------------------------
/*!
 * #SunTime: a timetext layer (sunrise or sunset) of the station on the day
 * of the segment time (NFmiSunTimeParamRect::TimeToWrite), in Finnish time
 */
// ----------------------------------------------------------------------

void NFmiDaliWriter::EmitSunTime(Block& theBlock,
                                 const TableCell& theCell,
                                 const SegmentStation& theStation,
                                 const SegmentStep& theStep,
                                 int& theCounter)
{
  const double gx = DaliJson::Round(theBlock.x);
  const double gy = DaliJson::Round(theBlock.y);
  const auto& part = theCell.parts.front();
  NFmiMetTime t = theStep.time;
  t.ChangeByHours(theCell.relHour);
  int day = 0;
  int hour = 0;
  DayAndHour(t, day, hour);

  Json::Value layer(Json::objectValue);
  layer["qid"] = theBlock.qid + "_sun_" + std::to_string(++theCounter);
  layer["layer_type"] = "timetext";
  layer["kind"] = (theCell.sunrise ? "sunrise" : "sunset");
  layer["day"] = day;
  layer["format"] = theCell.timeFormat;
  layer["longitude"] = DaliJson::Round(theStation.lon, 5);
  layer["latitude"] = DaliJson::Round(theStation.lat, 5);
  layer["x"] = DaliJson::Number(theStation.X + theStep.dX + part.dx - gx);
  layer["y"] = DaliJson::Number(theStation.Y + theStep.dY + part.dy - gy);
  Json::Value attributes(Json::objectValue);
  attributes["class"] = theCell.timeClass;
  layer["attributes"] = attributes;
  theBlock.layers.append(layer);
  ++itsLayerCount;

  if (!theCell.finnishTimezone && !InFinland(theStation.lon, theStation.lat))
  {
    const std::string note = theCell.qid +
                             " (suntime): " + DaliJson::Latin1ToUtf8(theStation.defName) +
                             " is outside Finland: qdpress shows its local time, Dali Finnish time";
    if (std::find(theBlock.notes.begin(), theBlock.notes.end(), note) == theBlock.notes.end())
      theBlock.notes.push_back(note);
  }
}

// ----------------------------------------------------------------------
/*!
 * Map placed stations -> one pointgrid per time step and own cell hour: the
 * data point is the station's lon/lat (as qdpress reads it), the place the
 * page point qdpress draws at (relative to the segment group); the cells
 * keep their offsets from the station point. Station names (#StationName)
 * are name cells in the pointgrid of the first time step.
 */
// ----------------------------------------------------------------------

void NFmiDaliWriter::EmitPointgrids(Block& theBlock,
                                    NFmiPressParam* theParam,
                                    const std::vector<SegmentStation>& theStations,
                                    const std::vector<SegmentStep>& theSteps,
                                    const std::vector<TableCell>& theCells,
                                    const std::vector<bool>& theMade,
                                    const std::vector<NameText>& theNames,
                                    const std::set<int>& theRelHours,
                                    const std::string& theProducer)
{
  auto& param = *theParam;
  auto& group = param.itsSymbols;
  const double gx = DaliJson::Round(theBlock.x);
  const double gy = DaliJson::Round(theBlock.y);
  int count = 0;
  int imageCount = 0;
  int sunCount = 0;

  // qdpress VerticalLongitude of rotating symbols: rotations from true north on a polar
  // stereographic map with that central meridian (direction - longitude + VerticalLongitude,
  // NFmiRotatingParamRect::AdjustToMap)
  double verticalLongitude = kFloatMissing;
  for (std::size_t i = 0; i < theCells.size(); i++)
    if (theMade[i] && theCells[i].verticalLongitude != kFloatMissing)
    {
      if (verticalLongitude != kFloatMissing && verticalLongitude != theCells[i].verticalLongitude)
        theBlock.notes.push_back(theCells[i].qid +
                                 " (rotatingsymbol): another VerticalLongitude in the same segment "
                                 "is not supported, the first one is used");
      else
        verticalLongitude = theCells[i].verticalLongitude;
    }

  // DistanceCheck (NFmiPressParam::CheckAndSetDistance): only the first rect of the group (order 1)
  // makes the check, with its rounded value as the key. Dali: layer key thin, the key cell is that
  // rect's first part in the layer that has it.
  bool thinning = false;
  std::string thinNote;
  if (param.IsDistanceCheck())
  {
    const auto& dist = param.itsCheckDistance;
    if (!(dist.X() > 0 && dist.Y() > 0))
      thinNote = "DistanceCheck with a zero side never drops a point: not converted";
    else if (theCells.empty() || !theMade[0] ||
             (theCells[0].kind != "number" && theCells[0].kind != "text" &&
              theCells[0].kind != "symbol"))
      thinNote =
          "DistanceCheck: the first cell of the segment is not a number, letter or symbol: not "
          "converted";
    else
      thinning = true;
  }
  bool thinKeyMissing = false;

  // isoline_label (EquidistanceAndAdjusting) samples the data around the page point: the layer
  // needs the projection of the segment map (#Map), a view whose pixels are the page points of
  // the segment group (NFmiParamRect::JustifyConturPlace: GeoArea()->ToLatLon of the point
  // with its y switched in the area); the places of the later time steps are moved by the place
  // offset dx, dy (DaliPointPlace), so the data is sampled around the map point of the first step
  bool isolines = false;
  for (std::size_t i = 0; i < theCells.size(); i++)
    isolines = isolines || (theMade[i] && !theCells[i].isolineLabel.isNull());
  Json::Value mapProjection;
  if (isolines)
  {
    NFmiArea* area = param.GetGeoArea();
    if (area == nullptr || !itsPage.IsValid())
      theBlock.notes.push_back(
          "EquidistanceAndAdjusting without a map (#Map): qdpress draws nothing there, the "
          "isoline_label needs the map projection and is not converted");
    else
    {
      const auto w = static_cast<Json::Int>(std::ceil(DaliJson::Round(itsPage.Width())));
      const auto h = static_cast<Json::Int>(std::ceil(DaliJson::Round(itsPage.Height())));
      // The pixel (px, py) of the group is the Dali page point (px + gx, py + gy), the PostScript
      // point (x1 + X, y2 - Y), and the map point with the y switched
      auto world = [&](double theX, double theY)
      {
        const double xu = theX + gx - itsPage.X(0);
        const double yu = itsPage.Y(0) - (theY + gy);
        return area->XYToWorldXY(NFmiPoint(xu, area->Bottom() - (yu - area->Top())));
      };
      const NFmiPoint a = world(0, 0);
      const NFmiPoint b = world(w, h);
      Json::Value projection(Json::objectValue);
      projection["crs"] = area->ProjStr();
      projection["bboxcrs"] = area->ProjStr();
      projection["x1"] = DaliJson::Number(DaliJson::Round(std::min(a.X(), b.X()), 2));
      projection["y1"] = DaliJson::Number(DaliJson::Round(std::min(a.Y(), b.Y()), 2));
      projection["x2"] = DaliJson::Number(DaliJson::Round(std::max(a.X(), b.X()), 2));
      projection["y2"] = DaliJson::Number(DaliJson::Round(std::max(a.Y(), b.Y()), 2));
      projection["xsize"] = w;
      projection["ysize"] = h;
      mapProjection = projection;
      if (verticalLongitude != kFloatMissing)
        theBlock.notes.push_back(
            "isoline_label together with VerticalLongitude: the layer projection is the segment "
            "map, the north of rotating symbols follows it");
    }
  }

  for (const auto& step : theSteps)
  {
    // images and sun times are drawn once per station and step (no own hour)
    for (std::size_t i = 0; i < theCells.size(); i++)
    {
      if (!theMade[i])
        continue;
      const auto& cell = theCells[i];
      if (cell.kind != "image" && cell.kind != "suntime")
        continue;
      NFmiParamRect* rect = group.itsParamRects[i];
      if (!rect->ActiveTimeIndex(step.index))
        continue;
      for (const auto& st : theStations)
      {
        if (cell.stationActivity && !rect->ActiveStationIndex(static_cast<int>(st.index)))
          continue;
        if (cell.kind == "image")
          EmitImageCell(theBlock, cell, st.X + step.dX, st.Y + step.dY, imageCount);
        else
          EmitSunTime(theBlock, cell, st, step, sunCount);
      }
    }

    for (int relHour : theRelHours)
    {
      Json::Value cellsJson(Json::arrayValue);
      int thinKey = -1;
      for (std::size_t i = 0; i < theCells.size(); i++)
      {
        if (!theMade[i])
          continue;
        const auto& cell = theCells[i];
        if (cell.kind == "image" || cell.kind == "suntime" || cell.relHour != relHour)
          continue;
        NFmiParamRect* rect = group.itsParamRects[i];
        if (!rect->ActiveTimeIndex(step.index))
          continue;
        if (thinning && i == 0 && !cell.parts.empty())
          thinKey = static_cast<int>(cellsJson.size());
        Json::Value rows(Json::arrayValue);
        for (std::size_t l = 0; l < theStations.size(); l++)
          if (!cell.stationActivity ||
              rect->ActiveStationIndex(static_cast<int>(theStations[l].index)))
            rows.append(static_cast<Json::Int>(l));
        if (rows.empty())
          continue;

        if (cell.kind == "time")
        {
          const auto& part = cell.parts.front();
          Json::Value json =
              TimeCell(theBlock, cell, theStations[rows[0].asUInt()], part.dx, part.dy);
          if (rows.size() < theStations.size())
            json["active_rows"] = rows;
          cellsJson.append(json);
          continue;
        }
        for (const auto& part : cell.parts)
        {
          Json::Value json = part.json;
          if (json.isMember("rotate") && cell.verticalLongitude != kFloatMissing)
            json["rotate"]["north"] = "true";
          json["dx"] = DaliJson::Number(part.dx);
          json["dy"] = DaliJson::Number(part.dy);
          if (!cell.isolineLabel.isNull())
          {
            const auto type = json.get("type", "").asString();
            if (!mapProjection.isNull() &&
                (type == "number" || type == "text" || type == "symbol"))
              json["isoline_label"] = cell.isolineLabel;
          }
          if (rows.size() < theStations.size())
            json["active_rows"] = rows;
          cellsJson.append(json);
        }
      }

      // station names: in the first time step (NFmiPressParam::WritePS, itsCurrentStep == 1)
      if (step.index == 1 && relHour == 0)
        for (const auto& name : theNames)
        {
          Json::Value json(Json::objectValue);
          json["type"] = "name";
          json["class"] = name.cls;
          json["dx"] = DaliJson::Number(name.dx);
          json["dy"] = DaliJson::Number(name.dy);
          cellsJson.append(json);
        }

      if (cellsJson.empty())
        continue;

      Json::Value layer(Json::objectValue);
      layer["qid"] = theBlock.qid + "_pointgrid_" + std::to_string(++count);
      layer["layer_type"] = "pointgrid";
      layer["producer"] = theProducer;
      if (!mapProjection.isNull())
        layer["projection"] = mapProjection;
      else if (verticalLongitude != kFloatMissing && itsPage.IsValid())
      {
        // The places are page points; the projection only gives the north of the map
        const auto w = static_cast<Json::Int>(std::ceil(DaliJson::Round(itsPage.Width())));
        const auto h = static_cast<Json::Int>(std::ceil(DaliJson::Round(itsPage.Height())));
        const std::string crs =
            "+proj=stere +lat_0=90 +lat_ts=60 +lon_0=" + DaliJson::FormatNumber(verticalLongitude) +
            " +R=6371220 +units=m +no_defs";
        Json::Value projection(Json::objectValue);
        projection["crs"] = crs;
        projection["bboxcrs"] = crs;
        projection["x1"] = 0;
        projection["y1"] = 0;
        projection["x2"] = w;
        projection["y2"] = h;
        projection["xsize"] = w;
        projection["ysize"] = h;
        layer["projection"] = projection;
      }
      else if (param.itsDataIter != nullptr && !param.itsDataIter->IsGrid() && itsPage.IsValid())
      {
        // Point data has no area for an inherited crs "data"; the places are page points, so
        // any projection of the page size will do (as for products without gridded data)
        const auto w = static_cast<Json::Int>(std::ceil(DaliJson::Round(itsPage.Width())));
        const auto h = static_cast<Json::Int>(std::ceil(DaliJson::Round(itsPage.Height())));
        Json::Value projection(Json::objectValue);
        projection["crs"] = "EPSG:3067";
        projection["bboxcrs"] = "EPSG:3067";
        projection["x1"] = 0;
        projection["y1"] = 0;
        projection["x2"] = w;
        projection["y2"] = h;
        projection["xsize"] = w;
        projection["ysize"] = h;
        layer["projection"] = projection;
      }

      Json::Value locations(Json::arrayValue);
      for (const auto& st : theStations)
      {
        Json::Value loc(Json::objectValue);
        loc["name"] = st.name;
        loc["longitude"] = DaliJson::Round(st.lon, 5);
        loc["latitude"] = DaliJson::Round(st.lat, 5);
        loc["place"] =
            DaliPointPlace(st.X, st.Y, step.dX, step.dY, gx, gy, !mapProjection.isNull());
        locations.append(loc);
      }
      layer["locations"] = locations;

      NFmiMetTime t = step.time;
      // the winter time UTC hour of the #ifWinterTime Hour idiom as local time
      t.ChangeByHours(relHour + (theBlock.localHour ? 2 : 0));
      int day = 0;
      int hour = 0;
      DayAndHour(t, day, hour);
      Json::Value at(Json::objectValue);
      at["day"] = day;
      at["hour"] = hour;
      at["localtime"] = (param.fStationsAreLocalTime ? "legacy"
                         : theBlock.localHour        ? "product"
                                                     : "utc");
      layer["at"] = at;
      layer["cells"] = cellsJson;
      if (thinning)
      {
        if (thinKey >= 0)
        {
          Json::Value thin(Json::objectValue);
          thin["dx"] = DaliJson::Number(param.itsCheckDistance.X());
          thin["dy"] = DaliJson::Number(param.itsCheckDistance.Y());
          thin["by"] = "value";
          thin["cell"] = thinKey;
          // qdpress keeps one list of accepted points per segment over all its time steps
          thin["group"] = theBlock.qid;
          layer["thin"] = thin;
        }
        else
          thinKeyMissing = true;
      }
      theBlock.layers.append(layer);
      ++itsLayerCount;
    }
  }

  if (!thinNote.empty())
    theBlock.notes.push_back(thinNote);
  if (thinKeyMissing)
    theBlock.notes.push_back(
        "DistanceCheck: a layer without the first cell of the segment (other cell hour or time "
        "step) is not thinned");

  if (count > 1)
    theBlock.notes.push_back("Map placed stations: " + std::to_string(count) +
                             " pointgrid layers (one per time step and own cell hour)");
}

// ----------------------------------------------------------------------
/*!
 * Extremes = <max text> <min text> letters of a map segment (the grid points as stations,
 * NFmiPressParam::SetMaxMinPoints: highs and lows of the pressure field) -> one centres layer of
 * method "persistence" per time step and own cell hour. The layer projection is the segment
 * map (#Map) over its page rectangle, so centres outside the map are not drawn (qdpress crops
 * the grid points to the map, StationsFromDataCropping); the layer sits in a group translated to
 * the map corner plus the offset of the letter from the centre (the cell's place in the group
 * rectangle, which qdpress centres at the extremum). The letters, font, size and colour come from
 * the #Letter; qdpress's own rules (8 + 4 neighbours, the 1015 hPa separator, DistanceCheck
 * merging, parabolic sub-grid position) are replaced by the persistence analysis, so positions
 * and counts differ by design.
 */
// ----------------------------------------------------------------------

void NFmiDaliWriter::EmitCentres(Block& theBlock,
                                 NFmiPressParam* theParam,
                                 const std::vector<SegmentStep>& theSteps,
                                 const std::vector<TableCell>& theCells,
                                 const std::vector<std::size_t>& theRects,
                                 const std::string& theProducer)
{
  auto& param = *theParam;
  auto& group = param.itsSymbols;
  NFmiArea* area = param.GetGeoArea();
  if (area == nullptr || !itsPage.IsValid())
  {
    theBlock.notes.push_back(
        "Extremes without a map (#Map): qdpress has no grid points to search, not converted");
    return;
  }

  const double gx = DaliJson::Round(theBlock.x);
  const double gy = DaliJson::Round(theBlock.y);
  const double areaRect[4] = {area->Left(), area->Top(), area->Right(), area->Bottom()};
  const NFmiPoint tl = area->XYToWorldXY(area->TopLeft());
  const NFmiPoint br = area->XYToWorldXY(area->BottomRight());
  const double world[4] = {tl.X(), tl.Y(), br.X(), br.Y()};
  double x0 = 0;
  double y0 = 0;
  const Json::Value projection =
      DaliMapBox(area->ProjStr(), areaRect, world, itsPage.X(0), itsPage.Y(0), gx, gy, x0, y0);
  if (projection.isNull())
  {
    theBlock.notes.push_back("Extremes: the segment map has no area, not converted");
    return;
  }

  int count = 0;
  for (std::size_t i : theRects)
  {
    const auto& cell = theCells[i];
    auto* rect = group.itsParamRects[i];
    if (cell.parts.empty())
      continue;
    const auto& part = cell.parts.front();
    const std::string cls = part.json.get("class", "").asString();

    for (const auto& step : theSteps)
    {
      if (!rect->ActiveTimeIndex(step.index))
        continue;
      const std::string qid = theBlock.qid + "_centres_" + std::to_string(++count);
      NFmiMetTime t = step.time;
      t.ChangeByHours(cell.relHour + (theBlock.localHour ? 2 : 0));
      int day = 0;
      int hour = 0;
      DayAndHour(t, day, hour);
      Json::Value at(Json::objectValue);
      at["day"] = day;
      at["hour"] = hour;
      at["localtime"] = (theBlock.localHour ? "product" : "utc");
      const Json::Value wrapper = DaliCentresGroup(qid,
                                                   theProducer,
                                                   ParamName(rect->itsIdentPar),
                                                   projection,
                                                   at,
                                                   DaliJson::Latin1ToUtf8(Str(rect->itsMaxText)),
                                                   DaliJson::Latin1ToUtf8(Str(rect->itsMinText)),
                                                   cls,
                                                   x0 + part.dx,
                                                   y0 + part.dy);
      theBlock.layers.append(wrapper);
      ++itsLayerCount;
    }
  }
  if (count > 0)
    theBlock.notes.push_back(
        "Extremes: " + std::to_string(count) +
        " centres layers of method persistence (closed isobars, depth and tracking over all "
        "times of the data): positions and counts differ from qdpress by design");
}

// ----------------------------------------------------------------------
/*!
 * An area operation segment -> extreme layers. qdpress computes each
 * AreaMaximum/AreaMinimum cell over all stations of the point data
 * (NFmiParamRect::FloatValue, CalcLocationDataWithExtremePlace) and draws
 * it at its own place; #ExtremePlace prints the station of the last
 * extreme. Each drawn cell becomes one extreme layer at the cell's
 * position: the value cell "{value}", a cell of another parameter (the
 * record year) a companion read at the extreme's station, #ExtremePlace
 * "{place}", a #Letter with one text (the unit) that text.
 */
// ----------------------------------------------------------------------

void NFmiDaliWriter::ConvertExtremes(Block& theBlock,
                                     NFmiPressParam* theParam,
                                     const std::vector<SubRange>& theRectRanges,
                                     bool theRangesOk)
{
  auto& param = *theParam;
  auto& group = param.itsSymbols;
  const auto rects = static_cast<std::size_t>(group.GetSize());
  auto* data = param.itsDataIter;

  if (data == nullptr)
  {
    theBlock.notes.push_back("Area operation segment without data: not converted");
    return;
  }
  if (data->IsGrid())
  {
    theBlock.notes.push_back(
        "Area operation over gridded data (an area mask): not converted (a Dali extreme over "
        "grid data needs locations)");
    return;
  }

  // The place: the first station point (Station = "asdf" x y), whatever its name
  param.itsStations.Reset();
  if (!param.itsStations.Next())
  {
    theBlock.notes.push_back("Area operation segment without a station point: not converted");
    return;
  }
  const NFmiStationPoint sp(*static_cast<const NFmiStationPoint*>(param.itsStations.Location()));
  SegmentStation station;
  station.X = itsPage.X(sp.Point().X());
  station.Y = itsPage.Y(sp.Point().Y());
  station.defName = Str(sp.GetName());

  // The main parameter: the first area operation cell that is not the record year
  int mainIndex = -1;
  for (std::size_t i = 0; i < rects; i++)
  {
    auto* r = group.itsParamRects[i];
    if (r->itsAreaModifier == kNoneModifier ||
        dynamic_cast<NFmiExtremePlaceParamRect*>(r) != nullptr)
      continue;
    if (mainIndex < 0 || (ParamName(group.itsParamRects[mainIndex]->itsIdentPar) == "Year" &&
                          ParamName(r->itsIdentPar) != "Year"))
      mainIndex = static_cast<int>(i);
  }
  if (mainIndex < 0)
  {
    theBlock.notes.push_back(
        "Area operation segment without an AreaMaximum/AreaMinimum cell: not converted");
    return;
  }
  NFmiParamRect* main = group.itsParamRects[mainIndex];
  const std::string mainParameter = ParamName(main->itsIdentPar);
  if (main->itsAreaModifier != kMaximum && main->itsAreaModifier != kMinimum)
  {
    theBlock.notes.push_back(
        "Area operation other than AreaMaximum/AreaMinimum (sum, mean, union): not converted");
    return;
  }
  const std::string function = (main->itsAreaModifier == kMaximum ? "max" : "min");

  // The main cell: its time and aggregation are the extreme's
  TableCell mainCell;
  mainCell.qid = theBlock.qid + "_cell_" + std::to_string(mainIndex + 1);
  if (!MakeCell(theBlock, theParam, main, mainCell, true))
  {
    for (const auto& note : mainCell.notes)
      theBlock.notes.push_back(mainCell.qid + ": " + note);
    theBlock.notes.push_back("The extreme value cell cannot be converted: no extreme layers");
    return;
  }

  std::string producer = itsDataDirs.empty() ? "" : itsProducers.Producer(itsDataDirs.front());
  if (param.itsDataName.IsValue())
    producer = itsProducers.Producer(Str(param.itsDataName));

  const double gx = DaliJson::Round(theBlock.x);
  const double gy = DaliJson::Round(theBlock.y);
  int count = 0;
  bool placeNoteGiven = false;

  const int n = std::max<int>(1, static_cast<int>(param.itsNumberOfSteps));
  NFmiPoint movement(0, 0);
  NFmiMetTime time = param.itsFirstPlotTime;
  for (int s = 1; s <= n; s++)
  {
    const int ind = std::min<int>(s, kMaxNumOfTableElements - 1);
    const double dX = movement.X();
    const double dY = -movement.Y();

    NFmiMetTime t = time;
    t.ChangeByHours(mainCell.relHour);
    int day = 0;
    int hour = 0;
    DayAndHour(t, day, hour);
    Json::Value at(Json::objectValue);
    at["day"] = day;
    at["hour"] = hour;
    at["localtime"] = (param.fStationsAreLocalTime ? "legacy" : "utc");

    for (std::size_t i = 0; i < rects; i++)
    {
      NFmiParamRect* rect = group.itsParamRects[i];
      if (!rect->ActiveTimeIndex(s))
        continue;
      const std::size_t start = (theRangesOk ? theRectRanges[i].start : 0);
      const std::size_t end = (theRangesOk ? theRectRanges[i].end : 0);
      TableCell cell;
      cell.qid = theBlock.qid + "_cell_" + std::to_string(i + 1);
      auto* placeRect = dynamic_cast<NFmiExtremePlaceParamRect*>(rect);
      bool made = false;
      if (placeRect != nullptr)
      {
        TableCell::Part part;
        cell.kind = "place";
        cell.parts.push_back(part);
        made = true;
        cell.handled.insert({"dExtremePlace",
                             "dParamSize",
                             "dFont",
                             "dAlignment",
                             "dColor",
                             "dRGBColor",
                             "dPlaceMove",
                             "dRelPlace"});
      }
      else if (rect->itsAreaModifier != kNoneModifier &&
               (dynamic_cast<NFmiNumberParamRect*>(rect) != nullptr ||
                dynamic_cast<NFmiLetterParamRect*>(rect) != nullptr))
      {
        made = MakeCell(theBlock, theParam, rect, cell, true);
        if (made)
          cell.handled.insert({"dAreaMaximum", "dAreaMinimum"});
      }
      else
        cell.notes.push_back(
            "only #Number, #Letter and #ExtremePlace cells of an area operation "
            "segment are converted");
      if (made)
        PlaceCell(theBlock, theParam, rect, start, end, cell);
      if (s == 1)
        for (const auto& note : cell.notes)
          theBlock.notes.push_back(cell.qid + " (" + cell.kind + "): " + note);
      if (!made || cell.parts.empty())
        continue;

      const auto& part = cell.parts.front();
      Json::Value layer(Json::objectValue);
      layer["qid"] = theBlock.qid + "_extreme_" + std::to_string(++count);
      layer["layer_type"] = "extreme";
      layer["producer"] = producer;
      layer["parameter"] = mainParameter;
      layer["function"] = function;
      layer["at"] = at;
      if (mainCell.parts.front().json.isMember("aggregate"))
        layer["aggregate"] = mainCell.parts.front().json["aggregate"];
      layer["x"] = DaliJson::Number(station.X + dX + part.dx - gx);
      layer["y"] = DaliJson::Number(station.Y + dY + part.dy - gy);
      if (part.json.isMember("class"))
        layer["class"] = part.json["class"];

      const std::string parameter = ParamName(rect->itsIdentPar);
      if (cell.kind == "place")
      {
        // NFmiExtremePlaceParamRect::WritePS: the station name, "-" without a location
        auto* text = static_cast<NFmiTextParamRect*>(rect);
        const std::string front = DaliPostScriptText(Str(text->itsAddInFront));
        const std::string after = DaliPostScriptText(Str(text->itsAddAfter));
        layer["text"] = front + "{place}" + after;
        layer["missing"] = front + "-" + after;
        // NFmiExtremePlaceParamRect::WritePS: "-" without a location, MaxLength (CutOffString),
        // FillWithUnderScore, then Capitalize (NFmiTextParamRect::Construct)
        Json::Value place(Json::objectValue);
        place["none"] = "-";
        if (text->itsMaxLen > 0)
          place["max_length"] = static_cast<Json::Int>(text->itsMaxLen);
        if (text->fFillWithUnderscore)
        {
          if (text->itsMaxLen > 0)
            place["fill"] = "_";
          else
            theBlock.notes.push_back(cell.qid + " (place): FillWithUnderScore without MaxLength");
        }
        if (text->fFirstUpperCase)
          place["capitalize"] = true;
        layer["place"] = place;
        // the text without a value is the "-" of the place, padded as well
        if (place.isMember("fill"))
          layer["missing"] =
              front + "-" + std::string(text->itsMaxLen > 1 ? text->itsMaxLen - 1 : 0, '_') + after;
        if (text->fUpperCase || text->fLowerCase)
          theBlock.notes.push_back(cell.qid + " (place): UpperCase/LowerCase is not supported");
        // qdpress: the location set by the last area operation cell before this one
        for (std::size_t k = i; k-- > 0;)
        {
          auto* prev = group.itsParamRects[k];
          if (prev->itsAreaModifier == kNoneModifier ||
              dynamic_cast<NFmiExtremePlaceParamRect*>(prev) != nullptr)
            continue;
          if (ParamName(prev->itsIdentPar) != mainParameter)
            placeNoteGiven = true;
          break;
        }
        cell.handled.insert({"dAddTextInFront",
                             "dAddTextAfter",
                             "dPRMaxTextLength",
                             "dPRFirstUpperCase",
                             "dFillWithUnderscore"});
      }
      else if (cell.kind == "number")
      {
        const auto& json = part.json;
        if (parameter == mainParameter)
        {
          layer["text"] = "{value}";
          layer["format"] = json["format"];
          if (json.isMember("classes"))
            layer["classes"] = json["classes"];
        }
        else
        {
          // NFmiParamRect::FloatValue computes the extreme of this parameter too; the
          // records data has one station per day, so it is the value at the extreme's station
          const std::string name = (parameter == "Year" ? "year" : CompanionName(parameter));
          Json::Value companion(Json::objectValue);
          companion["parameter"] = parameter;
          companion["format"] = json["format"];
          layer["companions"][name] = companion;
          layer["text"] = "{" + name + "}";
          theBlock.notes.push_back(cell.qid + " (number): the area " + function + " of " +
                                   parameter + " is read at the station of the " + mainParameter +
                                   " extreme (a companion; equal for one value per time)");
        }
        layer["missing"] = json["missing"]["text"];
      }
      else if (cell.kind == "text")
      {
        // A #Letter: a constant text (the unit of all values) is converted
        const auto& json = part.json;
        std::set<std::string> texts;
        for (const auto& e : json["texts"])
          texts.insert(e["text"].asString());
        const std::string missing = json["missing"]["text"].asString();
        if (texts.size() != 1 || parameter != mainParameter)
        {
          theBlock.notes.push_back(
              cell.qid +
              " (text): a #Letter of an area operation mapping values to several texts (or of "
              "another parameter) is not converted");
          --count;
          continue;
        }
        std::string text;
        for (char c : *texts.begin())
          text += (c == '{' || c == '}') ? ' ' : c;
        layer["text"] = text;
        layer["missing"] = missing;
        if (json.isMember("classes"))
          layer["classes"] = json["classes"];
      }
      else
      {
        theBlock.notes.push_back(cell.qid + " (" + cell.kind +
                                 "): not converted in an area operation segment");
        --count;
        continue;
      }

      theBlock.layers.append(layer);
      ++itsLayerCount;
      if (s == 1 && theRangesOk)
        MarkHandled(start, end, HandledSet(cell.handled));
    }

    movement += param.itsSteps[ind];
    time.ChangeByHours(param.fIsPureRegTimeLoop ? param.itsHourStep : param.itsTimeSteps[ind]);
  }

  if (placeNoteGiven)
    theBlock.notes.push_back(
        "#ExtremePlace: qdpress prints the station of the last area operation before it (another "
        "parameter here); Dali the station of the " +
        mainParameter + " extreme (equal for one value per time)");
}

// ----------------------------------------------------------------------
/*!
 * data/converter/charts.json
 */
// ----------------------------------------------------------------------

const Json::Value& NFmiDaliWriter::Charts()
{
  if (!itsChartsRead)
  {
    itsChartsRead = true;
    const std::string file = DataFile("charts.json", false);
    std::error_code ec;
    if (std::filesystem::exists(file, ec))
      itsCharts = DaliJson::ReadFile(file);
    else
      itsNotes.push_back("`" + file + "` not found: graph partials are converted as images");
  }
  return itsCharts;
}

// ----------------------------------------------------------------------
/*!
 * A matplotlib graph partial (fractiles_*, month_precipitation_*,
 * year_precipitation_*) -> a chart layer in the image rectangle, the plot
 * area at the matplotlib axes fractions. False if the file is not a known
 * graph partial.
 */
// ----------------------------------------------------------------------

bool NFmiDaliWriter::AddChart(Block& theBlock,
                              const Group& theGroup,
                              const std::string& theFile,
                              const double theBox[4],
                              double theLeft,
                              double theTop,
                              double theWidth,
                              double theHeight)
{
  const auto& charts = Charts();
  if (!charts.isObject())
    return false;
  std::string name = std::filesystem::path(theFile).filename().string();
  const auto dot = name.rfind('.');
  if (dot != std::string::npos)
    name = name.substr(0, dot);
  const auto& partial = charts["partials"][name];
  if (!partial.isObject())
    return false;
  const auto& tmpl = charts["templates"][partial["template"].asString()];
  if (!tmpl.isObject())
    return false;

  // The matplotlib figure; the %%BoundingBox (theBox) is the figure rounded to whole points
  double figure[4] = {theBox[0], theBox[1], theBox[2], theBox[3]};
  DaliMatplotlibFigure(theFile, figure);
  const double sx = theWidth / (theBox[2] - theBox[0]);
  const double sy = theHeight / (theBox[3] - theBox[1]);
  const double left = theLeft + (figure[0] - theBox[0]) * sx;
  const double top = theTop + (figure[3] - theBox[3]) * sy;
  const double width = (figure[2] - figure[0]) * sx;
  const double height = (figure[3] - figure[1]) * sy;

  const std::string qid = theGroup.qid + "_chart";
  const auto& axes = tmpl["axes"];
  Json::Value layer(Json::objectValue);
  layer["qid"] = qid;
  layer["layer_type"] = "chart";
  layer["x"] = DaliJson::Number(itsPage.X(left) - theGroup.x);
  layer["y"] = DaliJson::Number(itsPage.Y(top) - theGroup.y);
  layer["width"] = DaliJson::Number(width);
  layer["height"] = DaliJson::Number(height);
  layer["margins"] = DaliChartMargins(axes, width, height);
  layer["location"] = partial["location"];
  if (partial["language"].asString() != itsLanguage && !partial["language"].asString().empty())
    layer["language"] = partial["language"];
  for (const auto* key : {"period", "x_axis", "y_axis", "grid", "frame", "title"})
    if (tmpl.isMember(key))
      layer[key] = tmpl[key];

  // The series of the observation station types read the station location.fmisid. Without it
  // the chart keeps the series of the other producers (a chart with an observation series and no
  // fmisid would not load at all)
  const bool has_fmisid = partial["location"].isMember("fmisid");
  Json::Value series(Json::arrayValue);
  for (const auto& s : tmpl["series"])
  {
    const auto producer = s["producer"].asString();
    if (!has_fmisid && (producer == "opendata_daily" || producer == "daily"))
      continue;
    series.append(s);
  }
  if (series.empty())
  {
    theBlock.notes.push_back(theGroup.qid + "_chart: partial " + name +
                             " has no fmisid and no other series: converted as an image");
    return false;
  }
  layer["series"] = series;

  for (const auto& selector : charts["styles"].getMemberNames())
    itsStyles[selector] = charts["styles"][selector];

  theBlock.layers.append(layer);
  ++itsLayerCount;

  theBlock.notes.push_back(qid + ": graph partial `" + name + "` converted as a chart (template " +
                           partial["template"].asString() + ")");
  for (const auto& note : tmpl["notes"])
    theBlock.notes.push_back(qid + ": " + note.asString());
  if (partial.isMember("note"))
    theBlock.notes.push_back(qid + ": " + partial["note"].asString());
  if (!has_fmisid)
    theBlock.notes.push_back(qid + ": partial " + name + " has no fmisid");
  return true;
}
