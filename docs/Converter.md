# qdpress -J: `.pre` to Dali press product converter

`qdpress -J <outdir>` parses a product definition with qdpress's own parser and, instead of
writing PostScript, writes the equivalent Dali press product (the schema is `docs/press-layers.md`
in the WMS plugin, branch `dalipress`). It is a migration tool: the PostScript path is unchanged
(byte-identical EPS without `-J`).

```
qdpress -c press.conf -p <product> -J <outdir> [-C <customers root>] <cnfdir>/<product>/<product>.pre
```

With `-C <customers root>` (or `press::convertercustomerspath`) the product and its superblock
definitions are written straight into its Dali customer directory:
`<customers root>/<customer>/products/converted/<product>.json` and
`<customers root>/<customer>/superblocks/converted/<product>/<n>.json`, where `<customer>` comes
from `customers.json` of the private converter data (below; the product name if the product is not
listed). The other outputs stay in `<outdir>`. In the private configuration repository the
customers root is its `customers/` directory.

The parser loads all querydata of the product while it reads the definition, so the conversion
runs only where the product's data directories exist. A missing or empty data directory stops
the conversion with `Cannot convert <pre> (the converter needs the product's querydata): Error:
Directory <dir> is empty.` Other parser failures stop it with `Cannot convert <pre>: <reason>`.

`-J` still runs the preprocessor and the parser like a normal run (the parser twice, see
Conditions): it appends to the log
(`lehti.log` under `press::logpath`) and overwrites `<tmppath>/<product>/<product>.pss`. On a
host with production runs, point `press::outpath`, `press::logpath`, `press::tmppath` and
`press::symbolcachepath` of the `-c` configuration at scratch directories.

An object the converter fails on (an exception) keeps its empty group; the report says why, the
rest of the product is converted.

## Outputs

| File | Contents |
|---|---|
| `<outdir>/<product>.json` | The Dali product (UTF-8, keys sorted, deterministic for the same definition, data and day); with `-C` in the customer directory instead. |
| `<outdir>/<product>.report.md` | What was not converted, see below. |
| `<outdir>/<product>.assets.txt` | Asset manifest (EPS images, symbols, text files) for the asset batch, see below. |
| `<outdir>/settings.json` | The customer settings (switches and variables) from `season_status.txt`, see Conditions. It belongs to `press/settings.json` of the customer, or the shared `dali/resources/press/settings.json`. |
| `<outdir>/mappings/<table>.json` | Shared MultiMapping rules files of `multisymbol` cells (one per `.inc` and symbol set, the same contents from every product using them). They belong to `mappings/` of the customer, or to the shared `dali/resources/mappings/`. |

| `<outdir>/symbols/<set>/mapping.json` | Symbol-set mappings of the weather symbol tables of `weathermap` blocks (`<set>` is the directory of the symbols, for example `converted/symbols/FMI/Weather/Classic`). They belong to `symbols/<set>/` of the customer or of `dali/resources/`. |
| `<outdir>/superblocks/converted/<product>/<n>.json` | Superblock definitions of the repeated structures of the product. They belong to `superblocks/` of the customer (with `-C` they are written there). |
| `<outdir>/areas/<name>.json`, `layers/isobands/converted/<partial>.json`, `layers/isolines/converted/<partial>.json` | Area presets and contour definitions of the live partials drawn as `weathermap` contours (areas.json, contourmaps.json of the private converter data). They belong to the customer or to `dali/resources/`. |

`<product>` is the base name of the `.pre` file.

### Blocks and superblocks

The converter writes the blocks of docs/press-layers.md of smartmet-plugin-wms (8.3 to 8.8):

- Every qdpress object group is a `group` (`x`, `y` instead of `tag` `g` with a translate).
- A group of an optional background artwork and one `pointgrid` per time over hand-placed stations
  (the same stations and cells, the places moving by a constant offset per time) is a `weathermap`
  block with `towns`, `items`, `times` (`at` and `dx`/`dy`) and the artwork as `background`
  (the block origin is the artwork corner, the places move accordingly). In a group with other
  layers (time texts) the pointgrids are replaced by a `weathermap` child `<qid>_map`. The
  weather symbol tables (value to symbol, one directory) are written once as the mapping of the
  set (`symbols/<set>/mapping.json`) and the cell names the set. Pointgrids with their own
  conditions, other stations or cells stay pointgrids.
- A live partial listed in contourmaps.json (private converter data) (the simple contour families of
  `pal_skandinavia` and ECMWF) is a `weathermap` with one `contours` entry: area preset, the
  isobands/isolines as include files, `smoothing` (`shape2ps` where the old view had the box
  smoother, else the explicit smoother/filter). The block has the pixel size of the partial and the
  image transform (`attributes.transform`); the clip of the image is a `group` around it. No
  symbol map in the 56 products is aligned with a partial, so the converter does not merge them.
  The other partials (kriging, the maps with an inside map and legends) stay views.
- Sibling groups of one structure (same layers, values differing in at most 8 leaf values, at
  least 4 layers) are instances of a `superblock`; the differing values are its parameters
  (`day`, `x`, `towns`, ... by the key, typed `int`, `number`, `string`, `bool`, `object` or
  `array`) with the first group's values as defaults. One-offs stay groups.
