#!/bin/sh
# Publishes the packages as a GitHub release, from the release workflow
# (.github/workflows/release.yml), which gives GITHUB_TOKEN and the rest.
#     sh tools/publish_release.sh FILE...      (the packages, then the modpacks' and audio packs' zips)
# A push to main replaces the "latest" release, a pushed tag (v1.0) gets its own.
set -e
API=https://api.github.com/repos/$GITHUB_REPOSITORY
api() { curl -sS -f -H "Authorization: Bearer $GITHUB_TOKEN" -H "Accept: application/vnd.github+json" "$@"; }

if [ "$GITHUB_REF_TYPE" = tag ]; then
    TAG=$GITHUB_REF_NAME
    TITLE=$TAG
else
    TAG=latest
    TITLE="Latest build ($(git rev-parse --short HEAD))"
fi

# the release this tag had goes first, and "latest" moves to the new commit
OLD=$(api "$API/releases/tags/$TAG" 2>/dev/null | jq -r .id || true)
if [ -n "$OLD" ] && [ "$OLD" != null ]; then api -X DELETE "$API/releases/$OLD"; fi
if [ "$TAG" = latest ]; then api -X DELETE "$API/git/refs/tags/latest" 2>/dev/null || true; fi

#what a file is, as the release page shows it (its label): the file keeps its name, a pack's zip is
#the pack of its name in the game
label() {
    n=$(basename "$1" .zip)
    case "$1" in
        */Janus-Project-linux64.zip) echo "Game: Linux (64-bit)" ;;
        */Janus-Project-win64.zip) echo "Game: Windows (64-bit)" ;;
        */Janus-Project-win64-old-cpu.zip) echo "Game: Windows (64-bit, older CPUs without AVX2)" ;;
        */Janus-Project-*) echo "Game: $n" ;;
        */audiopacks/*.zip) echo "Audio pack: $n (into audiopacks/)" ;;
        *.zip) echo "Modpack: $n (into modpacks/)" ;;
    esac
}

# the game's zips, then the modpacks, then the audio packs from build/audiopacks (tools/package_mods.sh)
GAME=""
PACKS=""
AUDIO=""
for f in "$@"; do
    [ -f "$f" ] || continue
    case "$f" in
        */audiopacks/*.zip) AUDIO="$AUDIO
- \`$(basename "$f")\`" ;;
        */Janus-Project-*) GAME="$GAME
- \`$(basename "$f")\`: $(label "$f" | sed 's/^Game: //')" ;;
        *.zip) PACKS="$PACKS
- \`$(basename "$f")\`" ;;
    esac
done
BODY="$(git log -1 --format=%s)

## The game
Pick the one for your system.
$GAME

Bring your own disc: nothing of the game's files is in here. Start Play, then \"Extract disc...\"."
[ -n "$PACKS" ] && BODY="$BODY

## Modpacks (optional)
Put the zip in the game's **modpacks** folder as it is (no unzipping). It shows up under Extras > Mods and the PC Port Only Lobby by its name.
$PACKS"
[ -n "$AUDIO" ] && BODY="$BODY

## Audio packs (optional)
Put the zip in the game's **audiopacks** folder as it is (no unzipping). F1 > Enhancements > Audio > Audio Mods turns it on or off.
$AUDIO"
UPLOAD=$(jq -n --arg t "$TAG" --arg c "$GITHUB_SHA" --arg n "$TITLE" --arg b "$BODY" \
            '{tag_name: $t, target_commitish: $c, name: $n, body: $b}' |
         api -X POST "$API/releases" -d @- | jq -r .upload_url | sed 's/{.*//')

for f in "$@"; do
    [ -f "$f" ] || continue #build/modpacks/*.zip, build/audiopacks/*.zip when there is no pack
    api -X POST -H "Content-Type: application/zip" --data-binary "@$f" "$UPLOAD?name=$(printf %s "$(basename "$f")" | jq -sRr @uri)&label=$(label "$f" | jq -sRr '.[:-1] | @uri')" > /dev/null
    echo "uploaded $(basename "$f"): $(label "$f")"
done
