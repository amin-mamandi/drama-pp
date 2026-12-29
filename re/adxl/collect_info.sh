#!/usr/bin/env bash
#
# Save everything needed to interpret DRAM mapping results on this machine later:
# CPU, NUMA, DIMM, BIOS and kernel details, hugepages, physical memory layout,
# and the BIOS address translation of every NUMA node when ADXL is available.
#
#   sudo ./collect_info.sh [-o DIR] [-n]
#
#   -o DIR   output directory (default: machines/<cpu>/logs/<date-time>)
#   -n       do not load the adxl_xlate module; skip the ADXL part
#
# Serial numbers, UUIDs, asset tags and the host name are left out.

set -uo pipefail

here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
out=""
use_adxl=1

while getopts "o:nh" opt; do
    case $opt in
        o) out=$OPTARG; custom_out=1 ;;
        n) use_adxl=0 ;;
        h) sed -n '3,12s/^# \{0,1\}//p' "${BASH_SOURCE[0]}"; exit 0 ;;
        *) exit 2 ;;
    esac
done

if [ "$(id -u)" -ne 0 ]; then
    echo "error: run as root: sudo $0" >&2
    exit 2
fi

cpu=$(sed -n 's/^model name[^:]*: *//p' /proc/cpuinfo | head -n 1)
slug=$(echo "${cpu:-unknown-cpu}" | sed -E 's/\((R|TM)\)//g; s/ (CPU|Processor)//g; s/@.*//' |
       tr '[:upper:]' '[:lower:]' | sed -E 's/^intel //; s/[^a-z0-9]+/-/g; s/^-|-$//g')
[ -n "$out" ] || out="$here/machines/$slug/logs/$(date +%Y-%m-%d-%H%M%S)"
mkdir -p "$out" || exit 2

# save NAME COMMAND...: store the output of a command; keep going if it fails.
save() {
    local name=$1 rc
    shift
    { echo "# $*"; "$@"; } > "$out/$name.txt" 2>&1
    rc=$?
    if [ "$rc" -eq 0 ]; then echo "  ok      $name"; else echo "  FAILED  $name (exit $rc)"; fi
}

dmi() {
    dmidecode -t bios -t baseboard -t processor -t memory |
        grep -viE 'serial number|asset tag|uuid|^[[:space:]]*ID:'
}

kernel() {
    uname -srvm
    sed -E 's/(root|resume|cryptdevice|ip|nfsroot)=[^ ]*/\1=<removed>/g' /proc/cmdline
    grep -E 'ACPI_ADXL|EDAC_(SKX|I10NM|DEBUG)' "/boot/config-$(uname -r)"
    lsmod | grep -iE 'edac|adxl' || echo "no EDAC or ADXL modules loaded"
}

hugepages() {
    grep -H . /sys/devices/system/node/node*/hugepages/*/{nr,free}_hugepages
    cat /sys/kernel/mm/transparent_hugepage/enabled
}

# Physical address range of every NUMA node, from its memory blocks.
node_ranges() {
    local size node blocks first last
    size=$((16#$(cat /sys/devices/system/memory/block_size_bytes)))
    for node in /sys/devices/system/node/node[0-9]*; do
        blocks=$(find "$node" -maxdepth 1 -name 'memory[0-9]*' -printf '%f\n' | sed 's/memory//' | sort -n)
        [ -n "$blocks" ] || continue
        first=$(echo "$blocks" | head -n 1)
        last=$(echo "$blocks" | tail -n 1)
        printf '%s: 0x%x-0x%x, %d blocks of %d MiB\n' "${node##*/}" \
            $((first * size)) $(((last + 1) * size - 1)) "$(echo "$blocks" | wc -l)" $((size >> 20))
    done
}

edac() {
    local dimm attr
    for dimm in /sys/devices/system/edac/mc/mc*/dimm*; do
        [ -d "$dimm" ] || continue
        printf '%s' "${dimm#/sys/devices/system/edac/mc/}"
        for attr in dimm_label size dimm_mem_type dimm_dev_type dimm_edac_mode dimm_location; do
            printf ' | %s' "$(tr -d '\n' < "$dimm/$attr" 2>/dev/null)"
        done
        echo
    done
}

frequency() {
    grep -H . /sys/devices/system/cpu/cpu0/cpufreq/{scaling_driver,scaling_governor,scaling_min_freq,scaling_max_freq} \
        /sys/devices/system/cpu/intel_pstate/no_turbo 2>/dev/null
    return 0
}

adxl_present() {
    grep -H ADXL /sys/bus/acpi/devices/*/path || echo "this BIOS does not provide ADXL"
}

echo "Saving to $out"
save cpu            lscpu
save cpu-cache      lscpu -C
save microcode      grep -m 1 microcode /proc/cpuinfo
save frequency      frequency
save numa           numactl -H
save node-ranges    node_ranges
save iomem          cat /proc/iomem
save meminfo        cat /proc/meminfo
save buddyinfo      cat /proc/buddyinfo
save hugepages      hugepages
save dmi            dmi
save edac           edac
save kernel         kernel
save adxl-present   adxl_present
[ -x "$here/../measure" ] && save measure-detect "$here/../measure" -M

if [ "$use_adxl" -eq 1 ]; then
    loaded=0
    if [ ! -e /proc/adxl_xlate ]; then
        if [ -f "$here/build/adxl_xlate.ko" ]; then
            insmod "$here/build/adxl_xlate.ko" && loaded=1
        else
            echo "  skipped ADXL: adxl_xlate.ko is not built (run make first)"
        fi
    fi
    if [ -e /proc/adxl_xlate ]; then
        for path in /sys/devices/system/node/node[0-9]*; do
            node=${path##*/node}
            compgen -G "$path/memory[0-9]*" > /dev/null || continue
            save "adxl-node$node" python3 -I "$here/adxl_check.py" -N "$node" -s "$out/adxl-node$node.csv.gz"
        done
    fi
    [ "$loaded" -eq 1 ] && rmmod adxl_xlate
fi

# Give the files back to the user who called sudo.
if [ -n "${SUDO_UID:-}" ]; then
    chown -R "$SUDO_UID:${SUDO_GID:-$SUDO_UID}" "$out"
    parent=$(dirname "$out")
    if [ -z "${custom_out:-}" ] && [ "$(stat -c %u "$parent")" -eq 0 ]; then
        chown "$SUDO_UID:${SUDO_GID:-$SUDO_UID}" "$parent" "$(dirname "$parent")"
    fi
fi
echo "Done."
