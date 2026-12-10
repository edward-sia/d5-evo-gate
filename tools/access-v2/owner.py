"""Stage one local owner using PlatformIO's pyserial. The selected phone completes setup."""

import argparse
import hashlib
import os
from pathlib import Path
import re
import secrets
import subprocess
import time

import serial


def public_identity(path):
    cert = path.read_bytes()
    if not 1 <= len(cert) <= 4096 or b"PRIVATE KEY" in cert:
        raise ValueError("Expected a public phone certificate")
    encoding = "PEM" if cert.startswith(b"-----BEGIN CERTIFICATE-----") else "DER"
    der = subprocess.check_output(["openssl", "x509", "-inform", encoding, "-outform", "DER"], input=cert)
    if len(der) > 768 or (encoding == "DER" and der != cert):
        raise ValueError("Unexpected certificate size or trailing data")
    key = subprocess.check_output(["openssl", "x509", "-inform", "DER", "-pubkey", "-noout"], input=der)
    info = subprocess.check_output(["openssl", "pkey", "-pubin", "-outform", "DER"], input=key)
    return der.hex().encode(), hashlib.sha256(info).hexdigest()


def exchange(port, command):
    port.write(command + b"\n")
    port.flush()
    info = None
    deadline = time.monotonic() + 6
    while time.monotonic() < deadline:
        line = port.readline(160).strip()
        if line.startswith(b"GATE "):
            info = line
        elif line == b"LOCAL OK":
            return info
        elif line == b"LOCAL REFUSED":
            raise ValueError("Controller refused local selection. Check state and use an idle board.")
    raise ValueError("No confirmed reply. Retain recovery files and check the controller before retrying.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="USB serial port of the isolated controller")
    parser.add_argument("--phone", type=Path, required=True, help="Selected owner's public .cer or PEM file")
    parser.add_argument("--phone-id", required=True, help="Full public fingerprint displayed on that phone")
    parser.add_argument("--save-recovery", type=Path, required=True, help="New private offline file, outside Git")
    parser.add_argument("--previous", type=Path, help="Existing offline recovery file when replacing a lost owner")
    args = parser.parse_args()
    os.umask(0o077)
    root = Path(__file__).resolve().parents[2]
    if args.save_recovery.resolve().is_relative_to(root):
        raise ValueError("Keep the offline recovery file outside the checkout")
    gate = (root / ".gate-local/v2/public/pin.hex").read_bytes().strip()
    der, fingerprint = public_identity(args.phone)
    if not re.fullmatch(rb"[0-9a-f]{64}", gate) or args.phone_id.lower() != fingerprint:
        raise ValueError("Missing gate pin or wrong phone fingerprint")
    action = b"SETUP"
    expected = b"blank"
    fields = [gate]
    if args.previous:
        previous = args.previous.read_bytes().strip()
        if not re.fullmatch(rb"[0-9a-f]{64}", previous):
            raise ValueError("Invalid recovery file")
        fields.append(previous)
        expected = b"configured"
        action = b"RECOVER"
    with serial.Serial(args.port, 115200, timeout=0.25, write_timeout=3, exclusive=True) as port:
        # Opening USB may reset the ESP32. Ignore startup diagnostics.
        time.sleep(3)
        port.reset_input_buffer()
        if exchange(port, b"INFO") != b"GATE " + gate + b" " + expected:
            raise ValueError("Unexpected gate identity or setup state. Check the selected board and app build.")
        secret = secrets.token_hex(32).encode()
        with args.save_recovery.open("xb") as output:
            output.write(secret + b"\n")
            output.flush()
            os.fsync(output.fileno())
        exchange(port, b" ".join([action, *fields, secret, der]))
        print("Selection staged. Keep USB connected. Use Connect on the selected phone within 120 seconds.")
        print("Waiting for the selected phone to prove possession of its key.", flush=True)
        deadline = time.monotonic() + 130
        while time.monotonic() < deadline:
            if port.readline(160).strip() == b"OWNER COMMITTED":
                print("Controller committed the owner. Confirm Manage devices on the phone.")
                return
        raise ValueError("Owner commit unconfirmed. Keep the recovery file and check the phone before retrying.")


if __name__ == "__main__":
    try:
        main()
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        raise SystemExit(str(error)) from None
