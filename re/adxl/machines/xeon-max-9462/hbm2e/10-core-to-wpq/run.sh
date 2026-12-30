#!/usr/bin/env bash
# Build this test, run it on HBM2e and plot it. No root needed. Data goes to logs/.
#   OUT=run2 ./run.sh    write the data to logs/run2/ instead, no plot
cd "$(dirname "${BASH_SOURCE[0]}")"
exec ../common/run.sh 10
