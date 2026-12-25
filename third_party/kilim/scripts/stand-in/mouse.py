"""mouse.py FIFO: a mouse with a wheel that reports parts of a notch, made through uinput.
Prints its device file, then does what the lines of FIFO say: event type, code, value."""
import fcntl
import glob
import os
import struct
import sys
import time

SET_EVBIT, SET_KEYBIT, SET_RELBIT = 0x40045564, 0x40045565, 0x40045566
DEV_SETUP, DEV_CREATE = 0x405C5503, 0x5501
SYN, KEY, REL = 0, 1, 2
NAME = "kilim mouse"

fd = os.open("/dev/uinput", os.O_WRONLY)
for t in (SYN, KEY, REL):
    fcntl.ioctl(fd, SET_EVBIT, t)
for c in (0x110, 0x111, 0x112):  # left, right, middle
    fcntl.ioctl(fd, SET_KEYBIT, c)
for c in (0, 1, 8, 11):  # x, y, wheel, wheel in 120ths
    fcntl.ioctl(fd, SET_RELBIT, c)
fcntl.ioctl(fd, DEV_SETUP, struct.pack("HHHH80sI", 3, 1, 1, 1, NAME.encode(), 0))
fcntl.ioctl(fd, DEV_CREATE)

device = None
while device is None:
    time.sleep(0.05)
    for f in glob.glob("/sys/class/input/event*/device/name"):
        if open(f).read().strip() == NAME:
            device = "/dev/input/" + f.split("/")[4]
print(device, flush=True)

while True:
    # Ends when the writer closes the FIFO; the next one opens it again.
    with open(sys.argv[1]) as lines:
        for line in lines:
            t, c, v = map(int, line.split())
            os.write(fd, struct.pack("llHHi", 0, 0, t, c, v) + struct.pack("llHHi", 0, 0, SYN, 0, 0))
