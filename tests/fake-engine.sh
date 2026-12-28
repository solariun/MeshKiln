#!/bin/sh
# Stands in for trellis-cli, meshkiln-finish and sd-cli (which draws) in tests: same output lines, a cube at once.
# MESHKILN_FAKE_SLEEP slows it down, MESHKILN_FAKE_FINISH the finishing; a picture side named by --view is echoed to the log.
echo "args: $*"
dir=$(dirname "$0")
s=${MESHKILN_FAKE_SLEEP:-0}
case "$* " in *" --listen-ip "*)
    case "$*" in *"${MESHKILN_FAKE_FALL:-no such copy}"*) echo "out of memory"; exit 1 ;; esac   # a copy of the model that finds no room
    echo up; exec sleep 100 ;; esac   # sd-server; the test itself answers on its socket
case "$1 $3" in
  --subject*) echo "[subject] cut out"; shift 4; while [ $# -gt 1 ]; do cp "$1" "$2"; shift 2; done; exit 0 ;;
  --sheet*) cp "$MESHKILN_FAKE_PNG" "$3"; exit 0 ;;   # meshkiln-split
  *" --most")
    echo "[split 1/5] find the parts"; sleep "$s"; echo "[split 3/5] place the pins"
    [ "$4" = 16 ] && { echo "[split] The surface is not closed, so it cannot be cut." >&2; exit 3; }
    for f in 01 02 pins assembled; do cp "$1" "$2/$f.stl"; done
    echo '{"parts":[{"n":1,"size":[50,50,40],"glue":false,"joints":[]},{"n":2,"size":[50,50,60],"glue":false,"joints":[{"to":1,"pins":1,"width":5,"long":9}]}],"pins":[{"width":5,"long":9,"need":1,"made":2}]}' > "$2/parts.json"; exit 0 ;;
esac
case "$1" in
  --image)
    while [ $# -gt 0 ]; do [ "$1" = --output ] && out=$2; [ "$1" = --seed ] && seed=$2; [ "$1" = --steps ] && steps=$2; [ "$1" = --model ] && model=$2; shift; done
    [ "$seed" = 13 ] && { echo "[trellis] failed: out of memory on MTL0" >&2; exit 1; }
    [ "$seed" = 14 ] && kill -SEGV $$
    if [ "${model:-}" = direct3d ]; then   # writes no PLY
      echo "[d3d 1/4] preprocess"; echo "[d3d 2/4] generate Stage-1"; echo "      [flow] [####] 12/12  1.0s"; echo "[d3d 3/4] cascade"
      i=1; while [ $i -le 10 ]; do echo "      [d3d 512] step  $i/10  t=0.5  1.0s"; sleep "$s"; i=$((i+1)); done
      echo "[d3d 4/4] write clay mesh"; cp "$MESHKILN_FAKE_GLB" "$out"; exit 0
    fi
    echo "rough: ${MESHKILN_ROUGH_STEPS:-}"; echo "turns: ${MESHKILN_VIEW_TURNS:-}"
    echo "[1/6] preprocess"; echo "[2/6] DINOv3 conditioning"; echo "[3/6] sparse-structure flow + decode"
    i=0; while [ $i -le 12 ]; do echo "      [flow] [####] $i/12  1.0s"; sleep "$s"; i=$((i+1)); done
    echo "[4/7] shape SLAT flow (512)"; echo "[5/7] FlexiDualGrid"; echo "[7/7] write"
    echo x > "${out%.glb}.ply"; cp "$MESHKILN_FAKE_GLB" "$out"
    if [ -n "$MESHKILN_FAKE_TEX" ]; then cp "$MESHKILN_FAKE_TEX" "${out%.glb}_base.png"; fi ;;
  --diffusion-model)
    while [ $# -gt 0 ]; do [ "$1" = -o ] && out=$2; [ "$1" = -p ] && prompt=$2; [ "$1" = --steps ] && steps=$2; shift; done
    echo "  |####| 5/10 - 2.00GB/s"
    [ "${prompt:-}" = "break it" ] && { echo "[ERROR] out of memory"; exit 1; }
    echo "[INFO ] sampling started: method=euler, steps=$steps"
    echo "  |####| 5/10 - 2.00GB/s"
    i=1; while [ $i -le "$steps" ]; do echo "  |===>  | $i/$steps - 1.00s/it"; sleep "$s"; i=$((i+1)); done
    # A chip that hung leaves colors where a grey statue should be: once, or every time.
    case "${prompt:-}" in *"hang once"*) [ -e "$out.hung" ] || { : > "$out.hung"; cp "$MESHKILN_FAKE_LOUD" "$out"; exit 0; } ;; *"hang always"*) cp "$MESHKILN_FAKE_LOUD" "$out"; exit 0 ;; esac
    # A statue that runs out of its picture: at the first try, or at every try.
    case "${prompt:-}" in
      *"cut always"*) cp "$MESHKILN_FAKE_CUT" "$out"; exit 0 ;;
      *"cut once"*) case "${prompt:-}" in "Zoom out a little."*) cp "$MESHKILN_FAKE_WHOLE" "$out"; exit 0 ;; *) cp "$MESHKILN_FAKE_CUT" "$out"; exit 0 ;; esac ;;
      *"cut and lost"*) case "${prompt:-}" in "Zoom out a little."*) cp "$MESHKILN_FAKE_LOST" "$out"; exit 0 ;; *) cp "$MESHKILN_FAKE_CUT" "$out"; exit 0 ;; esac ;;
    esac
    # Another side of a statue is another picture, unless the test asks for the front once more: at the first try, or always.
    case "${prompt:-}" in
      *"copy always"*) ;;
      *"Turn the sculpture around"*|*"Show the same sculpture from"*) case "${prompt:-}" in "Turn the sculpture around"*|*"copy once"*"Turn the sculpture around"*) again=1 ;; *) again=0 ;; esac
        case "${prompt:-}" in *"copy once"*) [ "$again" = 1 ] && [ -n "${MESHKILN_FAKE_SIDE:-}" ] && { cp "$MESHKILN_FAKE_SIDE" "$out"; exit 0; } ;; *) [ -n "${MESHKILN_FAKE_SIDE:-}" ] && { cp "$MESHKILN_FAKE_SIDE" "$out"; exit 0; } ;; esac ;;
    esac
    cp "$MESHKILN_FAKE_PNG" "$out" ;;
  *) echo "[finish 1/4]"; sleep "${MESHKILN_FAKE_FINISH:-0}"; cp "$MESHKILN_FAKE_GLB" "$2" ;;
esac
