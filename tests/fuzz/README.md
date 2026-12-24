# Fuzzing Zygone's server and daemon

Coverage-guided, stateful fuzzers for everything untrusted that the Wayland
server and the root daemon parse. They build with clang's libFuzzer and run on
any Linux machine; no phone, no Android headers.

`shim.h` is force-included before the server's and libwayland's first line (for
the fuzzers only). It freezes the clock until the input moves it, makes every
wait take no real time, turns a sealed `memfd` into a dma-buf, treats any file
as kgsl, fences a client's shared memory so a read one byte past it is caught,
and lets the input say "no memory" for one allocation. `world.c` is the server
on a panel that is memory, with the checks of what it hands that panel.

## Build and run

From a zygone checkout (paths are relative to it):

```
make fuzz FUZZ_CC=clang                 # output/fuzz/{wayland,bytes,settings,input,daemon}
python3 tests/fuzz/seeds.py output/fuzz /tmp/seeds   # the first inputs

output/fuzz/wayland /tmp/seeds/wayland                # run one
```

`FUZZ_CC` is clang (clang-17 and 18 both work). An input that crashes is
written to the working directory; re-run it to reproduce.

## The targets

- **wayland** (the main one): a server from the real `src/server/*.c` and
  libwayland, with 1 to 3 clients that send any request on any object from
  libwayland's own interface tables, fds of every kind, in any order, while
  touch, pen, mouse, keyboard, the clock, vsync and `zygone`'s settings all do
  as the input says.
- **bytes**: raw bytes and fds into a bound client's socket (libwayland's
  demarshaller plus our dispatch).
- **settings**: `settings.c`'s control pipe, in split reads, checked against a
  second slower reading of the same lines.
- **input**: evdev streams into the touchscreen, touchpad, pen, mouse and
  keyboard, with slot and axis extremes and `SYN_DROPPED`.
- **daemon**: the root daemon's `serve()` end to end (`session.c`,
  `screen.c`, `core/proc.c`, `cli/options.c`, `target/container.c`): the screen
  process's messages, request files, signals, keys, and what Android's programs
  print, all from the input. Nothing is run, killed or stopped.

## Coverage, crashers, corpus

```
make fuzz FUZZ_CC=clang FUZZ=output/cov \
    FUZZ_FLAGS="-fsanitize=fuzzer-no-link,address -fprofile-instr-generate -fcoverage-mapping"
LLVM_PROFILE_FILE=cov.raw output/cov/wayland -runs=0 corpus/wayland
llvm-profdata merge -o cov.prof cov.raw && llvm-cov report output/cov/wayland -instr-profile=cov.prof
```

`minimise.py FUZZER CRASHER WHAT OUTPUT` shrinks a crasher to the fewest steps
that still print `WHAT`. `ignore.txt` lists the UBSan findings that are known
and harmless where they run (ARM-saturating conversions, a selection's NULL+0,
unaligned shm reads an ARM core does fine).
