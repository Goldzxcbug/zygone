#!/usr/bin/env python3
# Copyright (C) 2026 ravindu644 <droidcasts@protonmail.com>
# SPDX-License-Identifier: GPL-3.0-or-later
"""Makes a crasher as short as it gets: whole steps go, then their bytes turn 0,
as long as WHAT, a part of what the fuzzer prints, still comes.
usage: minimise.py FUZZER CRASHER WHAT OUTPUT [STEP_BYTES]"""
import os
import subprocess
import sys
import tempfile

fuzzer, crasher, what, output = sys.argv[1:5]
STEP, HEAD = int(sys.argv[5]) if len(sys.argv) > 5 else 12, 8
env = dict(os.environ, ASAN_OPTIONS="handle_sigbus=0:symbolize=1")


def fails(data):
    with tempfile.NamedTemporaryFile() as file:
        file.write(data)
        file.flush()
        done = subprocess.run([fuzzer, "-handle_bus=0", file.name], env=env,
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    return what.encode() in done.stdout


data = open(crasher, "rb").read()
head = bytearray(data[:HEAD])
steps = [bytearray(data[i:i + STEP]) for i in range(HEAD, len(data), STEP)]
join = lambda s: bytes(head) + b"".join(bytes(x) for x in s)
if not fails(join(steps)):
    sys.exit("it does not print that")
size = max(len(steps) // 2, 1)
while size:
    at = 0
    while at < len(steps):
        fewer = steps[:at] + steps[at + size:]
        if fails(join(fewer)):
            steps = fewer
        else:
            at += size
    size //= 2
for part in [head] + steps:
    for i, was in enumerate(part):
        part[i] = 0
        if was and not fails(join(steps)):
            part[i] = was
open(output, "wb").write(join(steps))
print(bytes(head).hex(" "))
for s in steps:
    print(bytes(s).hex(" "))
