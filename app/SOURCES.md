# Other projects this is built from

They are not in this repository. Clone each into `app/` at this commit; `build-title.sh` works on clean copies and changes only those.

| Folder | From | Commit |
|---|---|---|
| `app/prospero-win` | https://github.com/mpereiraesaa/prospero-win.git | `404cac6ebbb236d2486d2796fd28b9bd39f2caa6` v0.3.0 |
| `app/foundation` | https://github.com/mpereiraesaa/ps5-native-app-boilerplate.git | `9c0b994a048521af6fb84c73ded364504fe250e9` 01.000.000-12-g9c0b994 |
| `app/lapy` | https://github.com/mpereiraesaa/PS5-Lapy-JB-Daemon.git | `b48b7d7236eca25c7b9dfd6c040c763ae05dde80` v0.3.2-experimental |
| `app/reference-sdt` | https://github.com/hitagila/Sonic-Dream-Team-PS5.git | `857bc64086b1c636da83fe08f258e79270aac091` 857bc64 |

Also needed, and not here:

- The [prospero-win v0.3.0](https://github.com/mpereiraesaa/prospero-win/releases/tag/v0.3.0) release, unpacked into `app/release/` so that `app/release/PPSA99995/eboot.bin` exists.
- [DXVK 2.6.2](https://github.com/doitsujin/dxvk/releases/tag/v2.6.2), unpacked into `app/downloads/dxvk/` so that `app/downloads/dxvk/dxvk-2.6.2/x64` exists.
- The PS5 payload SDK, which `build-title.sh` downloads.

`build-app.py` changes one value in each of two prebuilt files: the refresh rate in Wine's `win32u.prx`, and where the graphics driver `libvulkan.prx` reads its 120 Hz switch. The comments there give both.
