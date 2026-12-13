#!/usr/bin/env python3
"""Read-only probe for the Redragon K502 Karura 2 (SONiX, USB 0c45:7603).

It sends nothing that can change the keyboard. It only:
  1. prints each interface's HID report descriptor;
  2. asks each interface for feature reports 0..15 with GET_REPORT, which the
     firmware either answers or refuses; a read never writes anything;
  3. listens for N seconds and prints the consumer, system and vendor reports
     (IDs 1, 2, 3 on interface 1), so pressing Fn combos shows what the
     keyboard tells the computer. Ordinary key reports are counted, not shown,
     so what you type is not printed.

Run: sudo python3 -I probe.py [seconds]
"""
import fcntl
import glob
import os
import select
import sys
import time

VID_PID = "00000C45:00007603"


def ioc(direction, nr, size):
    return (direction << 30) | (size << 16) | (ord("H") << 8) | nr


def get_feature(fd, report_id, size=64):
    buf = bytearray(size)
    buf[0] = report_id
    try:
        n = fcntl.ioctl(fd, ioc(3, 0x07, size), buf, True)
    except OSError as e:
        return None, e.strerror
    return bytes(buf[:n]), None


def nodes():
    found = []
    for path in sorted(glob.glob("/sys/class/hidraw/hidraw*")):
        with open(path + "/device/uevent") as f:
            ev = dict(l.strip().split("=", 1) for l in f if "=" in l)
        if VID_PID in ev.get("HID_ID", ""):
            with open(path + "/device/report_descriptor", "rb") as f:
                desc = f.read()
            found.append(("/dev/" + os.path.basename(path), ev.get("HID_PHYS", ""), desc))
    return found


def main():
    seconds = int(sys.argv[1]) if len(sys.argv) > 1 else 30
    devs = nodes()
    if not devs:
        sys.exit("Keyboard 0c45:7603 not found.")
    fds = {}
    for dev, phys, desc in devs:
        print(f"== {dev} {phys}")
        print("descriptor:", desc.hex(" "))
        fd = os.open(dev, os.O_RDWR | os.O_NONBLOCK)
        fds[fd] = dev
        for rid in range(16):
            data, err = get_feature(fd, rid)
            if data is not None:
                print(f"  feature {rid:2d}: {len(data)} bytes: {data.hex(' ')}")
            else:
                print(f"  feature {rid:2d}: {err}")
    print(f"\nListening {seconds}s: press Fn combos (lighting, brightness, speed, Fn+Win, etc.)")
    keys = 0
    end = time.time() + seconds
    while time.time() < end:
        ready, _, _ = select.select(list(fds), [], [], 0.5)
        for fd in ready:
            try:
                data = os.read(fd, 64)
            except BlockingIOError:
                continue
            dev = fds[fd]
            if data and data[0] in (1, 2, 3) and len(data) <= 4:
                print(f"  {time.strftime('%H:%M:%S')} {dev} report {data[0]}: {data.hex(' ')}")
            else:
                keys += 1
    print(f"done; {keys} ordinary key reports not shown")


if __name__ == "__main__":
    main()
