#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Christian Port
# SPDX-License-Identifier: MIT OR GPL-2.0-only
"""Geräte per MQTT in ein neues WLAN umziehen (Firmware mit WifiSetup ab 0.3.0 und system/wifi, system/wifikey).

    pip install cryptography paho-mqtt
    python wifi_umzug.py --broker mqtt.example.org home/brunnen home/balkonled

Fragt SSID und Passwörter ab, sie stehen also nicht in der Befehlszeile. Die Geräte kommen nacheinander dran, beim ersten
Fehler ist Schluss. Jedes Gerät probiert das neue WLAN aus und kehrt ohne WLAN oder MQTT von selbst ins alte zurück.
"""
import argparse
import base64
import getpass
import os
import queue
import sys
import time

from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
from cryptography.hazmat.primitives.ciphers.aead import AESGCM
from cryptography.hazmat.primitives.kdf.hkdf import HKDF


def field(text, size):
    data = text.encode()
    if len(data) > size or 0 in data:
        raise ValueError(f"höchstens {size} Byte erlaubt")
    return bytes([len(data)]) + data.ljust(size, b"\0")


def encrypt(device_key, ssid, password, ap_password):
    """device_key: Base64-Text vom Gerät. Format siehe src/wifi_transfer.h."""
    device = base64.b64decode(device_key, validate=True)
    own = X25519PrivateKey.generate()
    public = own.public_key().public_bytes(serialization.Encoding.Raw, serialization.PublicFormat.Raw)
    secret = own.exchange(X25519PublicKey.from_public_bytes(device))
    okm = HKDF(hashes.SHA256(), 44, ap_password.encode(), b"WifiSetup v1" + device + public).derive(secret)
    plain = field(ssid, 32) + field(password, 64)
    return base64.b64encode(public + AESGCM(okm[:32]).encrypt(okm[32:], plain, None)).decode()


class Device:
    def __init__(self, client, base):
        self.client, self.base, self.messages = client, base.rstrip("/"), queue.Queue()
        self.last_status = ""
        self.names = [f"{self.base}/system/{name}" for name in ("wifi", "wifikey")]

    def subscribe(self):   # auch nach jedem Neuverbinden, der Broker vergisst die Abonnements
        self.client.subscribe([(name, 1) for name in self.names])

    def on_message(self, _client, _userdata, msg):
        if not msg.retain:   # gespeicherte Nachrichten sind alt
            self.messages.put((msg.topic, msg.payload.decode(errors="replace")))

    def wait(self, name, seconds, accept):
        end = time.time() + seconds
        while time.time() < end:
            try:
                topic, value = self.messages.get(timeout=1)
            except queue.Empty:
                continue
            if topic == self.names[0]:
                self.last_status = value
            if topic == f"{self.base}/system/{name}" and accept(value):
                return value
        return None

    def move(self, ssid, password, ap_password):
        for name in self.names:
            self.client.message_callback_add(name, self.on_message)
        self.subscribe()
        time.sleep(1)
        self.client.publish(f"{self.base}/system/wifikey/set", "new", 1, retain=False)
        key = self.wait("wifikey", 20, lambda v: len(v) == 44)
        if not key:
            status = f", letzter Stand: {self.last_status}" if self.last_status else ""
            return f"kein Schlüssel vom Gerät (aus, alte Firmware oder gerade beschäftigt){status}"
        while not self.messages.empty():
            self.messages.get()
        self.client.publish(f"{self.base}/system/wifi/set", encrypt(key, ssid, password, ap_password), 1, retain=False)
        print("  Daten gesendet, das Gerät probiert das neue WLAN aus (1 bis 5 Minuten) ...", flush=True)
        return self.wait("wifi", 330, lambda v: v.startswith(("ok:", "Fehler:"))) or "keine Rückmeldung"


def ask_password(text):
    while True:
        first = getpass.getpass(f"{text}: ")
        if first and len(first.encode()) < 8:
            print("Mindestens 8 Zeichen, oder leer für ein offenes WLAN.")
        elif first == getpass.getpass("Noch einmal: "):
            return first
        else:
            print("Stimmt nicht überein.")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("topics", nargs="+", metavar="home/gerät")
    parser.add_argument("--broker", default=os.environ.get("MQTT_BROKER"), help="Vorgabe: Umgebungsvariable MQTT_BROKER")
    parser.add_argument("--port", type=int, default=1883)
    parser.add_argument("--user", help="falls der Broker eine Anmeldung verlangt")
    args = parser.parse_args()
    if not args.broker:
        parser.error("--broker fehlt")
    import paho.mqtt.client as mqtt

    ssid = input("Neues WLAN (SSID): ").strip()
    if not 1 <= len(ssid.encode()) <= 32:
        sys.exit("Die SSID muss 1 bis 32 Byte lang sein.")
    password = ask_password("Passwort des neuen WLANs")
    ap_password = getpass.getpass("Passwort des Einrichtungs-WLANs: ")
    if len(ap_password) < 8 or ap_password == "wifisetup":
        sys.exit("Es muss das eigene Passwort sein (mindestens 8 Zeichen). Die Vorgabe wifisetup ist bekannt und schützt nicht.")

    devices, connected = [], queue.Queue()

    def on_connect(_client, _userdata, _flags, reason, _properties):
        connected.put(reason)
        if not reason.is_failure and devices:
            devices[-1].subscribe()

    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2)
    client.on_connect = on_connect
    if args.user:
        client.username_pw_set(args.user, getpass.getpass("MQTT-Passwort: "))
    client.connect(args.broker, args.port)
    client.loop_start()
    try:
        try:
            reason = connected.get(timeout=15)
        except queue.Empty:
            sys.exit("Der Broker antwortet nicht.")
        if reason.is_failure:
            sys.exit(f"Der Broker lehnt ab: {reason}")
        for topic in args.topics:
            print(topic, flush=True)
            devices.append(Device(client, topic))
            result = devices[-1].move(ssid, password, ap_password)
            print(" ", result, flush=True)
            if not result.startswith("ok:"):
                sys.exit("Abgebrochen, die übrigen Geräte bleiben im alten WLAN.")
    finally:
        client.loop_stop()
        client.disconnect()


if __name__ == "__main__":
    main()
