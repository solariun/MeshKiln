#!/bin/sh
# Downloads the engine's weights and checks each against the checksum its host publishes.
# Usage: get-models.sh [q8|q4|f16] [FOLDER] [NAME...]     Run it again to resume.
set -eu
kind=${1:-q8}; dir=${2:-models}
[ $# -gt 2 ] && shift 2 || set -- ss_flow ss_dec dinov3 birefnet shape_flow_512 shape_flow_1024 shape_dec tex_flow_512 tex_flow_1024 tex_dec
case $kind in q8|q4) sub=$kind/ ;; f16) sub= ;; *) echo "Weights are q8, q4 or f16, not $kind" >&2; exit 2 ;; esac
base=https://huggingface.co/ilintar/trellis2-gguf/resolve/main/$sub
sum() { if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }
mkdir -p "$dir"
for n in "$@"; do
  f=$dir/$n.gguf
  [ -s "$f" ] && { echo "$n: here already"; continue; }
  echo "$n: downloading"
  want=$(curl -fsSI "$base$n.gguf" | tr -d '\r"' | awk 'tolower($1)=="x-linked-etag:"{print $2; exit}')
  if [ -z "$want" ]; then want=$(curl -fsSI --max-redirs 0 "$base$n.gguf" 2>/dev/null | tr -d '\r"' | awk 'tolower($1)=="x-linked-etag:"{print $2; exit}' || true); fi
  curl -fL --retry 5 -C - --progress-bar -o "$f.part" "$base$n.gguf"
  if [ -n "$want" ] && [ "$(sum "$f.part")" != "$want" ]; then
    echo "$n: the checksum does not match; delete $f.part and try again" >&2; exit 1
  fi
  [ -n "$want" ] && echo "$n: checksum matches" || echo "$n: no checksum was published"
  mv "$f.part" "$f"
done
echo "Weights ($kind) are in $dir"
