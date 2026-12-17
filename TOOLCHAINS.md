# Toolchains

What Zygone was built and tested with, read from the machine on 17 December 2026.

| Tool | Version | For |
|---|---|---|
| GCC | 16.2.1 | the tests |
| aarch64 musl GCC | 9.4.0, `MUSL_CC` to change it | `zygone` |
| Android NDK | 27.2.12479018, `NDK` to change it | `libzygone.so` |
| Android build-tools, platform | 36.0.0, android-36 | the jar |
| JDK | 17.0.19 | the jar |
| wayland-scanner | 1.26.0 | protocol code |
| autoconf, automake, libtool | 2.72, 1.18.1, 2.5.4 | libffi's configure |
| Xwayland | 24.1.15 | one of the tests, skipped without it |

Submodules, pinned:

| Submodule | Version | Licence |
|---|---|---|
| `external/wayland` | 1.26.0 | MIT |
| `external/wayland-protocols` | 1.50 | MIT |
| `external/libffi` | 3.8.3 | MIT |