- Repeated layers become `repeat` layers (press-layers.md 8.9), after the blocks above, in every
  layers array, also inside the copies of a repeat (nested repeats):
  - **Copies.** A copy is one layer or a block of up to 16 consecutive layers (the five town
    labels of one day), repeated at least twice. Consecutive siblings are folded first; then
    copies that are siblings but not consecutive (scattered: the logos and titles of a page),
    the repeat taking the place of the first copy. The layers inside each layer are folded before
    the layer's own array (bottom up), so groups of repeats become nested repeats (a row of
    columns).
  - **Matching.** Copy *i* must be exactly what the plugin makes of the first copy, in one of
    three forms, the one covering most layers with the fewest overrides winning:
    *moved*: every relative time inside it (`at`, timetext `day`/`hour`, `condition.data`, table
    `times`, weathermap `times` and contour `at`, chart `period`, the `times` of an inner repeat;
    the default times the plugin writes out) moved by one time step and every page position
    (`x`/`y`, a leading `translate()` or `matrix()` of `attributes.transform`, tag `x`/`y`,
    `cx`/`cy`, `x1`/`y1`, `x2`/`y2`, hand-placed pointgrid places, the image `clip`, the rectangle
    of a `clip-path` of the defs) moved by one offset, the copy placed by `grid` or
    `copies[i].x`/`y`. A moved copy must not contain content a translation cannot move (path data
    `d`/`points`, projected pointgrid places or ones with only `dx`/`dy`, isoline-label places,
    centres, weathermaps without `x`/`y` or a transform, other projected layers);
    *in place*: the times as above, nothing moved: every position that differs is a set;
    *plain*: no time step either, every differing value is a set.
    The other differences are `copies[i].set` overrides keyed by the qid of the inner layer, at
    most 8 keys over the copies; a value that differs in structure (other keys, another array
    size, another type) is set as a whole at its path in the first copy (not the layer itself,
    and not when it holds positions that move with a moved copy), and more than 8 differing
    values under one container (the places of 78 stations) are set as the container. A key that
    only some copies of a layer have is written out in the others with the value its absence
    means, where there is one: `condition` `{}` (always holds), superblock `settings` `{}`,
    timetext `day` 0 and `hour` 12, `language` the product language; the first copy gets it
    written when a set names it. The copies are compared in the names of the first copy (the qids
    of their layers by position, and the set keys of their inner repeats), so the `count`,
    `copies` and `times` of inner repeats can be set (position-only copies, no sets inside). Not
    a set, so not folded: a layer list or layers (`<qid>.layers`; layers that exist only in a set
    value could not be selected or edited: "copies differ in their layer list"), a key only some
    copies have without a value meaning its absence, a differing value in a layer without a qid
    or under a key with a dot, and an absolute time that differs.
  - **Output.** The times as `{days: [...], hour}` (one hour), `{from, every, count}` (equal
    steps) or a list, in the zone of the first time (`localtime: "utc"`, `hour_tz`, else the
    product zone); copies of one time are position-only (`count`). The offsets are a `grid` when
    they fit one (a row, a column or `columns` x rows), else `copies[i].x`/`y`. The first copy
    keeps its layers and qids; the repeat is named after the common prefix of the copies' qids
    (`segment_2_timetext_1_repeat`). The layers that the sets of a repeat name are not folded
    again inside it. The clip paths of the defs that moved copies no longer use are removed (one
    clip moves with its copy). Copies that differ in nothing are not a repeat.
  - **Configuration.** `repeats.json` of the private converter data: `{"enabled": true, "exclude":
    {"<product>": "<reason>"}, "folds": {"<product>": ["<qid>", ...]}}`; without the file
    nothing is folded. `exclude` keeps a whole product flat (its report says why). `folds` lists
    layers that are not folded with scattered copies: such a fold draws the copies at one place in
    the drawing order, over or under the layers between them, and the render check found that the
    render changes. The list was made by rendering each scattered fold alone.
  - The report lists `Repeat layers: N (folding M layers)`, the summary line `repeats` and
    `repeat_layers`.
  - **Verification.** Every product rendered before and after the folding on the bench and
    compared with `test/checks/svg_flat.py` of the WMS plugin: the drawn elements with their page
    positions, inherited attributes, clip geometry and referenced paths, the groups, translations,
    qids and ids normalised away; elements whose drawing order changed are accepted only when
    their page boxes do not overlap.

## What is converted

- **Page.** `BoundingBox`/`AlueRajaus` (or `GifRectangle`) gives `press.page` `{width, height,
  unit: "pt"}`; without it the `%%BoundingBox` of the `PageSize` start EPS file
  (`<incpath>/startEps*.ps`) is used. Page coordinates: `X = x - bx1`, `Y = by2 - y`.
  `projection` is `{crs: "data", xsize, ysize}` with the page size rounded up (see Product for products
  without gridded data).
- **`press` block.** `compat: "qdpress"`, `tz`: the qdpress host zone (`press::tz` in the qdpress configuration, else `TZ`, else the system zone; production hosts run in local time, not necessarily Helsinki), `decimal_separator: ","`,
  `zero_sign: true`, `page`, `preview: {min_stroke_width: 0.75}` (the svg and png previews draw
  the hairlines of the converted EPS artwork at least 0.75 px wide, e.g. the 0.37 px finland-mask
  outline; pdf output is unchanged, docs/press-layers.md 3.2).
- **Product.** `language` (from `Language`), `producer` (from the first gridded `Data`, else the
  first `Data`), `title`. Without gridded data the projection is a fixed `EPSG:3067` box of the
  page size instead of `crs: "data"` (point data has no area).
- **Top level objects.** Every top level `#Segment`, `#Text`, `#TimeText`, `#AnalysisTime`,
  `#ComputerTime`, `#NameDay`, `#ColumnText`, `#SubImage`, `#FixedSymbol`,
  `#FixedSymbolLocations`, `#Map` and `Background` becomes a group in the single view `page`:

  ```json
  {"layer_type": "tag", "tag": "g", "qid": "<kind>_<n>",
   "attributes": {"transform": "translate(x,y)"}, "layers": []}
  ```

  `<kind>` is the lower case object name (`segment`, `text`, `timetext`, `analysistime`,
  `computertime`, `nameday`, `columntext`, `subimage`, `fixedsymbol`, `fixedsymbollocations`,
  `map`, `background`), `<n>` counts from 1 per kind in definition order. The origin is the
  object's position in page coordinates: the first station point of a segment, the scaled
  `Place` of texts and fixed symbols (product scale `Scale`/`MapDefSize`/`PlottingView`
  applied as at write time, `NFmiPressProduct::Scale` for the first map), the top left corner
  of a `#SubImage` (`CurrentScalingPoints`). Segments without stations, `#Map`,
  `#FixedSymbolLocations` and `Background` are placed at the page origin. The page is the
  `BoundingBox` truncated to whole points, as qdpress writes it to the EPS (`-3.4 8.521 838.6
  603.52` is the page `-3 8 838 603`). The children of a group use coordinates relative to its
  `translate`.
- **Texts and time texts** (top level, and the `#Text`/`#TimeText`/`#FixedSymbol` on the segment
  level, which qdpress draws once per time step moved by the table step, `TimeTableActive` and
  `PrintOnce` respected; their qids are `<segment>_<kind>_<n>_<step>`):
  - The position is qdpress's: the scaled place, anchor x the place, baseline
    `Y + 0.353 * size` (the text box of height `size` is centred on the point, the baseline is
    `0.147 * size` above its bottom). `Alignment` Center/Right becomes `text-anchor`
    middle/end. Font, size (`font-size` in px = pt), CMYK/RGB colour (`fill`, naive CMYK to RGB),
    `CharSpace` (`letter-spacing`) and a 90 degree `Rotate` are attributes of the text.
  - A plain text becomes a `tag` layer with one `text` element in `tags`. The text is what
    qdpress shows: `AddInFront` + `Text` (with `UpperCase`/`LowerCase`) + `AddAfter` + sub
    texts, `_` as a space, PostScript escapes decoded with qdpress's Latin encoding (`\260` is
    `°`, `\202` an en dash).
  - A text containing a time (`#TimeText`, `#ComputerTime`, `#AnalysisTime`, `#SubTimeText`,
    `#SubComputerTime`) becomes a `timetext`: kind `valid` (`day` from the product day, which
    is the local date of the run in `Europe/Helsinki` as in Dali, `hour` UTC with
    `hour_tz: "UTC"`; a segment time text shows the segment time of its step), `now`,
    or `origintime`; a given time text without `Hour` (qdpress takes the hour of its run)
    gets `hour` 12 when the text shows only the date, so the conversion does not depend on the
    clock; a text showing the hour keeps the hour of the conversion clock (noted);
    `WriteAsUtc` gives `tz: "UTC"`; a `Language` other than the product's
    gives `language`. The literal parts are part of the `format`. The qdpress time code is
    translated by `DaliTranslateTimeCode` (`Wwww` → `%~A`, `Ww` → `%~a`, `D.M.` → `%-d.%-m.`,
    `H:mm` → `%-H:%M`, `Nnnn` → `%~B`, backslash literals, `UpperCase` → `%^A`), a format mask
    (no `Format`, e.g. the default `Ww HH`) by `DaliTranslateTimeMask`. Tokens Dali cannot
    reproduce are report notes: `Tttt` (relative day word, the weekday is used), three letter
    weekdays and Finnish months, the weekday number `I`, more than two different times in one
    text, a sub time text in another language. Two times in one text (`#SubTimeText` with its
    own `Day` or `Hour`: `16.11.-21.11.`) are one `timetext` with `second: {day, hour}` and the
    flag 2 on the tokens of the second time (`%2-d`); each piece needs only the fields its format
    prints (a `D.M.` piece needs a day, a `HH` piece an hour), so a date piece and an hour piece
    can share a time. The English `Ww` (two letters, `Mo`) gives the product
    `press.names.en.weekdays_abbr` override (a product that also uses `Www` keeps the Dali
    names).
  - A paragraph text (`ParagraphBorders`, margins) or a text from a file (`File`) becomes a
    `textblock`: `width` from the margins, `line_height` from `LineFeed` (default 1.2 x size),
    first baseline half a line below the top margin (`SetFirstText`); a `File` text becomes
    `source: <file name>` (and a `text` line in the asset manifest for `press.texts`; an `AddInFront` is the `prefix`), other
    texts are inline `text`. qdpress justifies paragraphs unless `NoJustification`: such a
    textblock gets `align: "justify"`. Indent, header fonts of text files, `AreaPath` shapes and
    continued paragraphs are report notes.
