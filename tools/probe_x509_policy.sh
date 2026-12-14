#!/bin/sh
set -eu

BRSSL=${1:-brssl}
for tool in openssl "$BRSSL" mktemp; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        printf 'Missing tool: %s\n' "$tool" >&2
        exit 2
    fi
done

umask 077
DIR=$(mktemp -d "${TMPDIR:-/tmp}/lumo-x509-policy.XXXXXXXX")
trap 'rm -rf -- "$DIR"' EXIT HUP INT TERM
cd "$DIR"

openssl req -x509 -newkey rsa:2048 -nodes -keyout ca.key -out ca.pem -sha256 -days 10 -subj '/CN=Lumo Test Root' -addext 'basicConstraints=critical,CA:TRUE' -addext 'keyUsage=critical,keyCertSign,cRLSign' >/dev/null 2>&1
openssl req -newkey rsa:2048 -nodes -keyout leaf.key -out leaf.csr -subj '/CN=test.invalid' >/dev/null 2>&1
printf 'basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\nextendedKeyUsage=serverAuth\nsubjectAltName=DNS:test.invalid\n' >good.ext
printf 'basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\nextendedKeyUsage=clientAuth\nsubjectAltName=DNS:test.invalid\n' >client.ext
openssl x509 -req -in leaf.csr -CA ca.pem -CAkey ca.key -CAcreateserial -out good.pem -days 2 -sha256 -extfile good.ext >/dev/null 2>&1
openssl x509 -req -in leaf.csr -CA ca.pem -CAkey ca.key -CAcreateserial -out client.pem -days 2 -sha256 -extfile client.ext >/dev/null 2>&1
openssl req -newkey rsa:2048 -nodes -keyout int.key -out int.csr -subj '/CN=Constrained Test CA' >/dev/null 2>&1
printf 'basicConstraints=critical,CA:TRUE,pathlen:0\nkeyUsage=critical,keyCertSign,cRLSign\nnameConstraints=permitted;DNS:.allowed.invalid\n' >int.ext
openssl x509 -req -in int.csr -CA ca.pem -CAkey ca.key -CAcreateserial -out int.pem -days 2 -sha256 -extfile int.ext >/dev/null 2>&1
openssl req -newkey rsa:2048 -nodes -keyout outside.key -out outside.csr -subj '/CN=outside.invalid' >/dev/null 2>&1
printf 'basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\nextendedKeyUsage=serverAuth\nsubjectAltName=DNS:outside.invalid\n' >outside.ext
openssl x509 -req -in outside.csr -CA int.pem -CAkey int.key -CAcreateserial -out outside.pem -days 1 -sha256 -extfile outside.ext >/dev/null 2>&1

if ! openssl verify -CAfile ca.pem -purpose sslserver -verify_hostname test.invalid good.pem >/dev/null 2>&1; then
    printf '%s\n' 'ERROR: OpenSSL control chain did not validate' >&2
    exit 2
fi
if ! "$BRSSL" verify -q -CA ca.pem -sni test.invalid good.pem >/dev/null 2>&1; then
    printf '%s\n' 'ERROR: BearSSL control chain did not validate' >&2
    exit 2
fi
printf '%s\n' 'PASS valid server certificate in both validators'

if "$BRSSL" verify -q -CA ca.pem -sni wrong.invalid good.pem >/dev/null 2>&1; then
    printf '%s\n' 'FAIL BearSSL accepted wrong hostname'
    exit 1
fi
printf '%s\n' 'PASS BearSSL rejects wrong hostname'

if openssl verify -CAfile ca.pem -purpose sslserver -verify_hostname test.invalid client.pem >/dev/null 2>&1; then
    printf '%s\n' 'ERROR: OpenSSL accepted clientAuth-only certificate' >&2
    exit 2
fi
if openssl verify -CAfile ca.pem -untrusted int.pem -purpose sslserver -verify_hostname outside.invalid outside.pem >/dev/null 2>&1; then
    printf '%s\n' 'ERROR: OpenSSL accepted name-constraint violation' >&2
    exit 2
fi
printf '%s\n' 'PASS OpenSSL rejects both negative cases'

status=0
if "$BRSSL" verify -q -CA ca.pem -sni test.invalid client.pem >/dev/null 2>&1; then
    printf '%s\n' 'FAIL BearSSL accepted clientAuth-only certificate for server'
    status=1
else
    printf '%s\n' 'PASS BearSSL rejects clientAuth-only certificate'
fi
if "$BRSSL" verify -q -CA ca.pem -sni outside.invalid outside.pem int.pem >/dev/null 2>&1; then
    printf '%s\n' 'FAIL BearSSL accepted name-constraint violation'
    status=1
else
    printf '%s\n' 'PASS BearSSL rejects name-constraint violation'
fi
exit "$status"
