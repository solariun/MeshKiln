#!/bin/sh
# Downloads the engine's weights and checks each against the checksum its host publishes.
# Usage: get-models.sh [q8|q4|f16|direct3d|pixal3d|qwen-image|qwen-turbo|qwen-image-full|qwen-turbo-full|flux2-klein|flux3-klein] [FOLDER] [NAME...]     Run it again to resume.
# direct3d and pixal3d are other AI models; put them into the folder of the type in use, beside its files.
# qwen-image, qwen-turbo, flux2-klein and flux3-klein draw pictures from words; they go into a folder of their own, models-image.
# qwen-image-full and qwen-turbo-full are the same two models at full precision (F16), for a graphics chip with much memory.
# With CHECK=1 files that are here are compared with what is published now, and replaced if they differ.
set -eu
kind=${1:-q8}; dir=${2:-models}
hub=https://huggingface.co
case $kind in
  direct3d) all="dinov3_vithplus d3dv3_512 d3dv3_1024 d3dv3_1536 shape_enc" ;;
  pixal3d)  all="pixal3d_ss_flow pixal3d_shape_flow_512 pixal3d_shape_flow_1024 pixal3d_tex_flow_1024 pixal3d_naf" ;;
  qwen-image)  all="qwen_image_2.1-Q8_0.gguf Qwen3VL-8B-Instruct-Q4_K_M.gguf mmproj-Qwen3VL-8B-Instruct-F16.gguf qwen_image_2.1_vae_bf16.safetensors" ;;
  qwen-turbo)  all="qwen-image-2.1-turbo-Q8_0.gguf Qwen3VL-8B-Instruct-Q4_K_M.gguf mmproj-Qwen3VL-8B-Instruct-F16.gguf qwen_image_2.1_vae_bf16.safetensors" ;;
  qwen-image-full) all="qwen-image-2.1-F16.gguf Qwen3VL-8B-Instruct-Q8_0.gguf mmproj-Qwen3VL-8B-Instruct-F16.gguf qwen_image_2.1_vae_bf16.safetensors" ;;
  qwen-turbo-full) all="qwen-image-2.1-turbo-F16.gguf Qwen3VL-8B-Instruct-Q8_0.gguf mmproj-Qwen3VL-8B-Instruct-F16.gguf qwen_image_2.1_vae_bf16.safetensors" ;;
  flux2-klein) all="flux-2-klein-4b-Q8_0.gguf Qwen3-4B-Q8_0.gguf flux2-vae.safetensors" ;;
  flux3-klein) all="flux3-image-klein-Q8_0.gguf Qwen3VL-4B-Instruct-Q8_0.gguf flux2-vae.safetensors" ;;   # its licence: not for commercial use
  *)        all="ss_flow ss_dec dinov3 birefnet shape_flow_512 shape_flow_1024 shape_dec tex_flow_512 tex_flow_1024 tex_dec" ;;
esac
if [ $# -gt 2 ]; then shift 2; else set -- $all; fi
case $kind in q8|q4) sub=$kind/ ;; f16|direct3d|pixal3d|qwen-image|qwen-turbo|qwen-image-full|qwen-turbo-full|flux2-klein|flux3-klein) sub= ;; *) echo "Weights are q8, q4, f16, direct3d, pixal3d, qwen-image, qwen-turbo, qwen-image-full, qwen-turbo-full, flux2-klein or flux3-klein, not $kind" >&2; exit 2 ;; esac
sum() { if command -v sha256sum >/dev/null; then sha256sum "$1"; else shasum -a 256 "$1"; fi | cut -d' ' -f1; }
published() {
  p=$(curl -fsSI "$1" | tr -d '\r"' | awk 'tolower($1)=="x-linked-etag:"{print $2; exit}')
  if [ -z "$p" ]; then p=$(curl -fsSI --max-redirs 0 "$1" 2>/dev/null | tr -d '\r"' | awk 'tolower($1)=="x-linked-etag:"{print $2; exit}' || true); fi
  echo "$p"
}
mkdir -p "$dir"
for n in "$@"; do
  file=$n.gguf; at=   # picture models' names carry their ending
  case $n in *.gguf|*.safetensors) file=$n ;; esac
  f=$dir/$file
  case $n in   # the other models' files are published elsewhere
    qwen_image_2.1-*) repo=leejet/Qwen-Image-2.1-GGUF ;;
    qwen-image-2.1-turbo-*) repo=unsloth/Qwen-Image-2.1-Turbo-GGUF ;;
    qwen-image-2.1-F16*) repo=unsloth/Qwen-Image-2.1-GGUF ;;
    qwen_image_2.1_vae*) repo=Comfy-Org/Qwen-Image-2.1; at=vae/ ;;
    *Qwen3VL-8B-*) repo=Qwen/Qwen3-VL-8B-Instruct-GGUF ;;
    flux-2-klein-4b-*) repo=leejet/FLUX.2-klein-4B-GGUF ;;
    Qwen3-4B-*) repo=unsloth/Qwen3-4B-GGUF ;;
    flux3-image-klein*) repo=leejet/flux-3-image-klein-GGUF ;;
    Qwen3VL-4B*) repo=Qwen/Qwen3-VL-4B-Instruct-GGUF ;;
    flux2-vae*) repo=Comfy-Org/flux2-klein-4B; at=split_files/vae/ ;;
    d3dv3_*|dinov3_vithplus) repo=ilintar/direct3d-v3-gguf ;;
    pixal3d_*) repo=vegax87/Pixal3D ;;
    *) repo=ilintar/trellis2-gguf ;;
  esac
  base=$hub/$repo/resolve/main/$sub$at
  want=""
  if [ -s "$f" ]; then
    [ "${CHECK:-0}" = 1 ] || { echo "$n: here already"; continue; }
    want=$(published "$base$file")
    [ -n "$want" ] || { echo "$n: here already; nothing published to compare it with"; continue; }
    [ "$(sum "$f")" != "$want" ] || { echo "$n: up to date"; continue; }
    echo "$n: a newer one is published"
    rm -f "$f.part"
  fi
  echo "$n: downloading"
  [ -n "$want" ] || want=$(published "$base$file")
  # A broken connection is taken up where it stopped; curl's own --retry gives up on some of them.
  try=1
  until curl -fL --retry 5 -C - --progress-bar -o "$f.part" "$base$file"; do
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
