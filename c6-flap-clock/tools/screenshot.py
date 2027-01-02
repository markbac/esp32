"""Drive the clock over USB and save what it is showing.

    python tools/screenshot.py COM3 out_prefix STEP...

Steps: 't' = tap, 'sN' = wait N seconds, 'f' = save a picture.
Log lines from the board are printed. Needs pyserial and Pillow.
"""
import sys
import time

import serial
from PIL import Image

port, prefix, steps = sys.argv[1], sys.argv[2], sys.argv[3:]
s = serial.Serial()
s.port, s.baudrate, s.timeout = port, 115200, 0.2
s.dtr = s.rts = False  # don't reset the board
s.open()


def listen(seconds):
    end = time.time() + seconds
    while time.time() < end:
        line = s.readline().decode("ascii", "replace").strip()
        if line and "timing" not in line and "accel" not in line:
            print(line)


n = 0
for step in steps:
    if step[0] == "s":
        listen(float(step[1:]))
    elif step == "f":
        s.write(b"f")
        end = time.time() + 5
        while not (line := s.readline()).startswith(b"#FRAME"):
            if time.time() > end:
                sys.exit("no picture")
        w, h = map(int, line.split()[1:])
        data = b""
        while len(data) < w * h * 2 and time.time() < end + 5:
            data += s.read(w * h * 2 - len(data))
        if len(data) < w * h * 2:
            sys.exit(f"short picture: {len(data)}")
        px = [int.from_bytes(data[i : i + 2], "little") for i in range(0, len(data), 2)]
        im = Image.new("RGB", (w, h))
        im.putdata([((c >> 11) * 255 // 31, (c >> 5 & 63) * 255 // 63, (c & 31) * 255 // 31) for c in px])
        n += 1
        im.resize((w * 3, h * 3), Image.NEAREST).save(f"{prefix}{n}.png")
        print(f"saved {prefix}{n}.png")
    else:
        s.write(step.encode())
s.close()
