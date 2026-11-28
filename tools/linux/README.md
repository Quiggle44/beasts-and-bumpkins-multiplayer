# Linux (Wine) — experimental

*Beasts & Bumpkins* is a Windows game: on Linux it runs with **Wine** (or Proton, Lutris, Bottles…). The network module `dsound.dll` is plain Win32 code and is loaded by Wine when told to (`WINEDLLOVERRIDES="dsound=n,b"`). `Linux-Launcher.sh` opens a launcher window that does what the Windows launchers do; `bbmp.py` does the same from the command line.

The Map Workshop needs nothing special: open `mp_tools/Map-Workshop.html` in Chromium or Chrome (Firefox works too, but saves by download).

## Setup

1. Install Wine and Python 3 with Tk (e.g. `sudo apt install wine python3 python3-tk`).
2. Copy the whole game folder from a Windows install **with the [modernization patch](https://github.com/Quiggle44/beasts-and-bumpkins-patch) applied** (the patched `BEASTS.EXE`, the `.BOX` files, its `data` folder and the `mp_tools` folder of the release). The multiplayer module does not work with the original 1997 executable.
3. Open the launcher window, or run the commands below. The game folder is found when the scripts sit in `<game>/mp_tools/linux`; otherwise choose it in the window, or add `--game /path/to/game`.

## Launcher window

Double-click `mp_tools/Linux-Launcher.sh` (or run `python3 mp_tools/linux/bbmp_gui.py`). It needs Python's Tk module: package `python3-tk` on Debian/Ubuntu, `python3-tkinter` on Fedora, `tk` on Arch.

The window has the same tabs and settings as the Windows launchers: **Host the game** (map with preview, mode, occupant and team of each village, computer level, network delay, diseases, starting gold, technology, fog of war, port), **Join a game** (host address) and **Play alone**. At the bottom: the game folder (found automatically, or *Choose…*) and the Wine command (`wine` by default; put the path of another Wine, e.g. Proton's, if needed). The settings are remembered in `mp_tools/linux.cfg`; the language button switches between English and French.

## Commands (without a window)

```sh
python3 bbmp.py maps                                   # list the maps of <game>/maps
python3 bbmp.py solo "my map.MIS"                      # play a map alone (load game, slot 10)
python3 bbmp.py host "my map.MIS" --villages h,h,o,a   # host: you + 1 human + 1 computer
python3 bbmp.py host "my map.MIS" --mode teams --villages h,h,h,h --teams 0,0,1,1
python3 bbmp.py join 192.168.1.20                      # join a host (port 47621)
```

Options: `--name`, `--mode versus|coop|teams`, `--ai 0-3`, `--delay N` (4 on a LAN, 8–12 over the Internet), `--gold`, `--tech`, `--disease`, `--no-fog`, `--port`, `--lang en|fr`, `--wine "command"` (another Wine, e.g. Proton's), `--wine-ddraw` (ignore a `ddraw.dll` wrapper in the game folder), `--dry-run` (prepare without starting the game).

Linux and Windows players can play together: they use the same module and the same protocol.

Over the Internet, open TCP port 47621 on your router towards the host (the Linux script does not do UPnP yet).

## If the game does not start

- **Registry**: the Windows installer writes into the registry the path of each `.BOX` file and the game folder; without them the game looks for its files on the CD (`D:\`) and stops. The launcher writes these keys into the Wine prefix before every launch (`mp_registry.reg` in the game folder), pointing at the game folder. To do it by hand: `wine regedit mp_registry.reg`.
- **Another Wine** (Heroic, Lutris, Proton…): use the same prefix as that program, e.g. Wine command `env WINEPREFIX=/path/to/prefix /path/to/wine`.
- **Black screen or graphics errors** with a `ddraw.dll` wrapper (cnc-ddraw) in the game folder: tick *Wine's DirectDraw* (`--wine-ddraw`), or set `renderer=gdi` in `ddraw.ini`.

## Checking that it works

After a game, `mp_log.txt` in the game folder shows what the module did. If something goes wrong, keep that file: it says where the module stopped.
