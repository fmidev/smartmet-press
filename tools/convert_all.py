#!/usr/bin/env python3
"""Convert a list of qdpress products with qdpress -J and write <outdir>/summary.md.

Usage:
  tools/convert_all.py --qdpress ./qdpress --conf press.conf --cnf <press>/cnf \
      --out <outdir> [--jobs 8] [--customers-root <dir>] <products.txt | product ...>

A products file has one product name per line (# starts a comment). Each product is converted
with  qdpress -c <conf> -p <p> -J <outdir> <cnf>/<p>/<p>.pre ; the output of each run goes to
<outdir>/logs/<p>.log. The summary lists every product with its counts from the
"dalipress-summary" line of <p>.report.md, the failed products with the reason, and the
unsupported keywords over all products.
"""
import argparse
import collections
import concurrent.futures
import json
import os
import re
import subprocess
import sys


def read_products(args):
    products = []
    for item in args.products:
        if os.path.isfile(item):
            for line in open(item, encoding="utf-8"):
                line = line.split("#", 1)[0].strip()
                if line:
                    products.append(line)
        else:
            products.append(item)
    return products


def convert(args, product):
    pre = os.path.join(args.cnf, product, product + ".pre")
    log = os.path.join(args.out, "logs", product + ".log")
    if not os.path.exists(pre):
        return product, 1, "no definition " + pre
    cmd = [args.qdpress, "-c", args.conf, "-p", product, "-J", args.out]
    if args.customers_root:
        cmd += ["-C", args.customers_root]
    cmd.append(pre)
    with open(log, "w", encoding="utf-8", errors="replace") as out:
        try:
            rc = subprocess.run(cmd, stdout=out, stderr=subprocess.STDOUT, timeout=args.timeout).returncode
        except subprocess.TimeoutExpired:
            return product, 1, "timeout after %d s" % args.timeout
    reason = ""
    if rc != 0:
        lines = open(log, encoding="utf-8", errors="replace").read().splitlines()
        errors = [l for l in lines if "rror" in l]
        reason = (errors[-1] if errors else (lines[-1] if lines else "exit code %d" % rc)).strip()
    elif not os.path.exists(os.path.join(args.out, product + ".report.md")):
        rc, reason = 1, "no JSON written"
    return product, rc, reason


def summary_of(args, product):
    report = os.path.join(args.out, product + ".report.md")
    for line in open(report, encoding="utf-8"):
        m = re.match(r"<!-- dalipress-summary (.*) -->", line)
        if m:
            return json.loads(m.group(1))
    return None


def main():
    p = argparse.ArgumentParser()
    p.add_argument("--qdpress", required=True)
    p.add_argument("--conf", required=True)
    p.add_argument("--cnf", required=True)
    p.add_argument("--out", required=True)
    p.add_argument("--jobs", type=int, default=4)
    p.add_argument("--timeout", type=int, default=600)
    p.add_argument("--customers-root", default="",
                   help="write the products into <root>/<customer>/ (qdpress -C)")
    p.add_argument("products", nargs="+")
    args = p.parse_args()
    args.qdpress = os.path.abspath(args.qdpress)
    args.out = os.path.abspath(args.out)
    os.makedirs(os.path.join(args.out, "logs"), exist_ok=True)

    products = read_products(args)
    with concurrent.futures.ThreadPoolExecutor(max_workers=args.jobs) as pool:
        results = list(pool.map(lambda prod: convert(args, prod), products))

    rows, failed = [], []
    keywords = collections.Counter()
    keyword_products = collections.Counter()
    for product, rc, reason in results:
        if rc != 0:
            failed.append((product, reason))
            continue
        s = summary_of(args, product)
        if s is None:
            failed.append((product, "report without a summary line"))
            continue
        rows.append(s)
        for k, n in s["keywords"].items():
            keywords[k] += n
            keyword_products[k] += 1

    rows.sort(key=lambda s: (s["unsupported"], s["product"]))
    out = []
    out.append("# qdpress -J conversion summary\n")
    out.append("Products: %d, converted: %d, failed: %d.\n" % (len(products), len(rows), len(failed)))
    out.append("Unsupported = keyword occurrences the converter does not handle yet (see each "
               "`<product>.report.md`).\n")
    out.append("Totals: %d top level objects, %d converted layers, %d unsupported keyword occurrences.\n"
               % (sum(s["objects"] for s in rows), sum(s.get("layers", 0) for s in rows),
                  sum(s["unsupported"] for s in rows)))
    out.append("| Product | Objects | Layers | Unsupported | Distinct | Unmapped producers | "
               "Objects not created |")
    out.append("|---|---|---|---|---|---|---|")
    for s in rows:
        out.append("| %s | %d | %d | %d | %d | %d | %d |" % (
            s["product"], s["objects"], s.get("layers", 0), s["unsupported"], s["distinct"],
            s["unmapped"], s["unknown_objects"]))
    out.append("")
    out.append("## Failed\n")
    if failed:
        for product, reason in failed:
            out.append("- %s: %s" % (product, reason))
    else:
        out.append("None.")
    out.append("")
    out.append("## Server requirements\n")
    out.append("What the server needs for the converted products (from the \"Server requirements\" "
               "section of each report): the querydata producers and the `press.texts` sources of "
               "the WMS plugin configuration (a missing text source fails the product with "
               "\"Textblock layer: unknown source\").\n")
    texts = collections.defaultdict(list)
    producers = collections.defaultdict(list)
    for s in rows:
        for t in s.get("texts", []):
            texts[t].append(s["product"])
        for prod in s.get("producers", []):
            producers[prod].append(s["product"])
    out.append("| Text source | Products |")
    out.append("|---|---|")
    for t in sorted(texts):
        out.append("| %s | %s |" % (t, ", ".join(sorted(texts[t]))))
    out.append("")
    out.append("| Producer | Products |")
    out.append("|---|---|")
    for prod in sorted(producers):
        out.append("| %s | %d: %s |" % (prod, len(producers[prod]),
                                        ", ".join(sorted(producers[prod]))))
    out.append("")
    out.append("## Unsupported keywords over all products\n")
    out.append("| Canonical keyword | Occurrences | Products |")
    out.append("|---|---|---|")
    for k, n in sorted(keywords.items(), key=lambda kv: (-kv[1], kv[0])):
        out.append("| %s | %d | %d |" % (k, n, keyword_products[k]))
    out.append("")
    with open(os.path.join(args.out, "summary.md"), "w", encoding="utf-8") as f:
        f.write("\n".join(out))
    print("converted %d, failed %d; %s" % (len(rows), len(failed), os.path.join(args.out, "summary.md")))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
