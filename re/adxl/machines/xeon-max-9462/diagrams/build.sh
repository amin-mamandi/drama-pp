#!/usr/bin/env bash
# Build the diagrams (needs pdflatex with TikZ). The mesh comes from ../cha-map/logs/tiles.csv.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
tmp=$(mktemp -d)
trap 'rm -rf "${tmp:?}"' EXIT
awk -F, 'NR > 1 { split("ca cb cc cd", k, " "); printf "%s%s/%s/%s/%s/%s", (NR > 2 ? "," : "\\def\\tiles{"), $1, ($2 == "" ? "x" : $2), $4, $5, k[$3 + 1] }
         END { print "}" }' ../cha-map/logs/tiles.csv > "$tmp/tiles.tex"
cp ./*.tex "$tmp/"
pids=()
for f in *.tex; do
    [ "$f" != style.tex ] || continue
    (cd "$tmp" && pdflatex -interaction=nonstopmode -halt-on-error "$f" > "$f.out" 2>&1 || { grep -A 4 '^!' "$f.out" >&2; exit 1; }) & pids+=($!)
done
for p in "${pids[@]}"; do wait "$p"; done
cp "$tmp"/*.pdf .
