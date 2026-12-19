"""The splash as it was designed: pitch black and greys only, the name in the middle, the bar
under it, the way back to Android at the bottom. usage: test_splash.py IMAGE WIDTH HEIGHT"""
import sys
from image import Image

image = Image(sys.argv[1], int(sys.argv[2]), int(sys.argv[3]))
w, h = image.width, image.height
u = min(w / 360, h / 780)  # the design's pixel, on a 360 wide panel
top = h / 2 - 55.3 * u  # of the name, bar and status, centred together


def band(y1, y2, x1=0, x2=None):
    return [image.at(x, y) for y in range(int(y1), int(y2)) for x in range(int(x1), int(x2 or w), 3)]


everything = band(0, h, 0, w)
coloured = [p for p in everything if not p[0] == p[1] == p[2]]
if coloured:
    sys.exit("not grey: %s" % sorted(set(coloured))[:5])
edges = [image.at(x, y) for x in (0, w - 1) for y in range(0, h, 9)]
if any(p != (0, 0, 0) for p in edges):
    sys.exit("the edges are not black")
if max(p[0] for p in band(top, top + 40 * u)) < 0xe0:
    sys.exit("no name in the middle")
bar = image.at(w // 2, int(top + 77.5 * u))
if abs(bar[0] - 0xbd) > 8:
    sys.exit("the bar's middle is %s, not the fill's grey" % (bar,))
if max(p[0] for p in band(h - 44 * u - 15 * u, h - 44 * u)) < 0x70:
    sys.exit("no way back written at the bottom")
