"""Orbi HID report monitor.

Requires: pip install hidapi

Usage:
    python hid_debug.py --list      list every HID interface Windows exposes
    python hid_debug.py             connect to the first matching interface
    python hid_debug.py --index 3   pick one by the index printed by --list

Report layout (13 bytes):
    byte  0..1   x   int16 little endian
    byte  2..3   y
    byte  4..5   z
    byte  6..7   rx
    byte  8..9   ry
    byte 10..11  rz
    byte 12      buttons, bit0..bit7

Every line prints only when something changed, so a resting stick stays quiet.
"""

import argparse
import struct
import sys
import time

try:
    import hid
except ImportError:
    sys.exit("hidapi is missing: pip install hidapi")


REPORT_LEN = 13


def looks_like_orbi(info):
    # BLE HID usually shows up with vendor/product 0, so match on the shape
    # instead: generic desktop page, multi axis controller usage, or the name.
    name = (info.get("product_string") or "")
    return (
        "orbi" in name.lower()
        or (info.get("usage_page") == 0x01 and info.get("usage") in (0x08, 0x02, 0x06))
    )


def list_devices():
    devs = hid.enumerate()
    if not devs:
        print("no HID interfaces found")
        return []

    print(f"{'#':>3}  {'VID:PID':>9}  {'PAGE:USAGE':>10}  {'IF':>3}  NAME")
    for i, d in enumerate(devs):
        print(
            f"{i:>3}  {d['vendor_id']:04X}:{d['product_id']:04X}  "
            f"{d['usage_page']:04X}:{d['usage']:04X}  {d.get('interface_number', -1):>3}  "
            f"{d.get('product_string') or '?'}"
        )
    print()
    print("candidates:")
    for i, d in enumerate(devs):
        if looks_like_orbi(d):
            print(f"  #{i}  {d.get('product_string') or '?'}  vid={d['vendor_id']:04X} pid={d['product_id']:04X}")
    return devs


def decode(buf):
    if len(buf) == REPORT_LEN + 1 and buf[0] == 1:  # report id kept by the backend
        buf = buf[1:]
    if len(buf) < REPORT_LEN:
        return None
    axes = struct.unpack("<6h", bytes(buf[:12]))
    return axes, buf[12]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--list", action="store_true", help="list interfaces and exit")
    ap.add_argument("--index", type=int, default=None, help="interface index from --list")
    args = ap.parse_args()

    devs = hid.enumerate()
    if args.list or not devs:
        list_devices()
        return

    if args.index is not None:
        target = devs[args.index]
    else:
        target = next((d for d in devs if looks_like_orbi(d)), None)
        if target is None:
            list_devices()
            sys.exit("no Orbi interface matched, pass --index explicitly")

    print(f"opening {target['path']!r}")
    dev = hid.device()
    dev.open_path(target["path"])
    dev.set_nonblocking(0)

    print("watching, ctrl+c to stop")
    print(f"{'t':>8}  {'x':>6} {'y':>6} {'z':>6} {'rx':>6} {'ry':>6} {'rz':>6}  buttons")

    t0 = time.time()
    last = None
    while True:
        try:
            buf = dev.read(64, timeout_ms=1000)
        except KeyboardInterrupt:
            break
        if not buf:
            continue

        decoded = decode(buf)
        if decoded is None:
            print(f"short report ({len(buf)}): {bytes(buf).hex()}")
            continue

        axes, buttons = decoded
        if axes == (last[0] if last else None) and buttons == (last[1] if last else None):
            continue
        last = (axes, buttons)

        bits = "".join("1" if buttons >> i & 1 else "." for i in range(8))
        stamp = time.time() - t0
        print(
            f"{stamp:8.3f}  " + " ".join(f"{v:6d}" for v in axes) + f"  {buttons:02X} {bits}"
        )

    dev.close()


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        pass
