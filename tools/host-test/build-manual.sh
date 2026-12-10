#!/usr/bin/env bash
# Fallback for sandboxes where PlatformIO can't download the "native" platform:
# let ESPHome generate the C++ sources, then compile them directly with g++.
# Needs: esphome (pip), g++, libsdl2-dev. Produces ./cyd-elite-host-bin
#
#   bash tools/host-test/build-manual.sh && DISPLAY=:0 tools/host-test/cyd-elite-host-bin
#
# Screenshots without a desktop: run under Xvfb (Xvfb :99 &; DISPLAY=:99 ...) and
# grab frames with ImageMagick: import -window root -crop 320x240+X+Y +repage out.png
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
cd "$HERE"
esphome compile --only-generate host.yaml >/dev/null
BUILD="$HERE/.esphome/build/cyd-elite-host"
OBJ="$BUILD/obj"
rm -rf "$OBJ" && mkdir -p "$OBJ"   # always clean: stale objects cause odd crashes
cd "$BUILD"
for f in $(find src -name "*.cpp"); do
  g++ -c -std=gnu++20 -O1 -Isrc -DUSE_HOST $(sdl2-config --cflags) "$f" -o "$OBJ/$(echo "$f" | tr '/' '_').o"
done
g++ "$OBJ"/*.o -o "$HERE/cyd-elite-host-bin" $(sdl2-config --libs) -lpthread
echo "Built $HERE/cyd-elite-host-bin"
