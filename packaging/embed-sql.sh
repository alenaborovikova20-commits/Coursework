#!/bin/bash
set -euo pipefail

sql=$1
out=$2
mkdir -p "$out"

# В клиенте только прикладные запросы. Схема разворачивается отдельно.
{
	printf '#pragma once\nstruct SqlQuery { const char* path; const char* text;};\nstatic const SqlQuery queries[] = {\n'
	for file in "$sql"/auth/*.sql "$sql"/transactions/*.sql; do
		printf '{"%s", R"AFSQL(' "${file#"$sql"/}"
		cat "$file"
		printf ')AFSQL"},\n'
	done
	printf '};\n'
} > "$out/Queries.h"

{
	printf '#pragma once\nstatic const char schema_sql[] = R"AFSQL('
	while IFS= read -r line || [[ -n $line ]]; do
		case "$line" in
			'\ir '*)
				file=${line#'\ir '}
				[[ $file == init.sql || $file == upgrade.sql || $file == access.sql || $file == operations.sql || $file == copies.sql ]]
				cat "$sql/$file"
				printf '\n'
				;;
			*) printf '%s\n' "$line";;
		esac
	done < "$sql/install.sql"
	printf ')AFSQL";\n'
} > "$out/Schema.h"
