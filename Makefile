SHELL = /bin/bash
.ONESHELL:
.SHELLFLAGS = -eu -o pipefail -c
CXX = g++
CXXFLAGS = -std=c++17 -Wall -Wextra -Wpedantic
PSQL = psql -q -U antifraud -d antifraud
DB = docker compose exec -T db

.PHONY: all build run setup up down restart logs clean test integration full-backup full-restore

all: build

build:
	cmake -S . -B build
	cmake --build build

run: build
	./build/antifraud_system

setup: .env

.env:
	@auth="$${XAUTHORITY:-$$HOME/.Xauthority}"
	test -r "$$auth" || { echo "Не найден XAUTHORITY. См. README.md"; exit 1; }
	umask 077
	key=$$(openssl rand -hex 32)
	printf 'DB_PASSWORD=%s\nHOST_UID=%s\nHOST_GID=%s\nHOST_XAUTHORITY=%s\n' "$$key" "$$(id -u)" "$$(id -g)" "$$auth" > .env

.client.env:
	@umask 077
	key=$$(openssl rand -hex 32)
	printf 'PGPASSWORD=%s\n' "$$key" > .client.env

up: .client.env
	@mkdir -p exports
	chmod 700 exports
	docker compose up -d --wait db
	export AF_PASS=$$(cut -d= -f2 .client.env)
	test -n "$$AF_PASS"
	docker compose exec -T -e AF_PASS db $(PSQL) -f /opt/af/install.sql
	docker compose up --build -d app

down:
	docker compose down

restart:
	docker compose restart

logs:
	docker compose logs -f

test:
	mkdir -p build
	$(CXX) $(CXXFLAGS) -Isrc tests/history.cpp src/structures/*.cpp -o build/history-test
	./build/history-test
	$(CXX) $(CXXFLAGS) -Isrc tests/time.cpp src/record/RecordUtils.cpp -o build/time-test
	./build/time-test
	echo "Тесты структур данных и времени пройдены"

integration:
	@export TEST_DB_PASSWORD=$$(openssl rand -hex 32)
	export TEST_PASS=$$(openssl rand -hex 32)
	project=aftest$$(openssl rand -hex 6)
	test_compose="docker compose -p $$project -f tests/compose.yml"
	trap '$$test_compose down' EXIT
	$$test_compose up -d --wait db
	$$test_compose exec -T db $(PSQL) -f /opt/af/install.sql
	$$test_compose build app
	$$test_compose run --rm app
	$$test_compose exec -T db $(PSQL) -v ON_ERROR_STOP=1 < tests/security.sql
	before=$$($$test_compose exec -T db $(PSQL) -At -c "SELECT md5(snapshot_data()::text || coalesce((SELECT jsonb_agg(a ORDER BY event_id)::text FROM audit_log a),'[]'));")
	$$test_compose exec -T db $(PSQL) -f /opt/af/install.sql
	after=$$($$test_compose exec -T db $(PSQL) -At -c "SELECT md5(snapshot_data()::text || coalesce((SELECT jsonb_agg(a ORDER BY event_id)::text FROM audit_log a),'[]'));")
	test "$$before" = "$$after"
	echo "Повторное развёртывание: данные и HMAC не изменились"
	$$test_compose exec -T db $(PSQL) -v ON_ERROR_STOP=1 < tests/security.sql

full-backup: .client.env
	@umask 077
	mkdir -p exports
	file="exports/full-$$(date -u +%Y%m%d-%H%M%S).dump.gpg"
	export GPG_TTY=$$(tty)
	trap 'rm -f "$$file.part"' EXIT
	$(DB) pg_dump -U antifraud -d antifraud -Fc | gpg --s2k-count 65011712 --no-symkey-cache --symmetric --cipher-algo AES256 -o "$$file.part"
	mv "$$file.part" "$$file"
	echo "Копия сохранена в $$file"

full-restore: .client.env
	@test -s "$${FILE:?Укажите FILE=путь_к_копии.dump.gpg}"
	docker compose up -d --wait db
	tables=$$($(DB) $(PSQL) -At -f /opt/af/empty.sql)
	if [ "$$tables" != 0 ]; then
		echo "Для полного восстановления нужна пустая база."
		exit 1
	fi
	umask 077
	tmp=$$(mktemp)
	trap 'rm -f "$$tmp"' EXIT
	export GPG_TTY=$$(tty)
	gpg --no-symkey-cache --decrypt "$$FILE" > "$$tmp"
	$(DB) pg_restore --single-transaction --exit-on-error --no-privileges -U antifraud -d antifraud < "$$tmp"
	echo "База восстановлена. Выполните make up."

clean:
	rm -rf build

.PHONY: package-deb package-arch package-rpm

package-deb:
	bash packaging/build.sh

package-arch:
	bash packaging/build-arch.sh

package-rpm:
	bash packaging/build-rpm.sh

.PHONY: release-client release

release-client:
	bash packaging/prepare-release.sh

release: release-client
	bash packaging/build.sh
	bash packaging/build-arch.sh
	bash packaging/build-rpm.sh
