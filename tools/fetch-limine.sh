#!/usr/bin/env bash
# Download the pinned Limine binary release, verify its SHA-256 and unpack it.
# Usage: tools/fetch-limine.sh <destination-dir>
# The download is refused if the checksum does not match the pin.
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
# shellcheck source=versions.sh
. "$here/versions.sh"

dest="${1:?usage: fetch-limine.sh <destination-dir>}"
stamp="$dest/.hydrogen-limine-$HYDROGEN_LIMINE_VERSION"

if [ -f "$stamp" ]; then
    exit 0
fi

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT

echo "fetch-limine: downloading Limine $HYDROGEN_LIMINE_VERSION"
curl --fail --silent --show-error --location --retry 3 \
    --output "$tmp/limine-binary.tar.gz" "$HYDROGEN_LIMINE_URL"

actual="$(sha256sum "$tmp/limine-binary.tar.gz" | cut -d' ' -f1)"
if [ "$actual" != "$HYDROGEN_LIMINE_SHA256" ]; then
    echo "fetch-limine: checksum mismatch" >&2
    echo "  expected $HYDROGEN_LIMINE_SHA256" >&2
    echo "  got      $actual" >&2
    exit 1
fi

rm -rf "$dest"
mkdir -p "$dest"
tar -xzf "$tmp/limine-binary.tar.gz" -C "$dest" --strip-components=1

for required in BOOTX64.EFI limine-uefi-cd.bin LICENSE; do
    if [ ! -f "$dest/$required" ]; then
        echo "fetch-limine: archive is missing $required" >&2
        exit 1
    fi
done

touch "$stamp"
echo "fetch-limine: Limine $HYDROGEN_LIMINE_VERSION ready in $dest"
