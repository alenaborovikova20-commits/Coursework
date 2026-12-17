#!/bin/bash
set -euo pipefail

cd "$(dirname "$0")/.."
stage=$1
binary=build/antifraud-release
if [[ ! -x $binary || $(head -c 4 "$binary" | od -An -tx1 | tr -d ' \n') != 7f454c46 ]]; then
	echo 'Нет собранного ELF-клиента. Выполните make release-client.' >&2
	exit 1
fi
mkdir -p "$stage/opt" "$stage/usr/bin" "$stage/usr/share/applications"
install -d "$stage/opt/antifraud"
install -m 755 packaging/opt/antifraud/Antifraud "$stage/opt/antifraud/"
install -m 644 packaging/opt/antifraud/{README.txt,docker-compose.yml} "$stage/opt/antifraud/"
cp packaging/usr/share/applications/antifraud.desktop "$stage/usr/share/applications/"
install -d "$stage/opt/antifraud/runtime"
install -m 644 packaging/runtime/Dockerfile "$stage/opt/antifraud/runtime/Dockerfile"
install -m 755 "$binary" "$stage/opt/antifraud/runtime/antifraud_system"
ln -s /opt/antifraud/Antifraud "$stage/usr/bin/antifraud"
find "$stage" -type d -exec chmod 755 {} +
chmod 755 "$stage/opt/antifraud/Antifraud"
# Не разрешаем случайно включить исходники или тесты.
if find "$stage" \( -name '*.cpp' -o -name '*.h' -o -name '*.hpp' -o -name '*.sql' -o -name source -o -name tests -o -name CMakeLists.txt -o -name Makefile \) -print -quit | grep -q .; then
	echo 'В установочный пакет попали исходники.' >&2
	exit 1
fi
