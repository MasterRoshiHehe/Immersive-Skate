#!/usr/bin/env bash
# Packs dist/Immersive-Skate-<version>.zip. The two plugin files in release/plugins are built beforehand from this source.
set -euo pipefail
cd "$(dirname "$0")/.."
root="$PWD"
zip="$root/dist/Immersive-Skate-$(cat release/VERSION).zip"
(cd release && sha256sum -c SHA256SUMS)
rm -rf dist
mkdir -p dist/pack/scripts/phone_kit/apps dist/pack/licences
cd dist/pack
cp -r "$root/release/plugins" .
cp -r "$root/phone/skate" scripts/phone_kit/apps/skate
cp -r "$root/weapon/." .
cp "$root"/{README,CHANGELOG,CONTROLS}.md .
cp "$root/LICENSE" "$root/NOTICE" licences/
cp "$root/runtime/LICENSE" licences/runtime-LICENSE
cp "$root/runtime/NOTICE" licences/runtime-NOTICE
zip -qr "$zip" .
cd "$root"
rm -rf dist/pack
unzip -l "$zip"
