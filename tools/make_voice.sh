#!/bin/sh
# Packs Edith's Kazakh voice for the app (docs/voice/raya-1.zip) from sherpa-onnx's build of the Piper voice "raya".
#   tools/make_voice.sh /path/to/vits-piper-kk_KZ-raya-x_low
# from https://github.com/k2-fsa/sherpa-onnx/releases/download/tts-models/vits-piper-kk_KZ-raya-x_low.tar.bz2
# Voice: ISSAI KazakhTTS (CC-BY-4.0); pronunciation data: eSpeak NG (GPL-3.0-or-later).
set -eu
src=$(cd "$1" && pwd)
out=$(cd "$(dirname "$0")/../docs/voice" && pwd)/raya-1.zip
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
cp "$src/kk_KZ-raya-x_low.onnx" "$tmp/voice.onnx"
cp "$src/tokens.txt" "$src/MODEL_CARD" "$tmp/"
cd "$src/espeak-ng-data"
# English too: eSpeak switches to it inside a text, and crashes when it is missing
for f in phondata phonindex phontab intonations kk_dict en_dict lang/trk/kk lang/gmw/en; do
    mkdir -p "$tmp/espeak-ng-data/$(dirname "$f")"
    cp "$f" "$tmp/espeak-ng-data/$f"
done
cd "$tmp"
find . -exec touch -h -d 2026-01-01T00:00:00Z {} +
rm -f "$out"
find . -type f | LC_ALL=C sort | TZ=UTC zip -q -9 -X "$out" -@
echo "size $(stat -c %s "$out")  sha256 $(sha256sum "$out" | cut -d' ' -f1)"
