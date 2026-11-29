#!/usr/bin/env bash
#
# Builds the JRX SD card package from a build directory:
#   dist/JRX-<version>/          files to copy to the SD card root
#     FIRMWARE/JRX_<version>.bin  firmware for the Flash Utility
#     APPS/*.ppma, *.ppmp         receive-only external apps (match this firmware)
#     FONTS/JFONT12.BIN           Japanese font
#     FREQMAN/JRX_*.TXT           Japanese preset memories
#   dist/JRX-<version>.zip
#
# Usage: make_package.sh <build dir> <version>

set -euo pipefail

BUILD=$(cd "$1" && pwd)
VERSION=$2
SRC=$(cd "$(dirname "$0")/../.." && pwd)  # firmware/
OUT="$BUILD/dist/JRX-$VERSION"

rm -rf "$OUT" "$BUILD/dist/JRX-$VERSION.zip"
mkdir -p "$OUT/FIRMWARE" "$OUT/APPS"

cp "$BUILD/firmware/portapack-mayhem-firmware.bin" "$OUT/FIRMWARE/JRX_$VERSION.bin"

# External apps: leave out everything that transmits.
skip=" remote "
for main in "$SRC"/application/external/*/main.cpp; do
    app=$(basename "$(dirname "$main")")
    if grep -q "app_location_t::TX\b\|app_location_t::TRX\b" "$main"; then
        skip+="$app "
    fi
done
for f in "$BUILD"/firmware/application/*.ppma; do
    name=$(basename "$f" .ppma)
    if [[ "$skip" == *" $name "* ]]; then
        continue
    fi
    cp "$f" "$OUT/APPS/"
done
cp "$BUILD"/firmware/standalone/*/*.ppmp "$OUT/APPS/" 2>/dev/null || true

cp -r "$BUILD/jrx_sdcard/." "$OUT/"

(cd "$BUILD/dist" && zip -qr "JRX-$VERSION.zip" "JRX-$VERSION")
echo "package: $BUILD/dist/JRX-$VERSION.zip"
echo "apps: $(ls "$OUT/APPS" | wc -l), skipped (TX): $(echo $skip | wc -w)"
