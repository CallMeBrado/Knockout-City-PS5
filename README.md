<div align="center">

<img src="docs/images/banner.jpg" alt="Knockout City" width="100%">

# Knockout City on PS5

**The PC version of Knockout City, running as its own app on a jailbroken PS5, online on the Pirate Radio servers.**

![Platform](https://img.shields.io/badge/platform-PS5%20homebrew-0070D1?style=for-the-badge&logo=playstation&logoColor=white)
[![Release](https://img.shields.io/github/v/release/CallMeBrado/Knockout-City-PS5?style=for-the-badge&color=FFC933&label=release)](https://github.com/CallMeBrado/Knockout-City-PS5/releases/latest)
![Refresh rate](https://img.shields.io/badge/up%20to-120%20fps-7B4DFF?style=for-the-badge)
![Resolution](https://img.shields.io/badge/up%20to-4K-3EC98A?style=for-the-badge)

[![Get it on RecompStore](https://recompstore.com/assets/press/badge-dark.svg)](https://recompstore.com/game/PPSA94050)

[**Download**](https://github.com/CallMeBrado/Knockout-City-PS5/releases/latest) · [Features](#features) · [Install](#install) · [First launch](#first-launch) · [Picture choices](#picture-choices) · [Help](#help) · [Build it](#build-it)

</div>

---

## Features

- 🎮 **Its own app** with an icon and launch art. No PC needs to be running.
- ⬇️ **Gets the game by itself.** Scan a QR code with the Steam app and the PS5 downloads it, with progress, speed and time left.
- 💻 **Or send it from a computer** through a page in your browser.
- 🌐 **Online play** on the community's [Pirate Radio](https://kocity.cc) servers, or on a private server without an account.
- 📱 **Sign in with your phone.** Scan a code and enter 6 numbers.
- ⚡ **Up to 120 fps and up to 4K,** with a frame counter.
- 🔘 **PlayStation button icons** in the game.
- ⚙️ **A PS5 settings menu** over the game: hold **L3 and R3** together.
- 🔄 **Reopens after game updates** and goes back to your server.

> [!NOTE]
> This is an early release, tested on one PS5 with a 120 Hz TV. The Steam download, phone sign-in, online play, PlayStation icons and reopening after an update work there. The Quality picture and the PS5 settings menu haven't been confirmed yet.

## Screenshots

These are the app's own start screens, drawn with example players and servers.

| Get the game | Download it from Steam |
| :---: | :---: |
| <img src="docs/images/get-the-game.png" alt="Choosing between Steam and a computer"> | <img src="docs/images/download.png" alt="Download progress with percentage, speed and time left"> |
| **Pick how it looks** | **Sign in with your phone** |
| <img src="docs/images/picture-choice.png" alt="FPS, Performance and Quality choices"> | <img src="docs/images/sign-in.png" alt="Sign-in screen with a QR code and six boxes"> |
| **Pick a drive** | **Pick a server** |
| <img src="docs/images/pick-a-drive.png" alt="List of drives with free space"> | <img src="docs/images/servers.png" alt="List of Pirate Radio servers"> |

## What you need

| | |
| --- | --- |
| **PS5** | Jailbroken, with an ELF loader on port 9021 (such as etaHEN or elfldr) and [ShadowMountPlus](https://github.com/drakmor/ShadowMountPlus) running |
| **Space** | About 24 GB for the game and 1 GB for the app |
| **Steam** | A free account and the Steam phone app. Not needed if you send the game from a computer |
| **Pirate Radio** | A free account, which you can make during setup. Not needed for private servers |
| **TV** | 120 Hz for 120 fps. Other TVs show 60 |

## Install

> [!IMPORTANT]
> The app has to be on the console's own storage, in `/data/homebrew/PPSA94050`. It doesn't start from another drive. The game's 24 GB can go on an M.2 or USB drive: the app asks you on the first launch.

### With RecompStore

No computer needed. You need [RecompStore](https://github.com/elripalda/RecompStore) on your PS5.

1. In RecompStore, open **Settings**, then **Sources**, and choose **Add a Source**.
2. Enter this address. You can also send it from your phone with **My PS5** on [recompstore.com](https://recompstore.com):

   ```text
   github.com/CallMeBrado/Knockout-City-PS5
   ```

3. Open **Catalog**, then **Your Sources**, and install **Knockout City**.
4. Open it from the home screen and follow [First launch](#first-launch).

Knockout City isn't in RecompStore's own catalog yet, which is why you add this page as a source.

### Manually

You need a computer with an FTP program, such as [FileZilla](https://filezilla-project.org), and an FTP server running on the PS5.

1. Download `PPSA94050-<version>.zip` from the [latest release](https://github.com/CallMeBrado/Knockout-City-PS5/releases/latest) and unzip it. You get a folder named `PPSA94050`.
2. Connect the FTP program to your PS5's address. The port is usually `2121`.
3. Copy the whole `PPSA94050` folder into `/data/homebrew/`, so that this file exists:

   ```text
   /data/homebrew/PPSA94050/eboot.bin
   ```

4. Wait for ShadowMountPlus to say that Knockout City is installed.
5. Open it from the home screen and follow [First launch](#first-launch).

If it goes straight back to the home screen, your FTP server may not have marked the programs as executable. In the FTP program, set the permissions of `eboot.bin`, `sce_module/libc.prx` and every `.prx` file in `win/wine/lib/wine/x86_64-unix/` to `755`, then open it again.

### Update

Close the game first.

- **RecompStore:** install the update there.
- **Manually:** copy the new `PPSA94050` folder over the old one and choose to overwrite. **Don't delete the old folder first:** your sign-in, the game's settings and its own updates are in it.

The game's 24 GB aren't in that folder, so you don't download them again.

## First launch

1. **Get the game.** Choose **Download it from Steam** or **Send it from a computer**.
2. **Pick a drive,** if your PS5 has more than one.
3. **Scan the QR code** with the scanner in the Steam phone app, then approve the sign-in. Leave the app open while it downloads. If it stops, choose Steam again and it goes on from there.
4. **Pick how it looks:** FPS, Performance or Quality.
5. **Sign in to Pirate Radio.** Scan the code with your phone's camera, then enter the 6 numbers it shows.
6. **Pick a server.** The first time, the game downloads its own update (about 360 MB) and then restarts.

After that, you only pick a server.

### Send it from a computer

1. Install **Knockout City: Private Server Edition** from [Steam](https://store.steampowered.com/app/2915930/) on the computer.
2. On the PS5, choose **Send it from a computer**.
3. Open the address the PS5 shows in a browser on the same network, and enter the code.
4. Choose the game's files on that page.

## Picture choices

| Choice | Resolution | Settings | Measured on a PS5 |
| --- | --- | --- | --- |
| **FPS** | 1080p | Low | 120 fps |
| **Performance** | 1440p | Low | About 116 fps |
| **Quality** | 4K | Higher shadows, lighting and effects | Not measured yet. 4K alone ran at about 80 fps |

Measured in the Hideout, with a 120 Hz TV. All three start in fullscreen. Change it later in the game's video settings, or press **Circle** on the server list, or use the [PS5 settings](#ps5-settings).

## PS5 settings

Hold **L3 and R3** together in the game, or press **OPTIONS** on the start screen. This menu belongs to the app, so it opens over the game instead of being a tab in the game's own settings.

<div align="center"><img src="docs/images/ps5-settings.png" alt="The PS5 settings menu" width="70%"></div>

| Setting | What it does |
| --- | --- |
| **Picture preset** | FPS, Performance or Quality, from the next start. It replaces your video settings |
| **Restart the game** | Starts it again and joins the same server |
| **Change server** | Goes back to the server list |
| **FPS counter** | Shows or hides the counter |
| **Send anonymous logs** | On by default. Logs and pictures of the game. See [TELEMETRY.md](TELEMETRY.md) |
| **Notifications** | Messages from the maintainer |
| **Updates** | Shows whether there is a newer version |

## Help

| What you see | What to do |
| --- | --- |
| The Steam download stops | Open the app and choose Steam again. Finished parts are kept |
| Steam refuses the game | Add it to your library from its [store page](https://store.steampowered.com/app/2915930/), then try again |
| "That code didn't work" | Open the sign-in page again for a new code |
| The game closes after its update | Open the app again. The update is kept |
| It goes straight back to the home screen | Check that ShadowMountPlus and the ELF loader are running. After a manual install, see the note about permissions under [Manually](#manually) |
| It stays at 60 fps | Check that the TV and the PS5's video output have 120 Hz turned on, then the game's video settings |

## Privacy

- **Anonymous logs are on by default** and help to fix problems. They include small pictures of the game, which can show player names. [TELEMETRY.md](TELEMETRY.md) lists everything they hold and how to turn them off.
- The Steam sign-in is used once for the download. It isn't saved, and the app removes itself from your Steam devices afterwards.
- Your Pirate Radio sign-in is saved only on your PS5. **Sign out** on the server list removes it.

## Build it

You don't need this to play. You need Windows with WSL (Ubuntu with clang 18 or 19 and its lld and LLVM tools), Python 3 with Pillow, NumPy and etcpak, and the projects and downloads listed in [app/SOURCES.md](app/SOURCES.md).

In WSL, from the `app` folder:

```bash
KOC_OUT=title-signin bash build-title.sh
bash build-layer.sh
```

Then in Windows, from the same folder:

```powershell
python build-app.py --title title-signin
```

The finished app is in `app/out/PPSA94050`. `python make-release.py` packs it into the release zip.

<details>
<summary><b>What's in this repository</b></summary>

| Path | What it is |
| --- | --- |
| `app/signin/` | The start screen: Steam download, import page, sign-in, server list, picture choice |
| `app/layer/` | Frame pacing, the frame counter, showing the menu over the game, and the PlayStation icons |
| `app/port/` | The PS5 settings menu and the anonymous logs, with the filter for what they may hold |
| `app/portkit/` | The parts of ps5-port-kit they are made with |
| `app/title/` | The app's profile, icon and art |
| `app/build-title.sh`, `app/build-app.py` | Build the program, then the app folder |
| `app/make-release.py` | Packs the app into the release zip |
| `app/install-update.py`, `app/push.py`, `app/get-logs.py`, `app/ps5.py` | For development: put a new build on a PS5 and get its logs |

</details>

## Credits

- **Velan Studios** made Knockout City and released the Private Server Edition.
- **Pirate Radio / [kocity.cc](https://kocity.cc)** runs the community servers and accounts.
- **[prospero-win](https://github.com/mpereiraesaa/prospero-win)** runs Windows programs on the PS5, on top of Wine.
- **zlib, zstd and the LZMA SDK** unpack the download.

## License

This project's own code is under [GPL-3.0-or-later](LICENSE). The release also holds Wine, graphics drivers and other parts under their own licenses: its `THIRD_PARTY.md` and `LICENSES` folder list them, and `SOURCES.txt` says where their source is.

## Legal

This is an unofficial fan project. It isn't affiliated with or endorsed by Velan Studios, Valve, Sony or Pirate Radio. The game's files aren't included: each player gets them from their own Steam account. Knockout City, its name and its artwork belong to Velan Studios. Rights holders can reach the maintainer by opening an issue.
