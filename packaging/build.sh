#!/bin/bash
set -euo pipefail

cd "$(dirname "$0")/.."
stage=$(mktemp -d)
trap 'rm -rf "$stage"' EXIT
bash packaging/stage.sh "$stage"
cp -R packaging/DEBIAN "$stage/"
printf 'Installed-Size: %s\n' "$(du -sk "$stage" | cut -f1)" >> "$stage/DEBIAN/control"
dpkg-deb --root-owner-group -Zxz --build "$stage" antifraud_1.3.9_amd64.deb
