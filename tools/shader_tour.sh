#!/bin/sh
# Every campaign level and multiplayer map, each with every weapon taken out and fired: the shaders
# they draw collected into a shaders/ folder for a release (tools/collect_shaders.py).
#     sh tools/shader_tour.sh [OUT]          -> OUT (shaders/, tracked), a run's log in build/shadertour/NAME
# JOBS=3 runs at once, SECS=300 seconds of game time a level, LEVELS="0181013F ..." only those,
# SKIP_INTROS=1 the openings skipped (a level run again: its shadercache from before is kept and
# added to, so its opening's shaders stay). Quick time events are done by themselves (GE_AUTO_QTE).
# Each run has its own game folder (links to game/) so its own shadercache beside it, a copy of
# build/nand-auto (a profile, the menus driven as in the Dam script), the window hidden, no sound,
# unpaced. A level is loaded through the Dam menu's mission (GE_LEVEL), the weapons by
# GE_CYCLE_WEAPONS, the trigger pulled twice a second.
set -e
cd "$(dirname "$0")/.."
OUT=${1:-shaders}
JOBS=${JOBS:-3}
SECS=${SECS:-300}
T=build/shadertour
[ -x build/out/wiiboot ] || { echo "no build/out/wiiboot: make first"; exit 1; }
[ -d build/nand-auto ] || { echo "no build/nand-auto (a NAND with a profile, the scripted runs' one)"; exit 1; }

# the campaign (config/openings.txt and the training), then the multiplayer maps' Conflict
ALL="0181016B:training 0181013F:dam 0181014A:facility 0181013C:airfield 01810144:nightclub 01810147:carrier
01810150:outpost 0181014F:bunker 01810146:archives 01810145:tank 01810151:station 0181014E:memorial
01810149:jungle 0181014D:solar 0181014B:cradle
01A00019:mp_airfield 01A00003:mp_archives 01A0001C:mp_dubai 01A00002:mp_facility 01A00033:mp_frigate
01A00073:mp_jungle 01A0001A:mp_oneonone 01A00001:mp_railyard 01A00018:mp_severnay 01A00004:mp_statpark
01A0001B:mp_undrgrnd 01A00005:mp_zukovsky 01A00065:mp_sevproto"
LIST=""
for l in $ALL; do
    [ -z "$LEVELS" ] || echo " $LEVELS " | grep -q " ${l%%:*} " && LIST="$LIST $l"
done

# the menus to Dam's mission, A pressed every 2 s (it skips the openings too); the trigger
DAM="8:A 11:D 12:D $(seq 14 2 $SECS | sed 's/$/:A/' | tr '\n' ' ')"
FIRE="$(seq 40 0.5 $SECS | awk '{printf "%s-%.2f:0004 ", $1, $1+0.25}')"

run() { # hash name
    D=$T/$2
    rm -rf "$D/game" "$D/nand" "$D/run.log"
    mkdir -p "$D/game"
    for f in game/*; do ln -s "$PWD/$f" "$D/game/"; done
    cp -a build/nand-auto "$D/nand"
    env WIIKIT_HIDDEN=1 WIIKIT_UNPACED=1 GE_SAVED_SETTINGS=0 GE_GECKO_EXTRA="$PWD/config/gecko/faststart.txt" \
        WIIKIT_PAD="$DAM" GE_BUTTONS="$FIRE" GE_LEVEL=$1 GE_CYCLE_WEAPONS=60 GE_AUTO_QTE=1 \
        GE_SKIP_CUTSCENES=${SKIP_INTROS:-0} \
        timeout $((SECS + 120)) build/out/wiiboot "$D/game" --nand "$D/nand" --keys build/keys.txt \
        --symbols build/recomp/symbols.tsv --no-audio --input keyboard --watch 0 --quit-after $SECS \
        > "$D/run.log" 2>&1 || true
    rm -rf "$D/nand"
    echo "$2: $(grep -c 'taken out (GE_CYCLE_WEAPONS)' "$D/run.log") weapons," \
        "$(ls "$D/shadercache"/src_*.glsl 2>/dev/null | wc -l) programs" \
        "$(grep -m1 -o 'crash: .*\|rt_die.*\|stall: .*' "$D/run.log" || true)"
}

n=0
for l in $LIST; do
    run "${l%%:*}" "${l#*:}" &
    n=$((n + 1))
    [ $((n % JOBS)) -ne 0 ] || wait
done
wait
python3 tools/collect_shaders.py "$OUT" $(for l in $LIST; do echo "$T/${l#*:}/shadercache"; done)