- **Images.** A `#SubImage` (and every image made by `NewFileMoving`) becomes an `image` layer:
  the EPS `%%BoundingBox` mapped like `WriteEPSConcat` (product scale, then
  `InitialScalingPoints` → `CurrentScalingPoints`, `PlaceMove`, `Scale`), per-axis `width` and
  `height`, `Rotate` as `rotate` (sign flipped, the corner rotated about the rotating point),
  `Clip`/`PlottingAndClipping` as `clip: {x, y, width, height}` (the image clip of the WMS
  plugin). A `#FixedSymbol` maps the symbol's `%%BoundingBox` (`.ai`) through its definition box
  (`symbolikoko.txt` or `Scale`) onto the scaled place +- size/2 (`WritePSConcat`); a
  `#FixedSymbolLocations` is one such image per `Place` (through `PlaceDefArea` →
  `PlacePlotArea`; qdpress draws `SubViews` copies at the same point, one is drawn). A
  `Background` is its EPS through the product scale. Symbols are named
  `converted/<product>/<file>` (EPS in the product's cnf directory), `converted/<path>` (EPS
  elsewhere in the press tree, e.g. `converted/inc/<paper>/finland-mask`: the same file
  name exists in several include directories), `converted/partials/<file>` (EPS generated by the
  partial scripts in the data tree), `converted/images/<symbol set>/<name>` (fixed symbols:
  an image needs a viewBox); the symbols of table and pointgrid cells are
  `converted/symbols/<symbol set>/<name>` (no viewBox, Illustrator coordinates).
