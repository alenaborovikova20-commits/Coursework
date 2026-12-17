#!/bin/bash
set -euo pipefail

cd "$(dirname "$0")/.."
mkdir -p build
tag=antifraud-builder:1.3.9
docker build --platform linux/amd64 -t "$tag" .
cid=$(docker create "$tag")
tmp=$(mktemp "$PWD/build/.client.XXXXXXXX")
trap 'docker rm "$cid" >/dev/null; rm -f "$tmp"' EXIT
docker cp "$cid:/app/antifraud-release" "$tmp"
chmod 755 "$tmp"

# Проверяем готовый образ и доступность всех динамических библиотек клиента.
runtime=$(mktemp -d)
trap 'docker rm "$cid" >/dev/null; rm -f "$tmp"; rm -rf "$runtime"' EXIT
cp packaging/runtime/Dockerfile "$runtime/"
cp "$tmp" "$runtime/antifraud_system"
docker build --platform linux/amd64 -t antifraud-client:1.3.9-1 "$runtime"
docker run --rm --network none --read-only --cap-drop ALL \
    --security-opt no-new-privileges:true antifraud-client:1.3.9-1 \
    /app/antifraud_system --schema > "$runtime/schema.actual"
# Сверяем поток SQL с исходным install.sql после разворачивания include.
while IFS= read -r line || [[ -n $line ]]; do
    case "$line" in
        '\ir '*) cat "sql/${line#'\ir '}"; printf '\n';;
        *) printf '%s\n' "$line";;
    esac
done < sql/install.sql > "$runtime/schema.expected"
cmp "$runtime/schema.expected" "$runtime/schema.actual"
mv "$tmp" build/antifraud-release
echo 'Готовый клиент запускается без исходников, SQL-схема совпадает.'
