#!/usr/bin/env python3
"""Provision an explicitly identified FlipperCast USB console without recording secrets."""

import argparse
import getpass
import json
import re
import sys
import time
import warnings


def prompt(label):
    # Refuse to fall back to an echoing terminal.
    with warnings.catch_warnings():
        warnings.simplefilter("error", getpass.GetPassWarning)
        return getpass.getpass(label)


def settings(mode, two_tvs=False):
    if mode != "hybrid":
        raise ValueError
    data = dict(v=1, type="provision", mode=mode)
    app_id = prompt("Registered Cast app ID: ")
    if not re.fullmatch("[0-9a-fA-F]{8}", app_id):
        raise ValueError
    data["appId"] = app_id
    pin = prompt("Verified leaf SHA-256, or type UNVERIFIED for isolated testing: ")
    if pin == "UNVERIFIED":
        data["unverified"] = True
    elif re.fullmatch("[0-9a-fA-F]{64}", pin):
        data["sha256"] = pin
    else:
        raise ValueError
    if two_tvs:
        if "sha256" not in data:
            raise ValueError
        other = prompt("Second TV verified leaf SHA-256: ")
        if not re.fullmatch("[0-9a-fA-F]{64}", other) or other.lower() == pin.lower():
            raise ValueError
        data["secondSha256"] = other
    ssid = prompt("Wi-Fi SSID: ")
    password = prompt("Wi-Fi password, empty for an open network: ")
    if not 1 <= len(ssid.encode()) <= 32 or password and not 8 <= len(password.encode()) <= 63:
        raise ValueError
    if "\0" in ssid + password:
        raise ValueError
    data.update(ssid=ssid, password=password)
    line = json.dumps(data, ensure_ascii=False, separators=(",", ":")).encode()
    if len(line) > 511:
        raise ValueError
    return line + b"\n"


def response(port, expected, seconds):
    deadline = time.monotonic() + seconds
    while time.monotonic() < deadline:
        try:
            event = json.loads(port.read_until(b"\n", 513))
        except (ValueError, UnicodeError, RecursionError):
            continue  # USB may also contain boot and Cast diagnostics.
        if not isinstance(event, dict) or event.get("v") != 1:
            continue
        if event.get("type") == expected:
            return event
        if expected == "saved" and event.get("type") == "error":
            break
    return {}


def provision(port, mode, two_tvs=False):
    port.reset_input_buffer()
    for _ in range(5):
        port.write(b'{"v":1,"type":"status"}\n')
        status = response(port, "status", 1)
        if status.get("bridge") == "flippercast":
            break
    else:
        sys.exit("Bridge did not identify itself. No provisioning data sent.")
    port.write(settings(mode, two_tvs))
    if not response(port, "saved", 4):
        sys.exit("Save was not confirmed. Check firmware and settings.")
    print("Saved. The ESP will restart.")


def main():
    import serial
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="exact USB console port")
    parser.add_argument("--mode", default="hybrid", choices=["hybrid"], help="Cast wire mode (default: hybrid)")
    parser.add_argument("--two-tvs", action="store_true", help="enroll two verified TVs on the same board")
    args = parser.parse_args()
    try:
        with serial.Serial(args.port, 115200, timeout=0.25, write_timeout=2) as port:
            provision(port, args.mode, args.two_tvs)
    except (ValueError, EOFError, KeyboardInterrupt, getpass.GetPassWarning):
        sys.exit("Invalid or cancelled input.")
    except OSError:
        sys.exit("USB access failed or the board disconnected. Check the port.")


if __name__ == "__main__":
    main()
