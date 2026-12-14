#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
testdir=$(mktemp -d "${TMPDIR:-/tmp}/lumo-probe-mock.XXXXXXXX")
trap 'rm -rf -- "$testdir"' EXIT HUP INT TERM
cc -std=c11 -O1 -Wall -Wextra -fsanitize=address,undefined -fno-omit-frame-pointer tools/tls_probe_mock_check.c net/tls_probe.c net/tls_frame.c net/sha256.c -o "$testdir/check"
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 "$testdir/check"
