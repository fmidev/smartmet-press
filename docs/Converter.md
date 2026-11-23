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
Directory <dir> is empty.`

## Outputs

| File | Contents |
|---|---|
| `<outdir>/<product>.json` | The Dali product (UTF-8, keys sorted, deterministic for the same definition, data and day). |
| `<outdir>/<product>.report.md` | What was not converted, see below. |
| `<outdir>/<product>.assets.txt` | Asset manifest (symbols, EPS images) for the asset batch; empty until images are converted. |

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
  applied as at write time), the top left corner of a `#SubImage` (`CurrentScalingPoints`).
  Segments without stations, `#Map`, `#FixedSymbolLocations` and `Background` are placed at the
  page origin. The inner `layers` stay empty until the object kinds are converted (later tasks).
- **Producers.** Every `Data` directory is mapped with `data/converter/producers.json`. Unmapped
  directories get the placeholder producer `unmapped:<dir>` and a report entry.

## The report

`<product>.report.md` lists

- the page summary and the totals (objects, unsupported keyword occurrences, unmapped data);
- the data directories and their producers;
- every page level keyword with its status: `handled` (converted or used for the coordinates),
  `ignored` (file naming and delivery: `Product`, `PressTimeStamp`, `ProductNameFormat`, ...),
  `unhandled` or `unknown` (not a qdpress keyword);
- every top level object with its line range, its `translate`, notes (no stations, images
  created by `NewFileMoving`, an object the parser did not create) and a table of the keywords
  in it (count, first lines, first source line);
- all unsupported keywords of the product with their counts, and the parser's error messages.

Keywords are found by scanning the preprocessed definition (`<tmppath>/<product>/<product>.pss`,
which qdpress writes; line numbers refer to it) with the alias table
`data/converter/aliases.json`. A token is a keyword candidate when it is the first token of a
line, starts with `#`, or is followed by `=`; quoted strings are skipped. The table maps every
Finnish and English alias (lower case) to its `Class::dEnum` values; the canonical keyword is the
enum names joined with `/` (on the page level only the product's own classes are used, e.g.
`Data` is `dDataFile`). End markers (`#End`, `#MapEnd`, `#...Loppu`) are syntax and not listed.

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
- `aliases.json`: generated from the `ConvertDefText` functions with
  `data/converter/make_aliases.py source data/converter/aliases.json`; regenerate it when keywords
  change.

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
prefixes, the alias table and the keyword scanner (`DaliWriterTest`).
