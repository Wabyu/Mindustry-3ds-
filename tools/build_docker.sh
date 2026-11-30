#!/bin/sh
# Host asset generation (Python + Pillow) then ARM build in the devkitpro/devkitarm container.
# Usage: sh tools/build_docker.sh [cia] [bench]
set -e
cd "$(dirname "$0")/.."
python3 tools/build_assets.py --upstream upstream/Mindustry --gen build/gen --gfx build/gfx --romfs romfs >/dev/null
for t in menu game1 game2; do
  [ -f romfs/music/$t.pcm ] || { mkdir -p romfs/music; ffmpeg -nostdin -v error -y -i upstream/Mindustry/core/assets/music/$t.ogg -vn -ac 2 -ar 22050 -f s16le romfs/music/$t.pcm; }
done
mkdir -p romfs/gfx
rm -f mindustry-3ds.3dsx mindustry-3ds.elf mindustry-3ds.cia  # never package a stale binary
docker run --rm -v "$PWD":/src -w /src devkitpro/devkitarm:latest bash -c '
  cd build/gfx && for t in *.t3s; do n=${t%.t3s}; /opt/devkitpro/tools/bin/tex3ds -i $t -o /src/romfs/gfx/$n.t3x || exit 1; done
  cd /src && touch build/gen/.stamp romfs/music/*.pcm && make -j4 2>&1 | grep -E "error|warning|built" ; test -f mindustry-3ds.3dsx'
if [ "$1" = bench ] || [ "$2" = bench ]; then
  rm -f mindustry-3ds-bench.3dsx
  docker run --rm -v "$PWD":/src -w /src devkitpro/devkitarm:latest bash -c \
    'touch build/gen/.stamp romfs/music/*.pcm && make bench -j4 2>&1 | grep -E "error|built"; test -f mindustry-3ds-bench.3dsx'
fi
if [ "$1" = cia ]; then . .cia-tools/env.sh && bash tools/build_cia.sh && python3 tools/verify_cia.py mindustry-3ds.cia; fi
