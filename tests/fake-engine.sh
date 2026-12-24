#!/bin/sh
# Stands in for trellis-cli and meshkiln-finish in tests: same output lines, a cube at once.
# MESHKILN_FAKE_SLEEP slows it down; a picture side named by --view is echoed to the log.
echo "args: $*"
dir=$(dirname "$0")
s=${MESHKILN_FAKE_SLEEP:-0}
case "$1" in
  --image)
    while [ $# -gt 0 ]; do [ "$1" = --output ] && out=$2; [ "$1" = --seed ] && seed=$2; [ "$1" = --steps ] && steps=$2; shift; done
    [ "$seed" = 13 ] && { echo "[trellis] failed: out of memory on MTL0" >&2; exit 1; }
    [ "$seed" = 14 ] && kill -SEGV $$
    echo "[1/6] preprocess"; echo "[2/6] DINOv3 conditioning"; echo "[3/6] sparse-structure flow + decode"
    i=0; while [ $i -le 12 ]; do echo "      [flow] [####] $i/12  1.0s"; sleep "$s"; i=$((i+1)); done
    echo "[4/7] shape SLAT flow (512)"; echo "[5/7] FlexiDualGrid"; echo "[7/7] write"
    echo x > "${out%.glb}.ply"; cp "$MESHKILN_FAKE_GLB" "$out"
    if [ -n "$MESHKILN_FAKE_TEX" ]; then cp "$MESHKILN_FAKE_TEX" "${out%.glb}_base.png"; fi ;;
  *) echo "[finish 1/4]"; cp "$MESHKILN_FAKE_GLB" "$2" ;;
esac
