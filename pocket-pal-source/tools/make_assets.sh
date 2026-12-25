#!/bin/sh
# Rebuilds assets.bin after you change or add an animal in characters/.
set -e
cd "$(dirname "$0")/.."
T=$(mktemp -d); node tools/render_layers.js characters "$T"
python3 tools/pack_assets.py "$T" fonts/Fredoka.ttf assets.bin
rm -r "$T"
