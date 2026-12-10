#!/bin/bash
set -euo pipefail
directory="$SRCROOT/../.gate-local/v2/public"
for name in root.der gate.der pin.hex server-name.txt; do
    if [[ ! -s "$directory/$name" ]]; then
        echo "error: Missing Newhaven public resource $name. See ios-app/README.md." >&2
        exit 1
    fi
done
name=$(cat "$directory/server-name.txt")
if [[ -z "$name" || ( "$CONFIGURATION" == Release && "$name" != gate.local ) ]]; then
    echo "error: Missing or unexpected gate hostname." >&2
    exit 1
fi
# Trust anchors may be exempt from normal leaf expiry checks.
for cert in root gate; do
    file="$directory/$cert.der"
    if ! /usr/bin/openssl x509 -inform DER -in "$file" -outform DER | /usr/bin/cmp -s - "$file"; then
        echo "error: Expected exactly one DER certificate in $cert.der." >&2
        exit 1
    fi
    /usr/bin/openssl x509 -inform DER -in "$file" -noout -checkend 0
done
/usr/bin/security verify-cert -q -L -N -p ssl -n "$name" \
    -r "$directory/root.der" -c "$directory/gate.der"
actual=$(/usr/bin/openssl x509 -inform DER -in "$directory/gate.der" -pubkey -noout |
    /usr/bin/openssl pkey -pubin -outform DER | /usr/bin/shasum -a 256 | /usr/bin/cut -d ' ' -f 1)
expected=$(cat "$directory/pin.hex")
if [[ "$actual" != "$expected" ]]; then
    echo "error: The gate public certificate does not match pin.hex." >&2
    exit 1
fi
if [[ "$CONFIGURATION" == Release && "${D5_V2_GATE_PIN:-}" != "$actual" ]]; then
    echo "error: Set D5_V2_GATE_PIN to the independently verified gate public key SHA-256 for Release." >&2
    exit 1
fi