- **Segments → `table` layers** (`source/NFmiDaliWriterTables.cpp`). The cells of a `#Segment`
  with a station table (`Station`/`StationNewNaming` with `StationTable`, or own places) and a
  `#Parameters` group become `table` layers in the segment group, with the geometry qdpress
  draws (`NFmiSymbolGroup::WritePS`, `NFmiTextParamRect::WriteCode`, `NFmiWritePSConcat`):
  - **Stations** are walked like `NFmiPressParam::WritePS`: lon/lat from the definition, the
    point data (by name or ident) or `Name2LongLat.txt` (grid data); a station qdpress does not
    draw (not in the data, `Tyhjä`/`None` placeholders, backup stations) is left out and listed.
    The location `name` is the name qdpress prints (point data name, `StationNewNaming`).
  - **Times**: the segment time steps (`TimeSeries`/`TimeTableRelative`/`TimeTable`) as
    `times.days` (day offsets from the product day, `DayAndHour`) and `hour`, or `hours` (one
    per column) when the steps are sub-daily; `localtime` is `legacy` with
    `UseStationsLocalTime`, else `utc`.
  - **Geometry**: one table per segment. The stations are the rows (or columns, `transpose`,
    when the time step moves down) one line after another; the spacing is that of the longest
    line, and a station off its regular position (station blocks, gaps) gets `locations[].dx/dy`.
    The times are the other axis (equally spaced in page points). The table starts at the first
    drawn station and time; `row_height`/`column_width` are the steps in points. Only a
    diagonal or irregular time step or cells with an own `Hour` still split a segment into
    several tables (reported with the reason). Segments with stations placed one by one
    (fewer than 1.5 stations per row/column) and map placed stations are `pointgrid` layers,
    area operations `extreme` layers (both below), level tables are reported.
  - **Cells**: `dx`/`dy` from the station point to the text anchor (`x` the centre, or the edge
    of an old style rectangle; baseline `0.147 * size` above the rectangle bottom) or to the
    symbol origin (`translate` of `NFmiWritePSConcat`, the Illustrator origin; the rotation
    centre for rotating symbols); `scale` the definition box (40 pt) to cell rectangle factor.
    `StationTableActive` (`#Number`, `#Time`) and `TimeTableActive` become `active_rows`/
    `active_columns` (rows/columns as drawn). Font, size, alignment and colour are CSS classes
    `c<n>` in `defs.styles`; colour mappings value classes `v<n>` (sorted after `c<n>`, so their
    fill wins).
    - `#Number`/`#WindSpeed` → `number`: `format` from the printf format (`DaliTranslatePrintf`:
      precision, `%+` → `plus: "always"`, `%(+)` → `"below_ten"`, `.(1)` → `whole_from: 0.95`,
      literal text → prefix/suffix), `AddInFront`/`AddAfter`, `Parentheses`, `DotToComma` →
      `decimal_separator` (`.` otherwise, the page default is `,`), the long minus → `minus`;
      `missing.text` is what qdpress prints for a missing value (`-` through `Construct`).
    - A `#Number` whose `Mapping` covers only the missing value (`32700 32700 None`) stays a
      `number` cell with that missing text.
    - `#Letter` (and a `#Number` with `Mapping`) → `text` with `texts[]` from the mapping (`None`
      → empty text); the `Missing` text is the missing text and a last catch-all entry.
    - `#Symbol` → `symbol` with `symbols[]` from `Mapping` (`None` → an entry without a
      symbol); a missing value is mapped like qdpress: the first Mapping interval containing
      32700 (e.g. `Mapping = 100 32700 puuttuva`) gives `missing_symbol`, else the `Missing`
      symbol; for text cells the mapped text of 32700 (e.g. `-100 32700 °C`) is `missing.text`; `#RotatingSymbol`/`#WindDirection` → a rotated symbol cell (`rotate` by the
      second parameter, offset 90: the definition symbol points west and qdpress rotates
      `270 - direction`) plus an unrotated cell for the `NotRotatingRange` values.
    - `#Symbol` with `MultiParams`/`MultiMapping` → `multisymbol`: the parameters and the rules
      (`when` per parameter: `[lo, hi]` inclusive, `null` for "-" or a missing bound, a single
      value `[v, v]`, `"$X"` for `$#X`, bounds >= 31690 (completed by qdpress at run time) as
      the never matching `[1, 0]`; `None` → `null` symbol), `Missing` → `missing_symbol`,
      `IncludeNightSymbols` → `night: {}`. When the rows equal the rows of an include file (found
      in `press::incpath` with the `$#` variables of `season_status.txt` substituted), the rules
      are written once to `mappings/converted/<inc>/<symbol set>.json` and the cell refers to
      it with `table`; rows of the definition itself are inline `rules`.
    - `#FixedSymbol` in `#Parameters` → an `image` layer per drawn station and time.
    - `#Time` in `#Parameters` → the time header of the table (one location's time, offset to
      its row/column), format as in time texts, header `tz: "legacy"` (qdpress
      `NFmiStationPoint::LocalTime`: Finnish time inside the Finland box, else the longitude
      offset) or `"Europe/Helsinki"` with `FinnishTimezone`, `tz_location` the drawn station.
      qdpress uses the WMO number table for stations with a WMO number: reported as an
      approximation. The first time cell of a table is the header; further `#Time` cells (for
      example the times of other stations or zones) are `time` cells with the same `tz` rule.
    - `#SunTime` (`SunRise`/`SunSet`) → a `timetext` layer `kind: "sunrise"`/`"sunset"` per drawn
      station and time (`<segment>_sun_<n>`): the station's lon/lat, `day` of the segment time,
      the format as in time texts, the cell position and class. qdpress shows the station's
      local time; Dali Finnish time (`press.tz`), reported for stations outside Finland. The
      sun algorithms differ by 1-4 minutes (`Fmi::Astronomy`, known since milestone 3).
    - A sun time section (a title text segment, one segment per town with a `SunRise` and a `SunSet`
      under the town name, and a rule of the black 1x1_dot image, as in a local paper) becomes one instance
      of the shared `sun_times` superblock (`definition: "sun_times"`, settings
      `title`, `day`, `format`, `font`, `title_size`, `size`, `step`, `width`, `towns`), when the
      layout is that of the superblock: the columns on one row from left to right, one font and
      size (name weight 600, times 300), the title and the rule at the superblock positions.
      Unequally spaced columns (e.g. the StationTable x 231, 297, 360, 425 of the local paper
      products) give every town its own column offset `x` from the first column (0, 66, 129,
      194), `step` is then the first spacing (used only by towns without `x`). Otherwise the
      segments stay as they are, with a note naming the reason. The superblock draws the rule as a
      black `rect` of the same place and size (the verification counts the 1x1_dot as a qdpress-only
      symbol, one image fewer: 17 -> 16 images equal in that product). The superblock shows each time in the local time zone of its town
      (`tz: "location"`), qdpress the product zone: the same for Finnish towns, towns outside
      Finland get a note.
    - Mapping ranges: qdpress maps `lo - 1e-5 <= v <= hi + 1e-5`; Dali `symbols`/`texts` are
      `lolimit <= v < hilimit`: an integral single value is `value`, else `lolimit` is the
      limit (integral) or qdpress's bottom, `hilimit` the upper limit + 0.001 (below the data
      resolution, so a value on the qdpress upper limit maps the same; unit tested). Colour
      mappings (`min <= v <= max`) become `classes` with `lolimit = min`, `hilimit = max +
      0.001`.
    - Time integration: `Maximum`/`Minimum`/`Mean`/`Sum` → `aggregate` (`hours`, `relative` for
      `RelativeTime`, `years`, `allow_missing`, `temp_not_mean`, `backup_day` for
      `UseBackupPreviousDay`).
    - A parameter that is not in the segment data is drawn by qdpress as nothing: no cell.
  - **Station names** (`#StationName`) are the location header (the row header, or the column
    header when transposed) of the tables with the first time step; further `#StationName`s are
    `name` cells. A header qdpress does not draw has `draw: false`.
  - Stations or parameters absent from the data at conversion time are left out (qdpress draws
    nothing for them); the segment report says so.
  - Not converted, listed per cell or segment: storage, ValueFactor, Rounding, intervals,
    probability, PrimaryData, DistanceCheck (in a table), ZeroWithMinus, DetachSign, ScaledSymbol,
    `#ExtremeTime`, `Extremes` outside a map placed `#Letter` (see below), text
    MultiMapping, `ModifyTextBySeason`, `PlaceMoveAlternating`,
    `AlternatingSizeFactor`, `RotatingAngle`, `VerticalLongitude` (in a table; see pointgrids),
    `WeightedMean`.
  - `#Text` in `#Parameters` is a `constant` cell (the text at every station and time).
  - A `#StationName` with a `#SubTimeText` (`Kokkola 21.11. klo 14`) is a `name` cell with
    `time_suffix` (format, `tz` UTC with `WriteAsUtc`, `hours` when the sub text has another
    `Hour` than the segment); the header of that table is then `draw: false`.
  - A `Keskiarvo`/`Maksimi`/... integration of a multisymbol (`MultiParams`) is the cell
    `aggregate`, applied to every parameter as qdpress does; the cell keeps its own `Hour`
    (the night variants follow the sun at the cell time) when it stays on the day of the
    segment. `PainotettuKeskiarvo` (weighted mean) is still reported.
  - **Segments without their data time.** qdpress draws nothing of a segment whose time is
    not in its data (`NFmiPressParam::WritePS`). A one step segment gets a `condition.data`
    (producer, a parameter of the data, `day`, `hour` in UTC with `hour_tz: "UTC"`,
    `require: "time"`) on its group; a segment with several steps and a `DataNotNeeded`
    segment get it on the layers of the time dependent objects of each step (not on the
    objects written last of a `DataNotNeeded` segment, which qdpress draws anyway); tables of
    several steps show missing values instead. Not for `YearData`, level loops and unmapped
    producers.
  - `SolarElevation` needs no data: Dali computes it as qdpress does when the data lacks it.
  - `#Letter` with `AddStationName` (names written on a map through a mapping that matches
    every value) is a `name` cell; the mapped text before the name and the data condition are
    dropped (noted).
  - `YearData` segments (climatology point data of one year): qdpress gives the segment time
    the year of the data; the aggregates get `years: [Y, Y]` with the first data year (a
    momentary value of such data is reported).
