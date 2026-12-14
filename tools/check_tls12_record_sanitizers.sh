#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
testdir=$(mktemp -d "${TMPDIR:-/tmp}/lumo-record-sanitizers.XXXXXXXX")
trap 'rm -rf -- "$testdir"' EXIT HUP INT TERM
cc -std=c11 -O1 -fsanitize=address,undefined -fno-omit-frame-pointer tools/tls_record_check.c net/tls_record.c net/aes_gcm.c net/sha256.c -o "$testdir/records"
cc -std=c11 -O1 -fsanitize=address,undefined -fno-omit-frame-pointer tools/tls_frame_mutation.c net/tls_frame.c net/sha256.c -o "$testdir/frames"
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 "$testdir/records"
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 "$testdir/frames"
