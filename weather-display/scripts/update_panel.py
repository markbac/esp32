#!/usr/bin/env python3
"""Send new firmware to the CrowPanel over Wi-Fi (crowpanel_thin only).

    pio run -e crowpanel_thin
    python scripts/update_panel.py [address]       default: weather7.local

The PC connects to the panel, never the other way round. Each panel makes its own key. The first time, plug the
panel in by USB: this script collects the key and keeps it in ~/.crowpanel.json. After that, Wi-Fi is enough.

    python scripts/update_panel.py --pair [port]   only collect the key
"""
import hashlib
import json
import os
import re
import sys
import time
import urllib.error
import urllib.request
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
KEYS = Path.home() / ".crowpanel.json"


def main():
    if sys.argv[1:2] == ["--pair"]:
        if not pair(sys.argv[2] if len(sys.argv) > 2 else None):
            sys.exit("No panel answered on USB.")
        return
    base = "http://" + (sys.argv[1] if len(sys.argv) > 1 else "weather7.local")
    firmware = (ROOT / ".pio/build/crowpanel_thin/firmware.bin").read_bytes()
    before = status(base) or status(base) or status(base)  # It can miss one while it is busy.
    if before is None:
        sys.exit(f"No panel at {base}.")
    key = keys().get(before["id"]) or pair().get(before["id"])
    if not key:
        sys.exit("This PC doesn't have the panel's key yet. Plug the panel in by USB and run this again.")
    print(f"Sending {len(firmware) / 1e6:.2f} MB to {base} (running: built {before['built']})")

    # Ask for the login challenge first, so the firmware is only sent once.
    _, _, challenge = send(base, b"")
    if not challenge:
        sys.exit("The panel didn't ask for its key: is this the right firmware?")
    code, answer, _ = send(base, firmware, login(key, challenge))
    print(answer.strip())
    if code != 200:
        sys.exit(1)
    end = time.time() + 90
    while time.time() < end:
        time.sleep(3)
        now = status(base)
        if now and now["upSeconds"] < 85 and now["firmware"] == "kept":
            if now["built"] == before["built"]:
                print("The panel is running the same build as before.")
            else:
                print(f"Done: running and kept, built {now['built']}")
            return
    sys.exit("The new firmware wasn't confirmed within 90 seconds. The panel goes back to the old one if it can't get on Wi-Fi.")


def keys():
    try:
        return json.loads(KEYS.read_text(encoding="utf-8"))
    except FileNotFoundError:
        return {}


def pair(port=None):
    """Ask panels on USB for their id and key, and remember them. Returns {id: key}."""
    import serial  # pyserial, which esptool also needs
    from serial.tools import list_ports
    found = {}
    for name in [port] if port else [p.device for p in list_ports.comports() if (p.vid, p.pid) == (0x1A86, 0x7523)]:
        s = serial.Serial(baudrate=115200, timeout=0.5)
        s.port, s.dtr, s.rts = name, False, False  # Opening the port mustn't restart the panel.
        try:
            s.open()
        except serial.SerialException as e:
            print(f"{name}: {e}")
            continue
        with s:
            seen, end = [], time.time() + 20  # It may still be starting.
            while time.time() < end:
                s.write(b"\npair\n")
                answer = re.search(rb"^pair ([0-9a-f]{12}) ([0-9a-f]{32})\r?$", s.read(4096), re.M)
                if answer and answer.groups() in seen:  # The same answer twice: no damaged characters.
                    found[answer[1].decode()] = answer[2].decode()
                    print(f"Paired with panel {answer[1].decode()} on {name}.")
                    break
                if answer:
                    seen.append(answer.groups())
    if found:
        fd = os.open(KEYS, os.O_WRONLY | os.O_CREAT, 0o600)
        everything = {**keys(), **found} if KEYS.stat().st_size else found
        with open(fd, "w", encoding="utf-8") as f:
            f.truncate()
            json.dump(everything, f, indent=1)
    return found


def status(base):
    try:
        with urllib.request.urlopen(base + "/api/panel.json", timeout=5) as r:
            return json.load(r)
    except (OSError, ValueError):
        return None


def login(key, challenge, path="/update"):
    """The Authorization header that answers a digest challenge for a POST to path."""
    c = urllib.request.parse_keqv_list(urllib.request.parse_http_list(challenge.split(" ", 1)[1]))

    def md5(text):
        return hashlib.md5(text.encode()).hexdigest()  # what the panel's web server speaks

    nc, cnonce = "00000001", uuid.uuid4().hex
    answer = md5(f"{md5(f'panel:{c['realm']}:{key}')}:{c['nonce']}:{nc}:{cnonce}:auth:{md5('POST:' + path)}")
    return (f'Digest username="panel", realm="{c["realm"]}", nonce="{c["nonce"]}", uri="{path}", qop=auth, nc={nc}, '
            f'cnonce="{cnonce}", response="{answer}", opaque="{c.get("opaque", "")}"')


def send(base, data, authorization=None):
    """POST to /update; returns (status, answer, login challenge)."""
    mark = uuid.uuid4().hex
    body = (f'--{mark}\r\nContent-Disposition: form-data; name="firmware"; filename="firmware.bin"\r\n'
            "Content-Type: application/octet-stream\r\n\r\n").encode() + data + f"\r\n--{mark}--\r\n".encode()
    headers = {"X-Update": "1", "Content-Type": f"multipart/form-data; boundary={mark}" if data else "text/plain"}
    if authorization:
        headers["Authorization"] = authorization
    request = urllib.request.Request(base + "/update", data=body if data else b"", method="POST", headers=headers)
    try:
        with urllib.request.urlopen(request, timeout=120) as r:
            return r.status, r.read().decode(), ""
    except urllib.error.HTTPError as e:
        answer = "The panel refused this PC's key. Plug it in by USB and run: python scripts/update_panel.py --pair" if e.code == 401 else e.read().decode(errors="replace")
        return e.code, answer, e.headers.get("WWW-Authenticate", "")


if __name__ == "__main__":
    main()