- **Map placed segments → `pointgrid` layers** (`source/NFmiDaliWriterPoints.cpp`): `PlaceOnMap`,
  `StationNameOnMap`, `StationLonLat`, `StationPlaceMatrixOnMap`, `StationsFromData`, a segment
  `#Map`, and segments whose stations are placed one by one. The stations are walked as for
  tables (the same drawn stations, names and lon/lat); each location has the **data point**
  (`longitude`/`latitude`: what qdpress reads, from the map for `PlaceOnMap`, from the data or
  `Name2LongLat.txt` for named stations, as defined for `Station = name lon lat x y`) and the
  **place** `{x, y}`: qdpress's resolved page point relative to the segment group (the `#Map`
  corner pairing, product and station scaling are already in it). The cells are the table
  cells with the same offsets from the station point (rotating symbols with the calm cell,
  multisymbols, colour classes, aggregates); `StationTableActive` becomes `active_rows`
  (location indexes), `TimeTableActive` leaves the cell out of the pointgrids of inactive
  times. One pointgrid per time step and own cell hour (`<segment>_pointgrid_<n>`, places moved
  by the time step), `at` with `day`, `hour` and `localtime` as the table `times` (`legacy`
  with `UseStationsLocalTime`, the winter hour idiom as `product`). `#StationName` texts are
  `name` cells in the pointgrid of the first time step, `#Time` cells `time` cells, `#SunTime`
  and `#FixedSymbol` cells timetext and image layers per station. A pointgrid of point data gets
  a fixed page projection (`EPSG:3067` of the page size): its places are page points and the
  inherited `crs: "data"` needs gridded data. The `#Map` block itself is a group without
  layers. `VerticalLongitude` of a rotating symbol (qdpress draws `direction - longitude +
  VerticalLongitude`, `NFmiRotatingParamRect::AdjustToMap`) becomes `"north": "true"` in the
  `rotate` block and the pointgrid gets a polar stereographic page projection with `lon_0` =
  VerticalLongitude (the places stay page points; the projection gives the grid north
  convergence `lon_0 - longitude`). `DistanceCheck x y` becomes the pointgrid key `thin: {dx: x,
  dy: y, by: "value", cell, group}` (qdpress `CheckAndSetDistance`): `group` is the segment qid,
  so the pointgrids of all the time steps of the segment share one list of accepted points
  compared at page positions, as qdpress keeps one list per `#Segment` (never cleared) and
  compares the page place of the symbol group including the time step shift; the key cell is the first cell of the
  segment (the rect of order 1, the only one that checks) when it is a number, letter or symbol,
  and the box is the page distance unchanged; the locations keep the qdpress station order. A
  layer without that cell (another cell hour) is not thinned, with a note; in a table the
  `DistanceCheck` is not converted.
  `EquidistanceAndAdjusting step radius` of a number, letter or symbol cell becomes the cell key
  `isoline_label: {step, mode: "adjust", radius}` and `EquidistanceMarking step half` becomes
  `{step, mode: "snap", tolerance: half}` (the radius is in page units = layer pixels); in a table
  they are not converted. The layer projection is the segment `#Map` of the first time step and
  Dali samples the data around the place `x`, `y`, so in a pointgrid with isoline labels the time
  step shift is not added to `x`, `y` but written as the place offset `dx`, `dy` (drawn and
  thinned there; qdpress samples around the station's map point, not the shifted page point). Dali searches the crossing in all four directions, qdpress only moves the
  label for up and right (a qdpress bug). Not converted: `UseGridAsStationPointsCropping` thinning.
- **`Extremes = K M` → `centres` layers** (`EmitCentres`, `source/NFmiDaliWriterPoints.cpp`): a
  `#Letter` with `Extremes` (`MaxMinPlotting`) in a map placed segment (in practice
  `UseGridAsStationPointsCropping` with a `#Map`: the grid points as stations, the marine charts)
  draws the letters of the highs and lows (`NFmiPressParam::SetMaxMinPoints`). It becomes, per
  time step and own cell hour, a `centres` layer of `method: "persistence"` (WMS
  press-layers.md 14.3) with `high.text` / `low.text` = the two letters and the class of the
  letter cell (font, size, colour, alignment), the segment producer and the cell parameter, `at`
  as the pointgrids. The layer projection is the segment `#Map` over its page rectangle
  (`DaliMapBox`: the area XY corners as the stations are placed, whole pixels growing right and
  down), so only centres on the map are drawn, as qdpress crops the grid points to the map (the
  cropping rectangle is taken to be the map, as in all products). The layer is in a group
  (`<segment>_centres_<n>_group`) translated to the map corner plus the offset of the letter from
  the centre (qdpress centres the symbol group rectangle at the extremum). qdpress's own rules
  (an extremum of the 8 neighbours and 4 points two cells away, the 1015 hPa separator,
  `DistanceCheck` merging, parabolic sub-grid position) are replaced by the persistence analysis
  (closed isobars, depth, tracking over all times of the data): positions and counts differ by
  design, the report says so. The `DistanceCheck` of such a segment is marked handled with a
  note. `Extremes` in a number or symbol cell, or outside a map, stays unconverted.
- **Area operations → `extreme` layers**: a segment with `AreaMaximum`/`AreaMinimum` cells over
  point data. qdpress computes every area operation cell over all stations and draws it at its
  own place; each drawn cell is one `extreme` layer (`<segment>_extreme_<n>`) at the cell
  position with the cell class: the value cell of the main parameter (the first area operation
  that is not `Year`) `text: "{value}"` with the cell `format`, `missing` and colour
  `classes`; a cell of another parameter (the record year `Year`) the companion `{year}` read at
  the extreme's station (equal to qdpress's own extreme when the data has one station per time,
  as the records data); `#ExtremePlace` `text: "{place}"` (`-` when missing); a `#Letter` with
  one text for all values (the unit `°C`) that text with the colour classes. All layers have the
  main parameter, `function` (`max`/`min`), `at` (the segment time) and the main cell's
  `aggregate`. Area operations over gridded data (an area mask), sums and means are reported.
  `#ExtremePlace` `MaxLength`, `Capitalize` and `FillWithUnderScore` are the layer `place`
  object (`max_length`, `capitalize`, `fill`, and `none: "-"` for an extreme without a place).
- **Graph partials → `chart` layers**: a `#SubImage` of a matplotlib partial listed in
  `data/converter/charts.json` (`fractiles_<place>`, `month_precipitation_<place>`,
  `year_precipitation_<place>`, from `partials/bin/do_*_graphs`/`do_*_precipitation_bars`)
  becomes a `chart` layer instead of an image: the chart is the matplotlib figure (the
  `translate`/`clipbox` of the EPS, not the rounded `%%BoundingBox`) mapped like the image, the
  plot area the axes `[0.1, 0.18, 0.89, 0.78]` of the scripts as `margins`, the location and
  language from the table, period, series, axes, grid and title from the template, the CSS
  classes `chart_*` in `defs.styles`. The daily observations of the fractile graphs come from
  `opendata_daily`, which is not querydata (reported: needs a data job).
- **Fonts.** `data/converter/fonts.json` maps the PostScript font names of the definitions to CSS
  `font-family`, `font-weight` and `font-style` (Caslon Doric and the BentonSans substitutes as in
  the hand-built products). A font missing from the table is written with its PostScript name and
  listed in the report.
- **Producers.** Every `Data` directory is mapped with `data/converter/producers.json`. Unmapped
  directories get the placeholder producer `unmapped:<dir>` and a report entry.

## The asset manifest

`<product>.assets.txt` is tab separated, one line per asset, sorted, with a header line:

| Column | Contents |
|---|---|
| kind | `eps` (product artwork in the cnf directory), `partial` (EPS generated elsewhere), `ai` (fixed symbol drawn as an `image` layer), `symbol` (a symbol of a table cell), `text` (text file of a `textblock`) |
| symbol | The Dali symbol name the layer uses (`press.texts` name for `text`) |
| source | The file read (UTF-8) |
| viewbox | `llx lly urx ury`: the `%%BoundingBox` the layer was positioned with; the viewBox of the converted SVG must cover exactly this box, its origin being the EPS point `(llx, ury)` (as `eps2img`/`ai2svg` do). Empty when the file was not found (the report says so). Empty for `symbol`: a cell symbol is a `<symbol>` without viewBox in Illustrator coordinates (origin `(0,0)`, y down), as `ai2svg` writes it; the cell `<use>` is `translate(origin) scale(s)`. |

## Asset batch, partials and texts

The tools are kept with the private press material (not in this repository):

