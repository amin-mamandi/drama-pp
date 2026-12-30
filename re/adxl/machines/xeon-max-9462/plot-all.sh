#!/usr/bin/env bash
# Draw all plots of this machine again from the saved data. No measurements, a few seconds.
set -euo pipefail
cd "$(dirname "${BASH_SOURCE[0]}")"
export PYTHONDONTWRITEBYTECODE=1
adxl=../..
pids=()
run() { "$@" > /dev/null & pids+=($!); }
for d in hbm2e/[0-9]*-*/ ddr5/[0-9]*-*/ full-line-writes/hbm2e/[0-9]*-*/; do run "hbm2e/$(basename "$d")/plot.py" "$d"; done
run cha-map/plot.py
run full-line-writes/store-types/plot.py
run "$adxl/wpq_depth_plot.py" wpq-depth DDR5=40=ddr5/logs/wpq-depth.csv HBM2e=64=hbm2e/logs/wpq-depth.csv
run "$adxl/wpq_watermark_plot.py" hbm2e/logs/wpq-watermark-run2.csv hbm2e/wpq-watermark
run "$adxl/wpq_watermark_plot.py" ddr5/logs/wpq-watermark.csv ddr5/wpq-watermark 40 18 23
if [ -x diagrams/build.sh ]; then run diagrams/build.sh; fi
for p in "${pids[@]}"; do wait "$p"; done
echo "all plots drawn"
