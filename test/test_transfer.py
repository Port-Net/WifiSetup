#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Christian Port
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""Verschlüsselung: wifi_umzug.py gegen src/wifi_transfer.cpp. Aufruf: siehe test/run.sh"""
import base64
import os
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))
from wifi_umzug import encrypt

p = subprocess.Popen([sys.argv[1], "espconfig-test"], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
errors = 0


def ask(line):
    p.stdin.write(line + "\n")
    p.stdin.flush()
    return p.stdout.readline().rstrip("\n")


def check(ok, text):
    global errors
    print("ok    " if ok else "FEHLER", text)
    errors += not ok


AP = "espconfig-test"
keys = set()
for ssid, password in [("Test", "geheim123"), ("x", ""), ("Ä" * 16, "p" * 64), ("a b|c", "ü$%&/()=")] * 50:
    key = ask("new")
    keys.add(key)
    message = encrypt(key, ssid, password, AP)
    if len(message) != 196 or ask(message) != f"0|{ssid}|{password}":
        check(False, f"Übertragung von {ssid!r}")
        break
else:
    check(True, "200 Übertragungen, je 196 Zeichen")
check(len(keys) == 200, "jeder Schlüssel ist neu")

key = ask("new")
good = encrypt(key, "Test", "geheim123", AP)
check(ask(good).startswith("0|"), "gültige Nachricht")
check(ask(good) == "1||", "dieselbe Nachricht noch einmal: kein Schlüssel mehr")
ask("new")
check(ask(good) == "2||", "alte Nachricht mit neuem Schlüssel abgelehnt")
check(ask(encrypt(ask("new"), "Test", "geheim123", "falsch123")) == "2||", "falsches AP-Passwort abgelehnt")
check(ask(encrypt(ask("new"), "Test", "kurz", AP)) == "2||", "zu kurzes WLAN-Passwort abgelehnt")
check(ask(encrypt(ask("new"), "", "geheim123", AP)) == "2||", "leere SSID abgelehnt")
for text in ["Test;geheim123", "", "A" * 196, "A" * 5000, '{"ssid":"Test"}']:
    ask("new")
    check(ask(text or " ") == "2||", f"Unverschlüsseltes abgelehnt: {text[:20]!r}")
broken = 0
for i in range(146):
    raw = bytearray(base64.b64decode(encrypt(ask("new"), "Test", "geheim123", AP)))
    raw[i] ^= 1
    broken += ask(base64.b64encode(raw).decode()) == "2||"
check(broken == 146, "jedes veränderte Byte fällt auf")
print("alle Tests ok" if not errors else f"{errors} Fehler")
sys.exit(errors != 0)
