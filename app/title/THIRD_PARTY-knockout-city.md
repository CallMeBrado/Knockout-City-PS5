
## Knockout City for PS5: this app's own additions

- The start screen, the settings menu and the anonymous reports are this project's own code, under GPL-3.0-or-later
  like the title they are part of. Their source, and the scripts that build this app,
  are at <https://github.com/CallMeBrado/Knockout-City-PS5>, under the tag of this version. The menu and the reports come from ps5-port-kit (GPL-3.0-or-later).
- **DejaVu Sans**, drawn into the start screen's and the menu's letters (`LICENSES/DejaVu.txt`).
- **zlib**'s inflate, by Jean-loup Gailly and Mark Adler (`LICENSES/zlib.txt`).
- **Zstandard**'s decoder, by Meta Platforms and contributors, used under its BSD licence (`LICENSES/zstd.txt`).
- The **LZMA SDK**'s decoder, by Igor Pavlov, in the public domain (`LICENSES/LZMA-SDK.txt`).
- `libvulkan.prx` and `win32u.prx` are the listed Mesa and Wine builds with one value changed in each, by
  `app/build-app.py`: where the driver reads the 120 Hz switch, and the refresh rate Wine tells the game.

The game itself is not part of this app: Knockout City is by Velan Studios. This app is not made or approved by Velan
Studios, Pirate Radio, Valve or Sony.
