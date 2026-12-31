"""Print the board's serial log and save every image it sends as a PNG.

Usage:  python view_frame.py [port]      (default COM6, needs: pip install pyserial)
"""
import struct
import sys
import zlib

import serial


def save_png(name, width, height, pixels):
    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))

    rows = b"".join(b"\x00" + pixels[y * width:(y + 1) * width] for y in range(height))
    with open(name, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n")
        f.write(chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 0, 0, 0, 0)))
        f.write(chunk(b"IDAT", zlib.compress(rows)))
        f.write(chunk(b"IEND", b""))


def run(port):
    saved = 0
    while True:
        text = port.readline().decode(errors="replace").rstrip()
        if not text:
            continue
        print(text, flush=True)
        if "[IMG] BEGIN" not in text:
            continue

        width, height, size = map(int, text.split("BEGIN")[1].split())
        print(f"Receiving {size} bytes...", flush=True)
        data = bytearray()
        while len(data) < size:
            part = port.read(min(4096, size - len(data)))
            if not part:
                break
            data += part

        end = port.readline().decode(errors="replace").strip()
        print(end)
        if len(data) != size or "END" not in end or int(end.split("END")[1]) != sum(data):
            print(f"Image damaged in transfer ({len(data)} of {size} bytes), not saved")
            continue
        saved += 1
        name = f"frame{saved}.png"
        save_png(name, width, height, bytes(data))
        print(f"Saved {name}", flush=True)


if __name__ == "__main__":
    try:
        with serial.Serial(sys.argv[1] if len(sys.argv) > 1 else "COM6", 115200, timeout=1) as link:
            run(link)
    except KeyboardInterrupt:
        pass