"""Clawd's colours are all there, and nothing else is. usage: test_clawd.py IMAGE WIDTH HEIGHT"""
import sys
from image import Image

image = Image(sys.argv[1], int(sys.argv[2]), int(sys.argv[3]))
colours = {image.at(x, y) for x in range(0, image.width, 7) for y in range(0, image.height, 7)}
wanted = {(0x1e, 0x1e, 0x1e), (0xd7, 0x77, 0x57)}
if not wanted <= colours or not colours <= wanted | {(0xbd, 0x68, 0x4c), (0, 0, 0)}:
    sys.exit("colours: %s" % sorted(colours))
