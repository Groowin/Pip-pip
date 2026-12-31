#!/usr/bin/env bash
# Publishes the phone app: builds and signs it, puts it in docs/app and writes latest.json, which the installed
# apps read to offer the update. Bump versionCode and versionName in app/build.gradle.kts first.
#   EDITH_SIGNING=/path/to/signing.properties tools/release_app.sh "What is new" "And this"
set -euo pipefail
cd "$(dirname "$0")/.."
: "${EDITH_SIGNING:?path to signing.properties (the release key is not in the repository)}"
code=$(sed -n 's/^ *versionCode = \([0-9]*\).*/\1/p' app/build.gradle.kts)
ver=$(sed -n 's/^ *versionName = "\(.*\)".*/\1/p' app/build.gradle.kts)
[ -f docs/app/latest.json ] && old=$(python3 -c 'import json; print(json.load(open("docs/app/latest.json"))["code"])') || old=0
[ "$code" -gt "$old" ] || { echo "versionCode $code is not newer than the published $old"; exit 1; }
(cd app && "${GRADLE:-gradle}" --console=plain -q testDebugUnitTest assembleRelease)
rm -f docs/app/edith-*.apk
cp app/build/outputs/apk/release/edith-release.apk "docs/app/edith-$ver.apk"
python3 - "$code" "$ver" "$@" <<'P'
import hashlib, json, re, sys
code, ver, notes = int(sys.argv[1]), sys.argv[2], sys.argv[3:]
apk = f"edith-{ver}.apk"
data = open(f"docs/app/{apk}", "rb").read()
json.dump({"code": code, "version": ver, "apk": apk, "sha256": hashlib.sha256(data).hexdigest(), "size": len(data), "notes": notes},
          open("docs/app/latest.json", "w"), ensure_ascii=False, indent=1)
for p in ("docs/app/index.html", "README.md"):
    s = open(p, encoding="utf-8").read()
    s = re.sub(r"edith-[\d.]+\.apk", apk, s)
    s = re.sub(r"(<b data-ver>)[\d.]+", r"\g<1>" + ver, s)
    open(p, "w", encoding="utf-8").write(s)
print(f"docs/app/{apk}: {len(data)} bytes, code {code}")
P
