#!/bin/sh
set -eu

repo_root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
test_binary=$(mktemp)
trap 'rm -f "$test_binary"' EXIT

${CC:-cc} -std=c11 -Wall -Wextra -Werror -pedantic \
	"$repo_root/tests/host/test_hid_reports.c" -o "$test_binary"
"$test_binary"
