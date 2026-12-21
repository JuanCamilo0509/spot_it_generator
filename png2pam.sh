#!/usr/bin/env bash
set -euo pipefail

SRC_DIR="${1:-png_images}"
DST_DIR="${2:-icons}"
CARDS_DIR="${3:-cards}"

if [ ! -d "$SRC_DIR" ]; then
    echo "Error: no existe la carpeta '$SRC_DIR'" >&2
    exit 1
fi

mkdir -p "$DST_DIR" "$CARDS_DIR"

find "$CARDS_DIR" -maxdepth 1 -type f -delete
find "$DST_DIR" -maxdepth 1 -type f -delete

shopt -s nullglob
files=("$SRC_DIR"/*.png "$SRC_DIR"/*.PNG)

if [ ${#files[@]} -eq 0 ]; then
    echo "No se encontraron archivos PNG en '$SRC_DIR'" >&2
    exit 0
fi

SIZE="${SIZE:-512}"

for f in "${files[@]}"; do
    base="$(basename "$f")"
    name="${base%.*}"
    out="$DST_DIR/${name}.pam"
    ffmpeg -loglevel error -y -i "$f" \
        -vf "scale=${SIZE}:${SIZE}:force_original_aspect_ratio=decrease:flags=lanczos,pad=${SIZE}:${SIZE}:(ow-iw)/2:(oh-ih)/2:color=0x00000000" \
        -pix_fmt rgba "$out"
    echo "$f -> $out"
done