- `assets.py <customer dir> <outdir>/*.assets.txt --live <bench customer> --texts
  press-texts.conf` converts every distinct asset of the manifests once (gs pdfwrite →
  pdftocairo, the `ai2svg` conversion; ISO-8859-1 file names are found on disk):
  `symbol` → `symbols/<name>` without viewBox (Illustrator coordinates, id = the name with `/`
  replaced by `_`, as the Dali `<use>` refers to it); `ai`, `eps` and static `partial` artwork
  of the press tree → the same with `viewBox="llx -ury w h"` (the image layer origin is the EPS
  point `(llx, ury)`); partials generated by the production scripts (data tree) are snapshots
  of live data and go only to the `--live` (bench) customer. It records the assets in
  `symbols/converted/assets.json` and writes the `press.texts` configuration of the textblock
  sources. Missing files (`HillaGroup/1x1_dot_blue.ai`, `symbol_64` of the Classic sets) and
  files without a usable `%%BoundingBox` are listed; the converter itself leaves out a fixed
  symbol whose file does not exist (qdpress draws nothing).
- `partials.py <customer dir>/symbols/converted/assets.json <customer dir> --table
  partials.json --mapping <private converter data>/partials.json` finds the generator of every live
  partial in the production partials scripts (`run-data-press`) and writes a Dali *view file*
  `<customer>/layers/partials/<view>.json` for it (`producer`, `projection` with its own `xsize`
  and `ysize`, `layers`; no qids on the generated contours, so one page may draw a view several
  times): `isoband` (shape2ps temperature maps: projection and size, parameter, the
  `contourfill` CMYK bands as half-open isobands, line width and colour; the CMYK values go to
  `palettes/converted_partials.json`), `dali` (already drawn by Dali: generated from the
  existing product of the customer `press`, `mst` or `scripts` with the query string overrides
  of the partial script applied, includes and style sheets made root relative, hidden layers
  dropped, qids and ids prefixed with the view name, the legend symbols of `defs` moved into
  the view), `pressure` (the marine chart isobars `SkandiPaineetEcm_dayN_HH`: one polar stereographic
  view of the marine chart map; `PressureEurope`: the qdcontour2 isobars and labels on the
  `eurooppa.conf` projection), the 3 day precipitation forecast (the isoband sum
  `time_aggregate: "sum"` of `Precipitation1h` over 72 hours). The views of the generated maps
  also get a standalone product `products/converted/partials/<view>.json` that includes the view
  file (time from the request). Not converted: `europe-forecast(-sv)`, the weather fronts map
  of `frontier`, which is not a Dali product: the image layer of
  `converted/partials/europe-forecast*` stays (the frontier job would have to write its SVG as
  that Dali symbol, a root `<symbol>` with the id as `assets.py` converts it, or the fronts
  become a Dali view of their own). The mapping `partials.json` gives for
  every partial file stem the view, its size and the view time `at` (WMS
  `docs/press-layers.md` 9.7): `now +D HH` of shape2ps → `day`, `hour`, `on: "run"` (the
  scripts draw relative to their own run day); kriging and other analyses → `latest: true`
  (the scripts use the newest data time); `stamped` maps `YYYYMMDDHHMI_<name>` copies
  (`FileWithTimeStamp`) to a view, the time from the stamp counted from the conversion day.
- Graph partials are `chart` layers (above); text partials are `textblock` `source` names. The
  plugin configuration needs one `press.texts` entry per source (written by `assets.py`):

```
press:
{
   enabled = true;
   texts:
   {
      suomineito = { path = "/smartmet/data/old/pal/txt/pal/suomineito/suomineito.txt"; encoding = "ISO-8859-1"; };
      paakaupunkiseutu = { path = "/smartmet/data/press/partials/texts/paakaupunkiseutu.txt"; encoding = "ISO-8859-1"; };
      land1_sv = { path = "/smartmet/data/old/pal/txt/pal/land1_sv/land1_sv.txt"; encoding = "ISO-8859-1"; };
      B1 = { path = "/smartmet/products/textgen/press/seaforecast/txt/sv/B1.txt"; encoding = "ISO-8859-1"; };
      B2 = { path = "/smartmet/products/textgen/press/seaforecast/txt/sv/B2.txt"; encoding = "ISO-8859-1"; };
      B3 = { path = "/smartmet/products/textgen/press/seaforecast/txt/sv/B3.txt"; encoding = "ISO-8859-1"; };
   };
}
```

### Live partials on the page

A `#SubImage` whose file is a live partial with a view in `partials.json` is
not an image: the page gets the view file in `refs` and a view at the image rectangle,

```json
"refs": { "SuomiLammot1_AL": "json:partials/SuomiLammot1_AL.json" },
"views": [ ...,
  { "qid": "subimage_1_image", "at": { "day": 1, "hour": 12, "localtime": "utc", "on": "run" },
    "producer": "ref:refs.SuomiLammot1_AL.producer",
    "projection": "ref:refs.SuomiLammot1_AL.projection",
    "attributes": { "clip-path": "url(#subimage_1_image_clip)" },
    "layers": [ { "qid": "subimage_1_image_map", "layer_type": "tag", "tag": "g",
                  "attributes": { "transform": "translate(-22,130.38) scale(0.284077,0.269231)" },
                  "layers": "ref:refs.SuomiLammot1_AL.layers" } ] },
  ... ]
```

The transform is the one the EPS gets: view pixel `(px, py)` → EPS point `(px, ysize - py)` →
the image scaling (and rotation) → page (a `matrix(...)` when rotated). The clip rectangle of the
image (page coordinates, not scaled) is a `clipPath` in `defs.layers` used by the view, outside
the transform. The conditions of the object are on the view (the first) and on nested groups.
The layers are in qdpress's write order (`NFmiPressProduct::WritePS`), not the order of the
definition: backgrounds, the product level objects (`#SubImage`, images, texts, ...) not written
last, the fixed symbol locations before the segments, the segments, the fixed symbol locations
after them, the objects written last (`MakeAsLast`, `MakeElementsAfterSegments`); the order of
the definition holds within each step. A `#SubImage` after a `#Segment` is a product level
object (a segment does not take it), so a local map lies under the segments before it.
The page view is split at every partial view so that the drawing order stays: `page`, the
partial, `page_2`, ... (a group split by a view continues as `<qid>_part_2`). Partials without
a view stay `image` layers of `converted/partials/<name>`.

## Server requirements

Each report ends the object list with a section "Server requirements": the querydata producers
the product reads (including those of its partial views), the `press.texts` sources of its
textblocks (the plugin configuration must define them, otherwise the product fails with
"Textblock layer: unknown source") and the customer files (`press/settings.json`, the partial
view files, the images of partials without a view). `tools/convert_all.py` lists them over all products in
`summary.md`.

## Verification on the bench

`tools/converter/verify.py <work> <products or list> --qdpress ./qdpress --conf <press.conf>
--bench <bench> [--when "YYYY-MM-DD HH:MM"] [--producer opendata_daily=kaisaniemi_daily]
--json summary.json` runs qdpress (PostScript) and `qdpress -J` at the same faked wall clock
(LD_PRELOAD clock shim), renders every converted product on a PluginTest bench (one run, time
= runtime = the clock) and compares the SVG with the EPS: texts at the same page point
(+-0.6 pt: equal / differ / qdpress only / Dali only, Dali missing values apart), the words and
numbers of all texts as multisets (qdpress paragraphs are laid out in PostScript, chart texts
are inside the graph EPS: counted apart), cell symbols by origin, name, rotation and scale,
fixed symbols as image corners, plus `golden_check.py` of the converted texts and images. The
bench needs the converter producers (`bench_producers.py producers.json querydata.conf.in
querydata.conf` adds the snapshot directories), the assets in the customer, the partial view
files (`layers/partials`), the mappings and `press/settings.json`, and data for the producers
of the partial views (the local snapshot has no kriging analyses: the live partials
verification used stand-in data, see the dalipress proof).

