"""A virtual Xbox 360 style game pad for tests, made through /dev/uinput.

    uv run --no-project scripts/vpad.py serve <fifo>      create the pad, obey lines from the fifo
    echo "abs RZ 255" > <fifo>                            right trigger fully pressed
    echo "abs X -20000" > <fifo>                          left stick to the left
    echo "key A 1" > <fifo>                               button A down
    echo "quit" > <fifo>                                  remove the pad

The pad is visible to the whole system while it exists, not only to the game: create it
for a test and remove it afterwards. Sticks are -32768..32767, triggers 0..255, the hat
(HAT0X, HAT0Y) -1..1.
"""
import fcntl
import os
import struct
import sys
import time

UI_SET_EVBIT, UI_SET_KEYBIT, UI_SET_ABSBIT = 0x40045564, 0x40045565, 0x40045567
UI_DEV_SETUP, UI_ABS_SETUP, UI_DEV_CREATE, UI_DEV_DESTROY = 0x405C5503, 0x401C5504, 0x5501, 0x5502
EV_SYN, EV_KEY, EV_ABS = 0, 1, 3
ABS = {"X": 0, "Y": 1, "Z": 2, "RX": 3, "RY": 4, "RZ": 5, "HAT0X": 16, "HAT0Y": 17}
KEY = {"A": 0x130, "B": 0x131, "X": 0x133, "Y": 0x134, "TL": 0x136, "TR": 0x137,
       "SELECT": 0x13A, "START": 0x13B, "MODE": 0x13C, "THUMBL": 0x13D, "THUMBR": 0x13E}


def main():
    fifo = sys.argv[2]
    fd = os.open("/dev/uinput", os.O_WRONLY | os.O_NONBLOCK)
    fcntl.ioctl(fd, UI_SET_EVBIT, EV_KEY)
    fcntl.ioctl(fd, UI_SET_EVBIT, EV_ABS)
    for code in KEY.values():
        fcntl.ioctl(fd, UI_SET_KEYBIT, code)
    for name, code in ABS.items():
        lo, hi, flat = (0, 255, 0) if name in ("Z", "RZ") else (-1, 1, 0) if name.startswith("HAT") else (-32768, 32767, 128)
        fcntl.ioctl(fd, UI_SET_ABSBIT, code)
        fcntl.ioctl(fd, UI_ABS_SETUP, struct.pack("<HHiiiiii", code, 0, 0, lo, hi, 0, flat, 0))
    # USB, Microsoft, Xbox 360 pad: the identity Steam Input's and remote-desktop hosts' virtual pads use
    name = b"Microsoft X-Box 360 pad"
    fcntl.ioctl(fd, UI_DEV_SETUP, struct.pack("<HHHH80sI", 3, 0x045E, 0x028E, 0x0110, name, 0))
    fcntl.ioctl(fd, UI_DEV_CREATE)

    def emit(etype, code, value):
        os.write(fd, struct.pack("<qqHHi", int(time.time()), 0, etype, code, value))
        os.write(fd, struct.pack("<qqHHi", int(time.time()), 0, EV_SYN, 0, 0))

    if not os.path.exists(fifo):
        os.mkfifo(fifo)
    print("pad ready", flush=True)
    try:
        while True:
            with open(fifo) as f:
                for line in f:
                    w = line.split()
                    if not w:
                        continue
                    if w[0] == "quit":
                        return
                    if w[0] == "abs":
                        emit(EV_ABS, ABS[w[1]], int(w[2]))
                    elif w[0] == "key":
                        emit(EV_KEY, KEY[w[1]], int(w[2]))
    finally:
        fcntl.ioctl(fd, UI_DEV_DESTROY)
        os.close(fd)
        os.unlink(fifo)


main()
