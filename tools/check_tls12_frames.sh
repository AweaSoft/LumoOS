#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
testdir=$(mktemp -d "${TMPDIR:-/tmp}/lumo-frame-test.XXXXXXXX")
trap 'rm -rf -- "$testdir"' EXIT HUP INT TERM
cc -std=c11 -O2 -Wall -Wextra tools/tls_frame_check.c net/tls_frame.c net/sha256.c -o "$testdir/check"
"$testdir/check"