## The report

`<product>.report.md` lists

- the page summary and the totals (objects, unsupported keyword occurrences, unmapped data);
- the data directories and their producers;
- every page level keyword with its status: `handled` (converted or used for the coordinates),
  `ignored` (file naming and delivery: `Product`, `PressTimeStamp`, `ProductNameFormat`, ...),
  `unhandled` or `unknown` (not a qdpress keyword);
- every top level object with its line range, its `translate`, the converted layers, notes (no
  stations, images created by `NewFileMoving`, an object the parser did not create, what of a
  text or image is not converted) and a table of the keywords in it with their status (count,
  first lines, first source line);
- all unsupported keywords of the product with their counts, and the parser's error messages.

Keywords are found by scanning the preprocessed definition (`<tmppath>/<product>/<product>.pss`,
which qdpress writes; line numbers refer to it) with the alias table
`data/converter/aliases.json`. A token is a keyword candidate when it is the first token of a
line, starts with `#`, or is followed by `=`; quoted strings are skipped. The table maps every
Finnish and English alias (lower case) to its `Class::dEnum` values; the canonical keyword is the
enum names joined with `/` (on the page level only the product's own classes are used, e.g.
`Data` is `dDataFile`). End markers (`#End`, `#MapEnd`, `#...Loppu`) are syntax and not listed.
A keyword joined to its `=` (`TextSize=9`) is not a keyword for qdpress, which ignores it
silently; it is listed as `unknown`. A keyword is `handled` when the object it belongs to was
converted and the conversion uses it (the enum names per object kind are
`NFmiDaliWriter::HandledKeywords()`; the page level text defaults `Font`, `TextSize`,
`TextAlignment`, colours, and `Background` are handled on the page level).

The top level blocks come from the parser itself: in `-J` mode `NFmiPressProduct::ReadDescription`
records the stream position of every top level keyword and the sizes of the object lists
(`RecordBlocks`, `GetBlockEvents`); the converter pairs each object keyword with the object the
parser created.

The last line of the report is a machine readable summary for the batch script:
`<!-- dalipress-summary {...} -->`.

The report also has a section "Conditions (#if blocks)": every block of the definition with its
Dali condition and what was done with it, and notes (directives without a Dali form, the `$#`
substitutions, the settings file).

## Conditions (`#if` blocks)

The output does not depend on the season or the run day: every conditional block of the
definition becomes a Dali `condition` (WMS `docs/press-layers.md` 9.6) on the groups of the
objects inside it (`source/DaliConditions.cpp`).

| qdpress | Dali condition |
|---|---|
| `#ifSnowPeriod` | `{"switch": "snow_season"}` |
| `#ifWinterTime` | `{"switch": "winter_time"}` (but see the hour idiom below) |
| `#ifSummer` | `{"switch": "summer"}` |
| `#ifPollenPeriod` | `{"switch": "pollen_season"}` |
| `#ifPollenOrSnowPeriod` | `{"switch": "pollen_or_snow_season"}` (no OR in Dali; reported) |
| `#ifConditionDateDDMM-DDMM` | `{"dates": ["DDMM-DDMM"], "on": "run"}` (inclusive, wraps the year as in qdpress) |
| `#ifConditionHourN` | `{"min_run_hour": N}` |
| `#ifConditionDayTuTh`, `#ifMonday` ... `#ifSunday` | `{"weekdays": [2, 4], "on": "run"}`, `{"weekdays": [1], "on": "run"}` ... (ISO) |
| `#ifNot...`, the `...Else` branch | the negation (below) |
| `#Weekday OnlyIn <season>` | the season switch is added to the weekday conditions; other forms are resolved for the run day |

Other directives (`#ifUnix`, invalid ones) are resolved as qdpress does for the run day; the
report says so.

**Preprocessing.** With `-J`, `NFmiPressTimeDescription::PreProcessDefinition` does comments,
includes, `$#` substitution and `#ifUnix` as usual, but rewrites the conditional directives of the
same set qdpress processes (the season directives, the `#ifCondition...` directives declared in
the main file, the weekday directives) into marker tokens instead of stripping a branch
(`DaliConditionMarker::Mark`). Both branches of every block are therefore included. The markers
are paired like the qdpress preprocessor pairs the directives (a begin with the first else or
end of its kind, else ends without a begin are removed); a block crossing another block of a
different kind is resolved for the run day. Empty blocks (the declarations of `#ifCondition...`
directives used only in includes) are dropped. The idiom `#ifWinterTime Hour = 22 #else Hour =
21 #endif` (00 local time) keeps the winter branch and marks the object: its table `times` use
`localtime: "product"` with the hour two hours later (hour 0 of the next day), its segment time
texts `hour_tz: "Europe/Helsinki"`.

**Whole objects.** A block may contain attributes of an object (`Day = +4` of a segment,
`File =` of a `#SubImage`, `Parameter` of a `#Number`). qdpress then parses the definition twice:
a probe with the markers blanked to spaces (both branches inline) records where the top level
keywords are; every block whose branches do not begin and end at top level objects is hoisted:
the top level objects around it are duplicated once per branch (`#Segment A #if x B #endif C` →
`#if x #Segment A B C #else #Segment A C #endif`), enclosing blocks first, never cutting another
block. Copies whose conditions cannot hold together (`#ifSaturday` inside
`#ifConditionDayMoWeFr`) are pruned. The final definition (the `.pss` the report refers to) has
the markers only between top level objects; `NFmiPressProduct::ConvertDefText` reads them
(objects end at them), and the writer gives each object the conjunction of its open blocks. The
probe sees both branches inline, so an object keyword at the start of a branch may look nested
in the previous branch's object; this only makes the duplicated region larger.

**Conjunctions.** Weekday and date negations are written as complements (`not #ifMonday` →
`weekdays [2..7]`, not `3103-2909` → `dates ["3009-3003"]`), weekdays and dates of nested blocks
are intersected, run hours become `min_run_hour` (an upper limit `{"min_run_hour": N, "not":
true}`). One Dali condition has one switch and one `not`: what does not fit is put on nested
groups `<qid>_condition_<n>` inside the object's group.

**Data declared inside a block.** A page level `Data` inside a block (the UV data of the UV
season) makes qdpress draw nothing for the segments using that data when the block is not
active; such a segment gets the block's condition. Other page level keywords inside blocks are
reported (the parser applies every branch).

**Settings.** Every conversion writes `<outdir>/settings.json` (the customer settings file,
`dali/customers/press/press/settings.json`; each product has `press.settings:
"press/settings.json"`) from `press::incpath/season_status.txt`: `Lumikausi`, `Talviaika`,
`Kesä`, `Siitepölykausi` → switches `snow_season`, `winter_time`, `summer`, `pollen_season`
(`ON` → `on`, `EI` → `off`, `OLETUS` → `default`) with qdpress's built-in periods as
`default_dates` (snow 1510-0905, summer 3105-3008, pollen 3103-3008; `winter_time` uses the Dali
built-in rule), `pollen_or_snow_season` from the two, and `Muuttuja $#X v` → `variables` `X`.
qdpress's built-in snow period never holds (it compares dates of the same year); the settings use
the documented period. Forced weekday, hour, day, month and `Ennakko` have no settings form:
use the Dali request `time`, `runtime` and `dayshift`.

