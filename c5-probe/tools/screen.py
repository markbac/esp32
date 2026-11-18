"""Talk to the c5-probe over USB serial: tap the screen and save screenshots.

    python tools/screen.py COM4 shot.png                 # screenshot only
    python tools/screen.py COM4 nets.png "t 60 300"      # tap NETS tab, then screenshot
    python tools/screen.py COM4 zb.png z "t 140 300" --wait 8

Commands are sent in order (0.6 s apart), then it waits --wait seconds and
asks the probe for its frame ('d'), saved as PNG. Needs pyserial and Pillow.
"""
import argparse
import sys
import time

import serial
from PIL import Image


def grab(port, out, cmds, wait):
    # Open without touching DTR/RTS: toggling them resets the C5 (USB-Serial/JTAG).
    s = serial.Serial()
    s.port, s.baudrate, s.timeout = port, 115200, 2
    s.dtr = s.rts = False
    s.open()
    time.sleep(0.3)
    s.reset_input_buffer()
    for c in cmds:
        s.write((c + "\n").encode())
        time.sleep(0.6)
    time.sleep(wait)
    s.reset_input_buffer()
    s.write(b"d\n")
    deadline = time.time() + 15
    while time.time() < deadline:
        line = s.readline()
        if line.startswith(b"#FRAME"):
            parts = line.split()
            w, h = int(parts[1]), int(parts[2])
            rot = int(parts[3]) if len(parts) > 3 else 0
            data = b""
            while len(data) < w * h * 2 and time.time() < deadline:
                data += s.read(w * h * 2 - len(data))
            break
        elif line.strip():
            print(line.decode(errors="replace").rstrip())
    else:
        sys.exit("no frame received")
    native = Image.new("RGB", (w, h))
    px = native.load()
    for i in range(w * h):
        v = data[2 * i] | (data[2 * i + 1] << 8)
        px[i % w, i // w] = ((v >> 11) << 3, ((v >> 5) & 63) << 2, (v & 31) << 3)
    # The buffer is in panel (portrait) order; show it the way up it is being held.
    # Inverse of Adafruit GFX canvas rotation: screen (x, y) -> panel pixel.
    sw, sh = (h, w) if rot & 1 else (w, h)
    img = Image.new("RGB", (sw, sh))
    dst = img.load()
    for y in range(sh):
        for x in range(sw):
            if rot == 1:
                nx, ny = w - 1 - y, x
            elif rot == 2:
                nx, ny = w - 1 - x, h - 1 - y
            elif rot == 3:
                nx, ny = y, h - 1 - x
            else:
                nx, ny = x, y
            dst[x, y] = px[nx, ny]
    img = img.resize((sw * 2, sh * 2), Image.NEAREST)
    img.save(out)
    print("saved", out)


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("port")
    ap.add_argument("out")
    ap.add_argument("cmds", nargs="*")
    ap.add_argument("--wait", type=float, default=1.0)
    a = ap.parse_args()
    grab(a.port, a.out, a.cmds, a.wait)
