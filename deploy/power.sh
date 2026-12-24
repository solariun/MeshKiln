#!/bin/sh
# Full speed: the processor's performance setting, and on AMD's Ryzen AI 300 the highest power
# AMD allows for it, 54 W. Installed as root's own copy and run by meshkiln-power.timer, because
# the firmware goes back to its own limits after a while. Usage: power.sh [RYZENADJ]
# SPDX-License-Identifier: MIT
sys=${MESHKILN_SYS:-/sys}; info=${MESHKILN_CPUINFO:-/proc/cpuinfo}; tool=${1:-}
for g in "$sys"/devices/system/cpu/cpu*/cpufreq/scaling_governor; do
  [ ! -w "$g" ] || [ "$(cat "$g")" = performance ] || echo performance > "$g" || true
done
if [ -x "$tool" ] && grep -qE 'Ryzen AI 9 (HX )?3[67][05]' "$info"; then
  "$tool" --stapm-limit=54000 --fast-limit=54000 --slow-limit=54000 --tctl-temp=95 > /dev/null || echo "the power limit could not be set"
fi
exit 0
