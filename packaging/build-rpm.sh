#!/bin/bash
set -euo pipefail

cd "$(dirname "$0")/.."
root=$PWD
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work"/{BUILD,RPMS,SOURCES,SPECS,SRPMS,stage}
bash packaging/stage.sh "$work/stage"
cp packaging/rpm/antifraud.spec "$work/SPECS/"
tar --owner=0 --group=0 -czf "$work/SOURCES/antifraud-coursework-1.3.9.tar.gz" -C "$work/stage" opt usr

name=antifraud-coursework-1.3.9-1.x86_64.rpm
if command -v rpmbuild >/dev/null; then
	rpmbuild -bb --target x86_64 --define "_topdir $work" "$work/SPECS/antifraud.spec"
	cp "$work/RPMS/x86_64/$name" "$root/"
else
	tar -cf - -C "$work" SOURCES SPECS | docker run --rm -i --platform linux/amd64 fedora:43 bash -ec '
		mkdir -p /build/{BUILD,RPMS,SOURCES,SPECS,SRPMS}
		dnf -y install rpm-build tar gzip </dev/null >&2
		tar -xf - -C /build
		rpmbuild -bb --target x86_64 --define "_topdir /build" /build/SPECS/antifraud.spec >&2
		cat /build/RPMS/x86_64/antifraud-coursework-1.3.9-1.x86_64.rpm
	' > "$work/$name"
	mv "$work/$name" "$root/"
fi
