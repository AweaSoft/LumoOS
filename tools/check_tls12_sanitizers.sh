#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
testdir=$(mktemp -d "${TMPDIR:-/tmp}/lumo-tls12-sanitizers.XXXXXXXX")
trap 'rm -rf -- "$testdir"' EXIT HUP INT TERM
set --
while IFS= read -r file; do
    set -- "$@" "third_party/bearssl/$file"
done < third_party/bearssl/files.list
cc -fsanitize=address,undefined -fno-omit-frame-pointer -O1 -std=c11 -ffreestanding -fno-builtin -DBR_USE_UNIX_TIME=0 -DBR_USE_WIN32_TIME=0 -DBR_USE_URANDOM=0 -DBR_USE_GETENTROPY=0 -DLUMO_TRUST_QEMU_RTC=1 -I. -Ithird_party/bearssl/inc -Ithird_party/bearssl/src tools/tls12_parser_mutation.c tools/tls_handshake_host_stub.c net/tls_handshake.c net/x509_qemu_time.c net/x509_verify.c net/x509_policy.c net/x509_anchor.c net/sha256.c net/prf.c net/x25519.c drivers/rtc_calendar.c "$@" -o "$testdir/check"
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 "$testdir/check"
