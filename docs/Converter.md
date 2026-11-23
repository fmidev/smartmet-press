# qdpress -J: `.pre` to Dali press product converter

`qdpress -J <outdir>` parses a product definition with qdpress's own parser and, instead of
writing PostScript, writes the equivalent Dali press product (the schema is `docs/press-layers.md`
in the WMS plugin, branch `dalipress`). It is a migration tool: the PostScript path is unchanged
(byte-identical EPS without `-J`).

```
qdpress -c press.conf -p <product> -J <outdir> <cnfdir>/<product>/<product>.pre
```

The parser loads all querydata of the product while it reads the definition, so the conversion
runs only where the product's data directories exist. A missing or empty data directory stops
the conversion with `Cannot convert <pre> (the converter needs the product's querydata): Error:
Directory <dir> is empty.` Other parser failures stop it with `Cannot convert <pre>: <reason>`.

`-J` still runs the preprocessor and the parser like a normal run: it appends to the log
(`lehti.log` under `press::logpath`) and overwrites `<tmppath>/<product>/<product>.pss`. On a
host with production runs, point `press::outpath`, `press::logpath`, `press::tmppath` and
`press::symbolcachepath` of the `-c` configuration at scratch directories.

## Outputs

| File | Contents |
|---|---|
| `<outdir>/<product>.json` | The Dali product (UTF-8, keys sorted, deterministic for the same definition, data and day). |
| `<outdir>/<product>.report.md` | What was not converted, see below. |
| `<outdir>/<product>.assets.txt` | Asset manifest (EPS images, symbols, text files) for the asset batch, see below. |

`<product>` is the base name of the `.pre` file.

## What is converted

- **Page.** `BoundingBox`/`AlueRajaus` (or `GifRectangle`) gives `press.page` `{width, height,
  unit: "pt"}`; without it the `%%BoundingBox` of the `PageSize` start EPS file
  (`<incpath>/startEps*.ps`) is used. Page coordinates: `X = x - bx1`, `Y = by2 - y`.
  `projection` is `{crs: "data", xsize, ysize}` with the page size rounded up.
- **`press` block.** `compat: "qdpress"`, `tz: "Europe/Helsinki"`, `decimal_separator: ","`,
  `zero_sign: true`, `page`.
- **Product.** `language` (from `Language`), `producer` (from the first `Data`), `title`.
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
    or `origintime`; `WriteAsUtc` gives `tz: "UTC"`; a `Language` other than the product's
    gives `language`. The literal parts are part of the `format`. The qdpress time code is
    translated by `DaliTranslateTimeCode` (`Wwww` → `%~A`, `Ww` → `%~a`, `D.M.` → `%-d.%-m.`,
    `H:mm` → `%-H:%M`, `Nnnn` → `%~B`, backslash literals, `UpperCase` → `%^A`), a format mask
    (no `Format`, e.g. the default `Ww HH`) by `DaliTranslateTimeMask`. Tokens Dali cannot
    reproduce are report notes: `Tttt` (relative day word, the weekday is used), three letter
    weekdays and Finnish months, two letter English weekdays, the weekday number `I`, two times
    with different days in one text, a sub time text in another language.
  - A paragraph text (`ParagraphBorders`, margins) or a text from a file (`File`) becomes a
    `textblock`: `width` from the margins, `line_height` from `LineFeed` (default 1.2 x size),
    first baseline half a line below the top margin (`SetFirstText`); a `File` text becomes
    `source: <file name>` (and a `text` line in the asset manifest for `press.texts`), other
    texts are inline `text`. Justification (qdpress justifies paragraphs unless
    `NoJustification`; the textblock is ragged), indent, header fonts of text files, `AreaPath`
    shapes and continued paragraphs are report notes.
- **Images.** A `#SubImage` (and every image made by `NewFileMoving`) becomes an `image` layer:
  the EPS `%%BoundingBox` mapped like `WriteEPSConcat` (product scale, then
  `InitialScalingPoints` → `CurrentScalingPoints`, `PlaceMove`, `Scale`), per-axis `width` and
  `height`, `Rotate` as `rotate` (sign flipped, the corner rotated about the rotating point),
  `Clip`/`PlottingAndClipping` as `clip: {x, y, width, height}` (the image clip of the WMS
  plugin). A `#FixedSymbol` maps the symbol's `%%BoundingBox` (`.ai`) through its definition box
  (`symbolikoko.txt` or `Scale`) onto the scaled place +- size/2 (`WritePSConcat`). A
  `Background` is its EPS through the product scale. Symbols are named
  `converted/<product>/<file>` (EPS in the product's cnf directory), `converted/partials/<file>`
  (EPS elsewhere: generated partials), `converted/symbols/<symbol set>/<name>` (fixed symbols).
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
| kind | `eps` (product artwork in the cnf directory), `partial` (EPS generated elsewhere), `ai` (fixed symbol), `text` (text file of a `textblock`) |
| symbol | The Dali symbol name the layer uses (`press.texts` name for `text`) |
| source | The file read (UTF-8) |
| viewbox | `llx lly urx ury`: the `%%BoundingBox` the layer was positioned with; the viewBox of the converted SVG must cover exactly this box, its origin being the EPS point `(llx, ury)` (as `eps2img`/`ai2svg` do). Empty when the file was not found (the report says so). |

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

Limitations of this version: the preprocessor still resolves `#if` blocks for the current day,
season switches and weekday, so the output depends on the run day; directives become Dali
conditions in a later task.

## Mapping tables

`data/converter/` (installed to `/usr/share/smartmet/press/converter`; the converter uses
`press::converterpath` if set, else `data/converter` next to the `qdpress` executable, else the
installed directory):

- `producers.json`: `prefixes` (`/smartmet/data/` and the local snapshot prefix) and `producers`
  (directory relative to a prefix, lower case, no trailing slash → Dali producer).
- `aliases.json`: generated from the `ConvertDefText` functions (string literals in
  `NFmiString("...")` and in `== "..."` comparisons, commented out functions skipped) with
  `data/converter/make_aliases.py source data/converter/aliases.json`; regenerate it when keywords
  change.
- `fonts.json`: PostScript font name → `{family, weight, style}` (CSS).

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
the qdpress configuration of the press tree with `outpath`, `logpath`, `tmppath` and `symbolcachepath`
pointed to scratch directories.

## Tests

`make test` builds qdpress and runs the Boost.Test unit tests in `test/`: JSON escaping and
ISO-8859-1 to UTF-8 (`DaliJsonTest`), the page transform, the producer table with both path
prefixes, the alias table and the keyword scanner (`DaliWriterTest`), the time format translator
table, the format masks, the text baseline, PostScript text decoding, colours, the font table and
that every handled keyword exists (`DaliTextTest`).

## Golden check

`golden_check.py <product>.json <product>.assets.txt
<qdpress EPS> --log <lehti.log>` compares the converted texts, time texts and images with the EPS
qdpress writes for the same definition, data and day (run both at the same time: products with
`RelativeHours` depend on the wall clock): every text must be drawn at the same page point and
every image must cover the same page rectangle within 0.5 pt. Time texts of segment times that
qdpress drops because the data lacks the time are listed as skipped when the log says so.
