#!/bin/bash
set -euo pipefail

cd "$(dirname "$0")/.."
root=$PWD
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/payload"
bash packaging/stage.sh "$work/payload"
cp packaging/arch/PKGBUILD "$work/"

if command -v makepkg >/dev/null; then
	(cd "$work"; makepkg --nodeps)
else
	# Формат локального пакета Pacman: метаданные и дерево файлов в tar.zst.
	cd "$work/payload"
	cat > .PKGINFO <<INFO
pkgname = antifraud-coursework
pkgbase = antifraud-coursework
pkgver = 1.3.9-1
pkgdesc = Financial transaction journal with Docker Compose
builddate = $(date +%s)
packager = Antifraud Coursework
size = $(find opt usr -type f -printf '%s\n' | awk '{sum += $1} END {print sum}')
arch = x86_64
depend = docker
depend = docker-compose>=2.20
depend = bash
depend = coreutils
depend = util-linux
depend = openssl
depend = gnupg
depend = zenity
depend = xorg-xauth
depend = sed
optdepend = docker-buildx: Docker BuildKit
INFO
	{
		echo '#mtree'
		find . -mindepth 1 ! -name .MTREE -print | LC_ALL=C sort | while IFS= read -r path; do
			mode=$(stat -c '%a' "$path")
			mtime=$(stat -c '%Y' "$path")
			if [[ -L $path ]]; then
				printf '%s type=link uid=0 gid=0 mode=%s time=%s link=%s\n' "$path" "$mode" "$mtime" "$(readlink "$path")"
			elif [[ -d $path ]]; then
				printf '%s type=dir uid=0 gid=0 mode=%s time=%s\n' "$path" "$mode" "$mtime"
			else
				sum=$(sha256sum "$path")
				printf '%s type=file uid=0 gid=0 mode=%s time=%s size=%s sha256digest=%s\n' "$path" "$mode" "$mtime" "$(stat -c '%s' "$path")" "${sum%% *}"
			fi
		done
	} | gzip -n > .MTREE
	tar --owner=0 --group=0 -cf - .PKGINFO .MTREE opt usr | zstd -q -19 -o "$work/antifraud-coursework-1.3.9-1-x86_64.pkg.tar.zst"
fi
cp "$work/antifraud-coursework-1.3.9-1-x86_64.pkg.tar.zst" "$root/"
