# Knockout City on PS5: test kit

Runs the PC version of Knockout City (Private Server Edition) on a jailbroken PS5 through
[PC5](https://github.com/bornaradusin/PC5), first against a server on this PC, then on Pirate Radio.
**Nobody has reported this game running on a PS5 yet, and this kit hasn't been tried on a console.**

Double-click `Knockout City PS5.cmd` for the menu. The numbers below are its choices.

## Before you start

1. **Get the game files back.** Steam thinks the game is installed on `D:`, but its folder is gone. Run this and let
   Steam download it again (about 24 GB; it goes to your Steam library on `D:`):

   ```powershell
   start steam://validate/2915930
   ```

2. **Check it:** menu **2**. It looks for things that would stop PC5 and shows the folder to copy.
3. **Put it on the PS5.** Install PC5 2.7.4 or newer, then copy the folder that menu 2 shows to an exFAT USB drive and
   use **Install games from USB** in PC5. In the game's menu, the program must be `KnockoutCity.exe`.
4. **Turn on PC5's web page:** Settings > Network > Web page. Note the address, then save it with menu **1**.

PC5's page only runs while PC5 is open, so always set the options **before** you press Play.

## Test 1: a server on this PC

This tests graphics, controller and network without any sign-in.

1. Menu **3** starts the server. Leave its window open and wait for `Ready to brawl`.
2. Open the menu a second time and choose **4**. It points the PS5 at this PC.
3. Press Play in PC5.

| Check | Works? |
| --- | --- |
| Title screen appears | |
| Sound plays | |
| Controller works in the menus | |
| You reach the Hideout and can move and throw | |
| A match with bots starts and finishes | |
| It holds up for 20 minutes | |

If the picture is wrong or missing, close the game and try DirectX 12. This option worked in the original client. It's
untested in the Private Server Edition:

```powershell
py -3 "D:\Knockout City PS5\koc_ps5.py" lan --dx12
```

## Test 2: Pirate Radio

1. On this PC, open the Pirate Radio launcher and check that you're logged in to KOCity.cc under Accounts.
2. Open PC5 on the PS5, then choose menu **5** on the PC.
3. Press Play **within 10 minutes**.

The token works once, so choose **5** again before every start, also after a crash. The kit joins TCNS unless you name
another server:

```powershell
py -3 "D:\Knockout City PS5\koc_ps5.py" online --server RAVE
```

The first sign-in downloads the server's update inside the game, which can be a few hundred MB, so give it time.

## If it goes wrong

Go back to PC5 and choose menu **6**. The log is saved in `logs`.

| What you see | Likely cause |
| --- | --- |
| It closes before showing anything | A missing file or Windows feature: get the log |
| Title screen, then no connection in test 1 | The PS5 can't reach this PC. They need to be on the same network. If you turn Windows Firewall on, allow TCP 23600 and UDP 23600-23699 |
| Test 1 works, test 2 is refused | The token ran out or was already used: choose **5** again |
| "KOCity.cc refused the saved login" | Log out and in again in the Pirate Radio launcher |
| You can sign in but matches don't start | UDP traffic: get the log |

## What it does with your login

Menu 5 reads the KOCity.cc login that the Pirate Radio launcher saved on this PC, sends it only to `api.kocity.cc`, and
never shows or stores it. The PS5 only gets the one-time token, unencrypted over your home network.
`settings.json` holds the PS5's address, your player name and the game folder.

## The `work` folder

Only for testing the kit, so it can be deleted: PC5's source, its web server built for this PC, and `test_kit.py`, which
runs the kit against that server and a stand-in for KOCity.cc.
