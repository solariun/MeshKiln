#!/bin/sh
# Downloads the engine's weights and checks each against the checksum its host publishes.
# Usage: get-models.sh [q8|q4|f16] [FOLDER] [NAME...]     Run it again to resume.
# With CHECK=1 files that are here are compared with what is published now, and replaced if they differ.
set -eu
kind=${1:-q8}; dir=${2:-models}
[ $# -gt 2 ] && shift 2 || set -- ss_flow ss_dec dinov3 birefnet shape_flow_512 shape_flow_1024 shape_dec tex_flow_512 tex_flow_1024 tex_dec
case $kind in q8|q4) sub=$kind/ ;; f16) sub= ;; *) echo "Weights are q8, q4 or f16, not $kind" >&2; exit 2 ;; esac
base=https://huggingface.co/ilintar/trellis2-gguf/resolve/main/$sub
sum() { if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }
published() {
  p=$(curl -fsSI "$1" | tr -d '\r"' | awk 'tolower($1)=="x-linked-etag:"{print $2; exit}')
  if [ -z "$p" ]; then p=$(curl -fsSI --max-redirs 0 "$1" 2>/dev/null | tr -d '\r"' | awk 'tolower($1)=="x-linked-etag:"{print $2; exit}' || true); fi
  echo "$p"
}
mkdir -p "$dir"
for n in "$@"; do
  f=$dir/$n.gguf
  want=""
  if [ -s "$f" ]; then
    [ "${CHECK:-0}" = 1 ] || { echo "$n: here already"; continue; }
    want=$(published "$base$n.gguf")
    [ -n "$want" ] || { echo "$n: here already; nothing published to compare it with"; continue; }
    [ "$(sum "$f")" != "$want" ] || { echo "$n: up to date"; continue; }
    echo "$n: a newer one is published"
    rm -f "$f.part"
  fi
  echo "$n: downloading"
  [ -n "$want" ] || want=$(published "$base$n.gguf")
  # A broken connection is taken up where it stopped; curl's own --retry gives up on some of them.
  try=1
  until curl -fL --retry 5 -C - --progress-bar -o "$f.part" "$base$n.gguf"; do
    [ "$try" -lt "${TRIES:-8}" ] || { echo "$n: the download keeps failing. Run this again later; it goes on where it stopped." >&2; exit 1; }
    echo "$n: the connection broke; going on (try $((try += 1)))"; sleep "${PAUSE:-5}"
  done
  if [ -n "$want" ] && [ "$(sum "$f.part")" != "$want" ]; then
    echo "$n: the checksum does not match; delete $f.part and try again" >&2; exit 1
  fi
  [ -n "$want" ] && echo "$n: checksum matches" || echo "$n: no checksum was published"
  mv "$f.part" "$f"
done
echo "Weights ($kind) are in $dir"
