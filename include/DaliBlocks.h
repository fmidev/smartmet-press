// ======================================================================
/*!
 * \file
 * \brief Blocks and superblocks of the qdpress -J converter
 *
 * A pass over the converted product (JSON to JSON) that turns the low level layers into the
 * blocks of the Dali press layers (docs/press-layers.md of smartmet-plugin-wms, 8.3 to 8.9):
 *
 *  - a group of a background artwork and one pointgrid per time over hand-placed stations becomes
 *    a `weathermap` block; the weather symbol tables become symbol-set mappings
 *  - a title, the sunrise and sunset columns of the towns of one section (equal spacing) and the
 *    rule become one instance of the `sun_times` superblock of the press customer
 *  - sibling groups of one structure (the same layers and values, apart from some leaf values)
 *    become instances of a `superblock` whose definition declares the differing values as
 *    parameters
 *  - runs of sibling layers that are copies over times and positions become `repeat` layers
 *
 * The files the blocks name (symbols/<set>/mapping.json, superblocks/<name>.json) are returned.
 */
// ======================================================================

#pragma once

#include <json/json.h>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace DaliBlocks
{
struct Result
{
  // customer relative path -> contents
  std::map<std::string, Json::Value> files;
  std::vector<std::string> notes;
  std::size_t weathermaps = 0;
  std::size_t sunTimes = 0;          // sun_times superblock instances (included in superblocks)
  std::size_t superblocks = 0;       // instances
  std::size_t definitions = 0;       // definition files
  std::size_t layersBefore = 0;      // layers of the product before the pass
  std::size_t layersAfter = 0;       // layers of the product after it (instances count as one)
  std::size_t definitionLayers = 0;  // layers in the definition files
  std::size_t repeats = 0;           // repeat layers made by ConvertRepeats
  std::size_t repeatLayers = 0;      // the layers they replace (top level of the copies)
  std::vector<std::string>
      scatteredFolds;  // the qids of the copies of each scattered fold, joined by ","
};

// Convert the views of the product in place. theProductName names the definition files
// (superblocks/converted/<product>/<n>).
// theSymbolSets: the canonical symbol-set mappings of all products (symbolsets.json (private converter data),
// set -> mapping). A table that differs from the canonical one of its set is not shared: it stays
// in the cells, with a note. A set that is not listed is shared.
//
// theRepeats: repeats.json (private converter data), {"enabled": true, "exclude": {"<product>": "<reason>"}}.
// Without it (or enabled false) nothing is folded; an excluded product gets a note.
void Convert(Json::Value& theProduct,
             const std::string& theProductName,
             Result& theResult,
             const Json::Value& theSymbolSets = Json::Value(),
             const Json::Value& theRepeats = Json::Value());

// Fold runs of sibling layers that are copies of each other (a time step, a page offset, at most
// three differing leaves) into `repeat` layers (docs/press-layers.md 8.9), in every layers array
// of the views. Clip paths of the defs that the folded copies no longer use are removed.
// Diagnostics: why the given sibling layers are not copies of the first one in any mode (moved,
// in place with time steps, plain); empty if they are
std::string WhyNotRepeat(const Json::Value& theProduct, const Json::Value& theLayers);

// theExcludedFolds: qids of layers that are not folded with scattered (not consecutive) copies,
// neither as the first copy nor as another (the render changes)
void ConvertRepeats(Json::Value& theProduct,
                    Result& theResult,
                    const std::set<std::string>& theExcludedFolds = {});

// ---- pieces, public for the unit test ----

// Anti-unification of the given values: the template where the equal parts are kept and the
// differing parts are "$name" placeholders; the parameters (name -> the values of the instances,
// in order) are added to theParameters. Returns false if the values cannot be unified (a
// differing qid, a differing part of mixed types).
bool Unify(const std::vector<const Json::Value*>& theValues,
           const std::string& theName,
           Json::Value& theTemplate,
           std::vector<std::pair<std::string, std::vector<Json::Value>>>& theParameters);

}  // namespace DaliBlocks
