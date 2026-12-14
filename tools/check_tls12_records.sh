#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
testdir=$(mktemp -d "${TMPDIR:-/tmp}/lumo-record-test.XXXXXXXX")
trap 'rm -rf -- "$testdir"' EXIT HUP INT TERM
cc -std=c11 -O2 -Wall -Wextra tools/tls_record_check.c net/tls_record.c net/aes_gcm.c net/sha256.c -o "$testdir/check"
"$testdir/check"
