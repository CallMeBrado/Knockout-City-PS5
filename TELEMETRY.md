# Anonymous logs

Knockout City for PS5 sends anonymous logs and pictures of the game to its maintainer's own server, `logs.callmebrado.xyz`, so that problems can be found and fixed. **They are on by default.** This page lists everything they hold.

**To turn them off:** in the game, hold **L3 and R3** together and set *Send anonymous logs* to *Off*. On the start screen, press **OPTIONS**. When they are off, nothing is sent: no logs, no pictures, no messages and no update check. Turning them off in the game takes effect within about a second.

## What is sent

| What | When |
| --- | --- |
| Whether the game is loading, being played, closed or crashed; frames per second; the picture's size; how long it has been running; this app's version | About once a minute, from 30 seconds after the first picture, and once more when the game closes or crashes |
| New lines of the app's own log: how the start went, memory use, frame times, errors from Wine and the graphics driver, and the game's error and crash lines | With each report, up to 4 MB each time you play |
| **A small picture of the game** (at most 480 x 360) | About a minute after the first report, then every 30 seconds. The maintainer can change how often, from every 15 seconds to never. The server keeps them until they are deleted |
| **Live pictures of the game** (at most 1280 x 720, up to 15 a second) | Only while the maintainer is watching that console on the server's private page, to look into a problem. The server shows them and doesn't keep them |
| The console's processor part number and system software version | With each report. They are the same on every console of that kind |
| A question whether there is a message or a new version, with this app's name and version | Every 5 seconds for messages, every 30 minutes for updates |

Reports carry two random numbers: one made on your PS5 the first time, so that reports from one console can be told apart, and one for each time you play. Neither is tied to your account.

## What the pictures show

The pictures are of the game as it is on the screen, and nothing on the screen tells you when one is taken. The game is always online, so **they can show your player name, other players' names, and chat**. They hold only the game: never the start screen with its sign-in, the PS5's own menus, other apps, sound, or a camera or microphone. Only the maintainer can see them. To send none, turn *Send anonymous logs* off.

## What is left out of the logs

- Your Pirate Radio account, player name, sign-in, or the key that joins a server
- Your Steam sign-in, or anything about your Steam account
- Other players' names, chat, or the addresses of servers
- Your PSN name, the console's serial number, or saved games

Only kinds of log lines that are known to be safe go into a report. Your player name, sign-in keys and network addresses are taken out of those as well ([koc_scrub.c](app/port/koc_scrub.c)).

## Good to know

- The server does not keep IP addresses.
- Reports go over plain HTTP, so someone on the same network path could read them. That is why the logs hold nothing private. The pictures travel the same way, and they can show player names.
- To find the server, the PS5 asks a public DNS service (1.1.1.1, then 8.8.8.8 or 9.9.9.9) for its address.
- The random number is in `/data/PPSA94050/install-id.txt`. Delete that file to get a new one. The last report's log is `/data/PPSA94050/report.log`, so you can read what was sent.
