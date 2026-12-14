#!/usr/bin/env bash
# Download the pinned Freedoom release, verify its SHA-256 and extract
# freedoom1.wad and its license (ADR 0013).
# Usage: tools/fetch-freedoom.sh <destination-dir>
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=versions.sh
. "$here/versions.sh"

dest="${1:?usage: fetch-freedoom.sh <destination-dir>}"
if [ -f "$dest/freedoom1.wad" ] && [ -f "$dest/.hydrogen-freedoom-$HYDROGEN_FREEDOOM_VERSION" ]; then
    exit 0
fi

zip="$dest/../freedoom-$HYDROGEN_FREEDOOM_VERSION.zip"
mkdir -p "$dest"
if [ ! -f "$zip" ]; then
    echo "fetch-freedoom: downloading Freedoom $HYDROGEN_FREEDOOM_VERSION"
    curl --fail --silent --show-error --location --retry 3 --output "$zip.part" "$HYDROGEN_FREEDOOM_URL"
    mv "$zip.part" "$zip"
fi
actual="$(sha256sum "$zip" | cut -d' ' -f1)"
if [ "$actual" != "$HYDROGEN_FREEDOOM_SHA256" ]; then
    rm -f "$zip"
    echo "fetch-freedoom: checksum mismatch (expected $HYDROGEN_FREEDOOM_SHA256, got $actual)" >&2
    exit 1
fi
# Extract with Python's zipfile (unzip is not always installed).
py="$(command -v python3 || command -v python)"
"$py" -I - "$zip" "$dest" "freedoom-$HYDROGEN_FREEDOOM_VERSION" <<'PY'
import os, sys, zipfile
src, dest, top = sys.argv[1:4]
with zipfile.ZipFile(src) as z:
    for name in ("freedoom1.wad", "COPYING.txt"):
        with z.open(top + "/" + name) as f, open(os.path.join(dest, name), "wb") as out:
            out.write(f.read())
PY
touch "$dest/.hydrogen-freedoom-$HYDROGEN_FREEDOOM_VERSION"
echo "fetch-freedoom: freedoom1.wad ready in $dest"
