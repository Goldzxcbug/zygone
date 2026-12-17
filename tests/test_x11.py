"""Draws on an X screen and touches it, through a stock Xwayland.
usage: test_x11.py DISPLAY IMAGE TOUCH_FIFO WIDTH HEIGHT DEVICE_FIFO TOP"""
import ctypes as C
import struct
import sys
import time
from image import Image, expect

display, path, fifo, width, height, devices, top = *sys.argv[1:4], *map(int, sys.argv[4:6]), sys.argv[6], int(sys.argv[7])
X = C.CDLL("libX11.so.6")
for name in "XOpenDisplay", "XRootWindow", "XCreateGC":
    getattr(X, name).restype = C.c_void_p
d = C.c_void_p(X.XOpenDisplay(display.encode()))
if not d:
    sys.exit("no X display " + display)
size = X.XDisplayWidth(d, 0), X.XDisplayHeight(d, 0)
if size != (width, height):
    sys.exit("the X screen is %dx%d" % size)
root = C.c_void_p(X.XRootWindow(d, 0))
gc = C.c_void_p(X.XCreateGC(d, root, 0, None))


def fill(colour, x, y, w, h):
    X.XSetForeground(d, gc, C.c_ulong(colour))
    X.XFillRectangle(d, root, gc, x, y, w, h)
    X.XSync(d, 0)


# Corners show a wrong size, stride or channel order. The last one is a small change on its own.
fill(0x102030, 0, 0, width, height)
fill(0xFF0000, 0, 0, 50, 50)
fill(0x00FF00, width - 50, 0, 50, 50)
fill(0x0000FF, 0, height - 50, 50, 50)
time.sleep(0.3)
fill(0xD77757, width - 50, height - 50, 50, 50)
time.sleep(0.3)
expect(Image(path, width, height), {
    (5, 5): (255, 0, 0), (width - 5, 5): (0, 255, 0), (5, height - 5): (0, 0, 255),
    (width - 5, height - 5): (0xD7, 0x77, 0x57), (width // 2, height // 2): (0x10, 0x20, 0x30)})


def send(events, fifo):
    with open(fifo, "wb", buffering=0) as f:
        f.write(b"".join(struct.pack("llHHi", 0, 0, *e) for e in (*events, (0, 0, 0))))
    time.sleep(0.2)


def touch(*events):
    send(events, fifo)


def pointer():
    w, i, u = C.c_ulong(), C.c_int(), C.c_uint()
    x, y, mask = C.c_int(), C.c_int(), C.c_uint()
    X.XQueryPointer(d, root, C.byref(w), C.byref(w), C.byref(x), C.byref(y), C.byref(i), C.byref(i), C.byref(mask))
    return x.value, y.value, mask.value


SLOT, ID, TX, TY = 0x2F, 0x39, 0x35, 0x36
for x, y in (200, 300), (width - 100, height - 200):
    touch((3, SLOT, 0), (3, ID, x), (3, TX, x), (3, TY, y + top))
    got = pointer()
    touch((3, ID, -1))
    if max(abs(got[0] - x), abs(got[1] - y)) > 1:
        sys.exit("touched %s, X says %s" % ((x, y), got))

# A mouse moves the same pointer, from where the mouse was: the middle. At half speed.
KEY, REL, LEFT = 1, 2, 0x110
send([(REL, 0, 80), (REL, 1, -60)], devices)
send([(KEY, LEFT, 1)], devices)
got = pointer()
send([(KEY, LEFT, 0)], devices)
if got != (width // 2 + 40, height // 2 - 30, 1 << 8) and got != (width // 2 + 40, height // 2 - 30, 1 << 8 | 1 << 4):
    sys.exit("mouse: X says %s" % (got,))


def keys():
    held = (C.c_char * 32)()
    X.XQueryKeymap(d, held)
    return {i - 8 for i in range(256) if held.raw[i // 8] >> i % 8 & 1}


# Shift and A: the keys arrive, the keymap knows them, and shift is a modifier.
send([(KEY, 42, 1), (KEY, 30, 1)], devices)
got, mask = keys(), pointer()[2]
send([(KEY, 30, 0), (KEY, 42, 0)], devices)
if got != {42, 30} or not mask & 1 or keys():
    sys.exit("keyboard: held %s, modifiers %s, after %s" % (got, mask, keys()))
X.XKeycodeToKeysym.restype = C.c_ulong
if X.XKeycodeToKeysym(d, 30 + 8, 1) != ord("A"):
    sys.exit("the keymap has no A")
