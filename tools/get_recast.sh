#!/bin/sh
# Recast and Detour (zlib licence) for the navmesh, into DIR/recast: sources only, compiled with what uses them.
#     sh tools/get_recast.sh build/deps
set -e
DIR=${1:-build/deps}
mkdir -p "$DIR"
[ -d "$DIR/recast" ] || git -c advice.detachedHead=false clone -q --depth 1 --branch v1.6.0 https://github.com/recastnavigation/recastnavigation "$DIR/recast"
echo "Recast in $DIR/recast"
