#!/usr/bin/env bash
# Run a command and count partial writes, underfill reads and RFOs while it runs.
# Used by run.sh in this directory. PASS=writes counts on the CHAs and the cores, which
# the tests do not use, so it does not disturb them. PASS=underfill counts on the memory
# controllers. It shares their counters with the test, so the test's own numbers from
# that pass are less exact and are not kept.
prog=$(basename "${@: -1}")
if [ "$PASS" = writes ]; then
    exec perf stat -x, -o "counters-$prog-cores.csv" -e cpu/event=0x21,umask=0x4/u \
         perf stat -x, -a -o "counters-$prog-cha.csv" -e unc_cha_imc_writes_count.full,unc_cha_imc_writes_count.partial "$@"
else
    ev=""
    for m in 0xc3 0xcc 0xf0; do ev+=" -e $UNIT/event=0x05,umask=$m/"; done
    exec perf stat -x, -a -o "counters-$prog-dram.csv" $ev "$@"
fi
