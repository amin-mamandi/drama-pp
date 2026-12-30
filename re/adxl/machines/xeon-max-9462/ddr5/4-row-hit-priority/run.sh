#!/usr/bin/env bash
# Build this test, run it on DDR5 and plot it. No root needed. Data goes to logs/.
#   OUT=run2 ./run.sh    write the data to logs/run2/ instead, no plot
# The code and plot.py are in ../../hbm2e/4-row-hit-priority/.
cd "$(dirname "${BASH_SOURCE[0]}")"
export MEM=ddr5
exec ../../hbm2e/common/run.sh 4
