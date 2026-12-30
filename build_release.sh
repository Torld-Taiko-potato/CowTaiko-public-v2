#!/bin/bash

# CowTaiko Release Build Script
# Builds the project in Release mode, copies the executable to root and regenerates
# Skins/*/checksums.sha256.
#
#   ./build_release.sh [--bgfx] [--clean] [--clean-deps]
#     --bgfx        use the bgfx graphics backend instead of raylib
#     --clean       delete build/ first and configure from scratch (downloads are kept)
#     --clean-deps  like --clean, and download every dependency again (.cmake-deps/)
#
# Reruns reuse build/ and .cmake-deps/ and rebuild only what changed. COWTAIKO_STATIC_DEPS and
# COWTAIKO_FFMPEG_PREFIX are passed on.

set -e  # Exit on error

source "$(dirname "$0")/tools/build-common.sh"
yd_parse_args "--bgfx --clean --clean-deps" "$@"

echo "Building CowTaiko (Release, $yd_backend)..."
echo ""

yd_configure Release -DCOWTAIKO_GFX_BACKEND="$yd_backend" \
  -DCOWTAIKO_STATIC_DEPS="${COWTAIKO_STATIC_DEPS:-OFF}" \
  ${COWTAIKO_FFMPEG_PREFIX:+-DCOWTAIKO_FFMPEG_PREFIX="$COWTAIKO_FFMPEG_PREFIX"}
yd_build
yd_copy_binary
yd_skin_checksums
