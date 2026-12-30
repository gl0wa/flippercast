#!/usr/bin/env python3
"""Provision an explicitly identified FlipperCast USB console without recording secrets."""

import argparse
import getpass
import ipaddress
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


def settings(mode):
    data = dict(v=1, type="provision", mode=mode)
    if mode == "local":
        address = prompt("Android TV LAN IPv4 (Enter for local discovery): ")
        data["host"] = "auto"
        if address:
            ip = ipaddress.IPv4Address(address)
            if not any(ip in ipaddress.ip_network(n) for n in
                       ("10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16")):
                raise ValueError
            data["host"] = str(ip)
    else:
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


def provision(port, mode):
    port.reset_input_buffer()
    for _ in range(5):
        port.write(b'{"v":1,"type":"status"}\n')
        status = response(port, "status", 1)
        if status.get("bridge") == "flippercast":
            break
    else:
        sys.exit("Bridge did not identify itself. No provisioning data sent.")
    port.write(settings(mode))
    if not response(port, "saved", 4):
        sys.exit("Save was not confirmed. Check firmware and settings.")
    print("Saved. The ESP will restart.")


def main():
    import serial
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", required=True, help="exact USB console port")
    parser.add_argument("--mode", required=True, choices=["local", "hybrid"])
    args = parser.parse_args()
    try:
        with serial.Serial(args.port, 115200, timeout=0.25, write_timeout=2) as port:
            provision(port, args.mode)
    except (ValueError, EOFError, KeyboardInterrupt, getpass.GetPassWarning):
        sys.exit("Invalid or cancelled input.")
    except OSError:
        sys.exit("USB access failed or the board disconnected. Check the port.")


if __name__ == "__main__":
    main()