**`$#` variables.** The preprocessor substitutes them (the report counts the substitutions);
multisymbol cells whose rows match the include file keep them as `"$X"` settings variables.

**Run day.** qdpress evaluates weekday and date directives for the wall clock day (or the
forced values of `season_status.txt`), not shifted by `Ennakko`/`-s`. Every condition with
`weekdays` or `dates` therefore has `"on": "run"`: Dali evaluates them on the day of the run time
(`runtime` or the wall clock) in `press.tz` without `dayshift`. Switches are evaluated on the
product day.

**Verification** (`conditions_check.py` of the converter tools): `evaluate` keeps
the groups whose conditions hold for a day, run hour and switches; `compare` compares that with
the product converted by a `-J` that still resolves the blocks (run at the same clock and with the
same forced `season_status.txt`); `present` compares the groups of a rendered SVG
(`qidattributes=1`) with the evaluated product; `stubs` adds the conditioned non-table groups to
a bench product as small rectangles.

## Mapping tables

The converter reads its tables from two directories, a file at a time: the private one first, then
the public one.

- **Public** `data/converter/` of this repository (installed to
  `/usr/share/smartmet/press/converter`; the converter uses `press::converterpath` if set, else
  `data/converter` next to the `qdpress` executable, else the installed directory): the generic
  tables `producers.json`, `aliases.json`, `fonts.json`, `charts.json`, `symbols.json`.
- **Private** `press::converterprivatepath` of the qdpress configuration (not set: none): the
  tables derived from the production products and newspapers, kept in the private press
  configuration repository (`converter/`): `repeats.json`, `partials.json`, `contourmaps.json`,
  `symbolsets.json`, `areas.json`, `customers.json`. A file found there is used instead of a
  public one of the same name. Without a private file the conversion still works with the
  generic default (no folds, no live partials as views, no contour maps of partials, no symbol
  set mappings, no areas, every product its own customer, no rewrites), and the report notes
  `` `<file>` is not in the private converter data directory ``.

The tables:

- `producers.json`: `prefixes` (`/smartmet/data/`) and `producers` (directory relative to a
  prefix, lower case, no trailing slash → Dali producer). `press::converterprefixes` adds prefixes
  of the host, comma separated, after those of the file, for example the root of a local copy of
  the production data (`press::converterprefixes = /data/copy/smartmet/data/`); the image
  bounding boxes are also searched under the other prefixes.
- `aliases.json`: generated from the `ConvertDefText` functions (string literals in
  `NFmiString("...")` and in `== "..."` comparisons, commented out functions skipped) with
  `data/converter/make_aliases.py source data/converter/aliases.json`; regenerate it when keywords
  change.
- `fonts.json`: PostScript font name → `{family, weight, style}` (CSS). Font names only; font
  data is never part of the converter.
- `charts.json`: graph partials → `chart` layers: `templates` (`fractiles`,
  `month_precipitation`, `year_precipitation`: matplotlib `axes`, `period`, `series`, `x_axis`,
  `y_axis`, `grid`, `frame`, `title`, report `notes`), `partials` (EPS base name → `template`,
  `location` = the coordinates the production scripts use, `language`) and the `styles` of the
  chart classes. Add a partial when a `do_*` script gets a new place.
- `symbols.json`: substitutes of symbols missing from a qdpress symbol set.
- `partials.json` (private): live partials → Dali views (written by `partials.py`, see "Asset
  batch, partials and texts"): `views` (partial file stem → `view`, `xsize`, `ysize`, `at`,
  `producers`), `stamped` (time stamped copies), `images` (partials without a view, with the
  reason). Without the file every live partial stays an image (the report notes it).
- `repeats.json`, `contourmaps.json`, `symbolsets.json`, `areas.json` (private): the repeat folds
  per product, the contour maps of live partials, the symbol-set mappings and the area presets.
- `customers.json` (private): `customers` (product → Dali customer, for `-C`) and `rewrites`
  (`[{"from": ..., "to": ...}]`, applied in order to the text of every JSON file the converter
  writes): references to material shared by several customers point to its shared location, for
  example `converted/symbols/<set>/` → `press/<group>/` under `dali/resources/press/`.

## Batch conversion

`tools/convert_all.py` converts a list of products in parallel and writes `<outdir>/summary.md`
(product x unsupported count, failed products with the reason, unsupported keywords over all
products); the output of each run is in `<outdir>/logs/<product>.log`. The 56 active products
were converted with

```
tools/convert_all.py --qdpress ./qdpress --conf <press.conf> \
    --cnf <press>/cnf --out <outdir> --jobs 8 products.txt
```

where `products.txt` lists the active products (one per line) and `<press.conf>` is
the qdpress configuration of the press tree with `outpath`, `logpath`, `tmppath` and
`symbolcachepath` pointed to scratch directories.

## Tests

`make test` builds qdpress and runs the Boost.Test unit tests in `test/`: the printf to number
format translation (with the printed values compared to qdpress's), the Mapping and colour
ranges (every value 0.01 apart from -6 to 110 maps like `NFmiParamMapping::Map`), MultiMapping
row parsing and `when` entries, the season variables, missing values through the Mapping (`DaliCellsTest`); JSON escaping and
ISO-8859-1 to UTF-8 (`DaliJsonTest`), the page transform, the producer table with an extra path
prefix, the alias table and the keyword scanner (`DaliWriterTest`), the time format translator
table, the format masks, the text baseline, PostScript text decoding, colours, the font table and
that every handled keyword exists (`DaliTextTest`); the directive to condition translation
(dates, weekdays, run hours, switches, negations, conjunctions), the marker pairing, empty
blocks, the winter hour idiom, hoisting and the settings file (`DaliConditionsTest`); the
matplotlib figure box, chart margins and the chart table, the map box and the centres layer of
`Extremes` (`DaliWriterTest`); the repeat folding: a row of weekday headers, blocks of two layers
over 8 hour steps with an override, position-only copies, the exclusion, the 2 x 2 clipped maps of
four days in drawing order (`DaliBlocksTest`).

## Golden check of tables, pointgrids, extremes and sun times

`table_check.py prepare <product>.json <outdir>/mappings
<customer dir> [--kinds table,pointgrid,extreme,sun,chart]` writes the layers of those kinds of
a converted product (default tables; with stub symbols, the rules files and settings for `$X`
variables) into a bench customer directory; `table_check.py compare <qdpress EPS> <dali SVG>`
compares every text and symbol of those layers with what qdpress drew at the same page point
(+-0.6 pt): texts (NUMBER, TEXT from data, StationName, time cells, ExtremePlace) by their
anchor and string, symbols by their origin, name, rotation and scale.

`chart_check.py <converted>.json <reference>.json [--producer OLD=NEW]` compares the chart layers
with a hand-built reference (geometry, margins, location, period, series, axes, title).

## Golden check

`golden_check.py <product>.json <product>.assets.txt
<qdpress EPS> --log <lehti.log>` compares the converted texts, time texts and images with the EPS
qdpress writes for the same definition, data and day (run both at the same time: products with
`RelativeHours` depend on the wall clock): every text must be drawn at the same page point and
every image must cover the same page rectangle within 0.5 pt. Time texts of segment times that
qdpress drops because the data lacks the time are listed as skipped when the log says so.
