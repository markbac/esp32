#!/usr/bin/env python3
"""Send new firmware to the CrowPanel over Wi-Fi (crowpanel_thin only).

    pio run -e crowpanel_thin
    python scripts/update_panel.py [address]       default: weather7.local

The PC connects to the panel, never the other way round. The password is OTA_PASSWORD in include/secrets.h.
"""
import hashlib
import json
import re
import sys
import time
import urllib.error
import urllib.request
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent


def main():
    base = "http://" + (sys.argv[1] if len(sys.argv) > 1 else "weather7.local")
    found = re.search(r'^\s*#define\s+OTA_PASSWORD\s+"([^"]+)"', (ROOT / "include/secrets.h").read_text(encoding="utf-8"), re.M)
    if not found:
        sys.exit("Add OTA_PASSWORD to include/secrets.h first.")
    firmware = (ROOT / ".pio/build/crowpanel_thin/firmware.bin").read_bytes()
    before = status(base)
    if before is None:
        sys.exit(f"No panel at {base}.")
    print(f"Sending {len(firmware) / 1e6:.2f} MB to {base} (running: built {before['built']})")

    # Ask for the login challenge first, so the firmware is only sent once.
    _, _, challenge = send(base, b"")
    if not challenge:
        sys.exit("The panel didn't ask for the password: is this the right firmware?")
    code, answer, _ = send(base, firmware, login(found[1], challenge))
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


def status(base):
    try:
        with urllib.request.urlopen(base + "/api/panel.json", timeout=5) as r:
            return json.load(r)
    except (OSError, ValueError):
        return None


def login(password, challenge):
    """The Authorization header that answers a digest challenge for POST /update."""
    c = urllib.request.parse_keqv_list(urllib.request.parse_http_list(challenge.split(" ", 1)[1]))

    def md5(text):
        return hashlib.md5(text.encode()).hexdigest()  # what the panel's web server speaks

    nc, cnonce = "00000001", uuid.uuid4().hex
    answer = md5(f"{md5(f'panel:{c['realm']}:{password}')}:{c['nonce']}:{nc}:{cnonce}:auth:{md5('POST:/update')}")
    return (f'Digest username="panel", realm="{c["realm"]}", nonce="{c["nonce"]}", uri="/update", qop=auth, nc={nc}, '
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
        answer = "Wrong password." if e.code == 401 else e.read().decode(errors="replace")
        return e.code, answer, e.headers.get("WWW-Authenticate", "")


if __name__ == "__main__":
    main()
