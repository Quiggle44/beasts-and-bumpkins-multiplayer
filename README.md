<p align="center">
  <img src="docs/images/banner.svg" alt="Beasts &amp; Bumpkins Multiplayer" width="100%">
</p>

<p align="center">
  <b>Bring multiplayer back to <i>Beasts &amp; Bumpkins</i> (1997).</b><br>
  Skirmish for up to 4 players, on a local network or over the Internet, with your own maps.
</p>

<p align="center">
  <a href="../../releases/latest"><b>⬇ Download Release v1.0</b></a> ·
  <a href="#quick-start">Quick start</a> ·
  <a href="#map-workshop">Map Workshop</a> ·
  <a href="docs/network.md">How it works</a> ·
  <a href="README.fr.md">Français</a>
</p>

---

*Beasts & Bumpkins* was designed for multiplayer: the lockstep engine, the command queue and the sync check are all still inside `BEASTS.EXE`. Only the network transport and the menus were removed before release. This project plugs them back in, on top of the [modernization patch](https://github.com/Quiggle44/beasts-and-bumpkins-patch), **without modifying any game file**. A small `dsound.dll` placed next to the game does everything in memory, and single player stays exactly as it was.

## Features

| Feature | What you get |
|---|---|
| 🏰 **Up to 4 villages** | each player leads their own village; empty seats can be computer villages or left out |
| ⚔️ **Three game modes** | **Versus** (last village standing) · **Coop** (all humans against the computer) · **Teams** (any alliances, team chat with `/a`) |
| 🤖 **Computer villages** | four levels: passive, easy, normal, hard. They raise armies and attack. |
| ⚙️ **Settings before the game** | map, villages, teams, starting gold, technology level, diseases, fog of war, network delay |
| 🗺️ **Custom maps** | the host's map is sent automatically to every player and checked |
| 🌍 **LAN & Internet** | opens the port on your router (UPnP), finds your public address, warns about CGNAT |
| 🔌 **Reconnection** | a player whose game crashed rejoins the running game and catches up at high speed |
| 🌫️ **Fog of war** | each player only sees what their own team watches |
| 📊 **End-of-game report** | an HTML page with rankings and charts (villagers, soldiers, buildings, gold) |
| ✏️ **Map Workshop** | map editor in the browser, using the graphics of your own copy of the game |
| 🎲 **Map generator** | fair, symmetric maps: 11 terrain styles, 8 symmetries, team layouts |
| 🇬🇧 🇫🇷 **English & French** | launchers, Map Workshop and in-game messages |
| 🐧 **Windows & Linux** | Linux players run the game with Wine and play with Windows players |

## Fair maps, generated in one click

Every player gets **the same terrain, the same camp and the same scenery**, and every village can reach the others on foot. Pick a terrain style, a symmetry, the distance between villages and what each camp contains. The generator checks the result before you save it.

<p align="center">
  <img src="docs/images/symmetries.png" alt="Eight symmetries of the map generator" width="100%">
</p>

**Team games**: choose who is allied (1+2, 1+3 or 1+4). Allies start side by side and both teams get exactly the same ground. The launchers read the teams from the map and set the alliances for you.

<p align="center">
  <img src="docs/images/teams.png" alt="Team layouts of the map generator" width="76%">
</p>

<sub>Generator previews. Blue: water · dark green: forest · grey: rocks · orange: dirt · beige: sand · coloured frames: players' camps.</sub>

## Quick start

> You need your own copy of *Beasts & Bumpkins* (English Windows version, 1997). No game file is included here.

> [!IMPORTANT]
> The **[Beasts and Bumpkins modernization patch](https://github.com/Quiggle44/beasts-and-bumpkins-patch)** must be installed first. The multiplayer module is made for the patched `BEASTS.EXE` and does not work with the original 1997 executable. Install the patch and start the game once with it, then add the multiplayer tools.

1. **Install** the [modernization patch](https://github.com/Quiggle44/beasts-and-bumpkins-patch) and check that the game starts.
2. **Download** the [latest release](../../releases/latest) and extract it **into the game folder** (next to `BEASTS.EXE`). You get an `mp_tools` folder.
3. **Start** `mp_tools\Multiplayer-Game.bat` (local network) or `mp_tools\Online-Game.bat` (Internet).
   - **Host**: choose the map, the mode and who plays each village, then *Start*. Give your address to your friends.
   - **Guests**: choose *Join a game*, enter the host's address, then *Start*. The map is downloaded automatically.
4. On first launch, **allow `BEASTS.EXE`** in the Windows firewall.

In the game: **Enter** opens the chat, `/a message` talks to your team, and the host can type `/kick N` to stop waiting for player N.

All players must use the same release.

### On Linux

Install Wine and Python 3 with Tk (`sudo apt install wine python3 python3-tk`), copy the game folder **with the [modernization patch](https://github.com/Quiggle44/beasts-and-bumpkins-patch) already applied** and `mp_tools` inside, then start `mp_tools/Linux-Launcher.sh`. It has the same tabs as the Windows launchers (host, join, play alone) and sets up Wine for the game. Linux and Windows players can play together. Details: [tools/linux/README.md](tools/linux/README.md).

## What's in the box

| Tool | What it does |
|---|---|
| `Multiplayer-Game.bat` | host or join a game on a local network |
| `Online-Game.bat` | the same over the Internet, with automatic port opening and address detection |
| `Play-a-Map.bat` | play any custom map alone |
| `Map-Workshop.html` | map editor and generator (open with Edge or Chrome) |
| `Original-Editor.bat` | unlocks the game's own hidden editor (F11), with an object palette and F9 to save |
| `Linux-Launcher.sh` | the launcher window for Linux (Wine): host, join or play alone |

## Map Workshop

The Workshop opens in your browser and reads `VIDEO.BOX`, `BEASTS.EXE` and `MISSIONS.BOX` from your game folder, so maps are drawn with the real graphics. Nothing is uploaded anywhere.

- Paint terrain and roads, then place buildings, villagers, animals, creatures, traps and treasures.
- Place each player's starting camp in one click.
- **Check** finds placement problems before you play: overlapping buildings, units stuck, starting points too close…
- **Generate…** creates a symmetric map from your settings ([details](docs/map-generator.md)).
- **Save into the game's maps folder**: the launchers show the new map first, with a preview.

## How it works

The game runs in **lockstep**: every PC executes the same commands at the same turn, and only the commands travel over the network. The module:

- hooks the game's own *send* and *ready* functions;
- relays commands through the host (TCP, star topology);
- keeps the random generator shared during the simulation;
- compares a hash of the game state every turn to catch any desync.

It also adds what the original never had: computer opponents, teams, fog of war, victory rules, chat, reconnection and an end-of-game report.

Read more in [docs/network.md](docs/network.md) and [docs/map-format.md](docs/map-format.md) (reverse-engineered file formats).

## Building from source

`dsound.dll` is plain C with no C library and no Windows SDK. It builds with clang + lld-link, also on Linux:

```sh
cd dll && sh build.sh                     # -> dll/build/dsound.dll
gcc -O2 -o test_game core.c plat_posix.c test_game.c -lpthread   # network core tests (Linux)
python3 editor/build.py                   # -> dist/Map-Workshop.html
```

| Folder | Content |
|---|---|
| `dll/` | game module: network core, game hooks, Windows layer, results page, tests |
| `tools/` | PowerShell launchers, and the Linux launcher (Python) in `tools/linux` |
| `editor/` | Map Workshop source |
| `docs/` | technical documentation |

Code comments are mostly in French.

## Status

**Release v1.0** (network protocol 31).

- **Tested extensively on Linux**, with several processes, random commands, crashes, disconnections and reconnections: the network core.
- **Played in the real game on Windows**: games with several players and with computer villages.
- **Runs on Linux with Wine** (wine-staging 11): the game starts from the Linux launcher.
- **Still need more real-game testing**: the accelerated catch-up after a reconnection, and some newer settings.

Bug reports and feedback are welcome in the issues.

## Credits

- [Beasts and Bumpkins modernization patch](https://github.com/Quiggle44/beasts-and-bumpkins-patch), required by this project.

## Legal

This is an unofficial fan project, not affiliated with or endorsed by the rights holders of *Beasts & Bumpkins*. It contains no game files: graphics and missions are read from your own installation. The editor's `data.json` holds small tables derived from the game data (object names, footprints, object templates), which the editor needs to create objects.
