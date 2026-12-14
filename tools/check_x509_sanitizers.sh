#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
testdir=$(mktemp -d "${TMPDIR:-/tmp}/lumo-x509-sanitizers.XXXXXXXX")
trap 'rm -rf -- "$testdir"' EXIT HUP INT TERM
set --
while IFS= read -r file; do
    set -- "$@" "third_party/bearssl/$file"
done < third_party/bearssl/files.list
cc -fsanitize=address,undefined -fno-omit-frame-pointer -O1 -std=c99 -ffreestanding -fno-builtin -DBR_USE_UNIX_TIME=0 -DBR_USE_WIN32_TIME=0 -DBR_USE_URANDOM=0 -DBR_USE_GETENTROPY=0 -I. -Ithird_party/bearssl/inc -Ithird_party/bearssl/src tools/x509_mutation_check.c net/x509_verify.c net/x509_policy.c net/x509_anchor.c net/sha256.c drivers/rtc_calendar.c "$@" -o "$testdir/check"
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 "$testdir/check"
