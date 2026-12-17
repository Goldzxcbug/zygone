"""Reads the fake panel's picture. Standard library only."""
import sys

PAD = 16


class Image:
    def __init__(self, path, width, height):
        self.width, self.height, self.stride = width, height, (width + PAD) * 4
        with open(path, "rb") as f:
            self.data = f.read()

    def at(self, x, y):
        i = y * self.stride + x * 4
        return tuple(self.data[i:i + 3])


def expect(image, points):
    bad = [(p, image.at(*p), c) for p, c in points.items() if image.at(*p) != c]
    if bad:
        sys.exit("wrong pixels (place, got, wanted): %s" % bad)
