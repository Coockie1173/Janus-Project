#!/bin/sh
#the decoders the audio packs read .ogg, .mp3 and .flac with, into DIR/audio: sources only, compiled
#with the port (port/sound/codecs.cpp). stb_vorbis (public domain or MIT), dr_mp3 and dr_flac (public
#domain or MIT-0)
#    sh tools/get_audio_codecs.sh build/deps
set -e
DIR=${1:-build/deps}/audio
STB=6b5799bae8a1fe3792691ef4b72ae26434c3e799
DR=dfbebc36e7a17a0f9511798c1bd77d96f0e74413
mkdir -p "$DIR"
cd "$DIR"
[ -f stb_vorbis.c ] || curl -fsSL -o stb_vorbis.c "https://raw.githubusercontent.com/nothings/stb/$STB/stb_vorbis.c"
[ -f dr_mp3.h ] || curl -fsSL -o dr_mp3.h "https://raw.githubusercontent.com/mackron/dr_libs/$DR/dr_mp3.h"
[ -f dr_flac.h ] || curl -fsSL -o dr_flac.h "https://raw.githubusercontent.com/mackron/dr_libs/$DR/dr_flac.h"
echo "stb_vorbis, dr_mp3 and dr_flac in $DIR"
