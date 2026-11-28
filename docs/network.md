# The network module (`dsound.dll`)

Static analysis of `BEASTS.EXE` (English version, 1997) and design of the module. Addresses are memory addresses in the executable.

## 1. What the original game still contains

The game was designed for **lockstep** multiplayer: every PC executes the same commands at the same turn, and only the list of commands travels. The whole engine is still there and even runs in single player: command queue, turns, local player, sync check. **Only the network transport and the menu screens were removed**: the send and wait functions were reduced to a local loop. So the module does not write a multiplayer game from scratch: it plugs a transport back into existing hooks.

### Network object (`0x513458`)

| Field | Meaning |
|---|---|
| +0x00 | state: 0 idle, 1 ready, 2 session, 3 connected, 4 playing |
| +0x0C | index of the local player in the session |
| +0x20028 | **number of players** whose commands are executed every turn |

| Function | Role | State in the release |
|---|---|---|
| `0x401200(msg)` | **post a command** in the outbox (`0x4DE758`, 256 bytes per message) | kept |
| `0x4012B0` | **send**: moves one message from the outbox to the local player's inbox | **local loopback** |
| `0x4012E0` | **ready for the next turn?** | **always returns 1** |
| `0x4012F0` → `0x401390` | **execute the turn**: the first message of each player 0…n−1 | kept |
| `0x4013D0` | dispatcher of the 25 command types | kept |

Inboxes: `0x48E758 + player × 0x10000` (256 messages of 256 bytes), counters `0x48E740[player]`.

### Game loop (`0x40B4E4`–`0x40B612`)

- Clock: `timeGetTime` (`0x484740`). The **simulation advances in 28 ms steps**.
- One **turn** = `0x4842B8` steps (the "net speed", set by command 8, hence synchronised).
- A turn: `if net.ready()` → `net.execute()` (one message per player) → `net.send()` → the simulation advances N steps.
- `ready()` is called **every frame**, but the turn only runs when its time slot has come and no step is left to simulate: `ready()` must be able to answer "yes" several times for the same turn.

### Commands

Format: `u16 type`, `u16 size`, `u8 player` (+4), then data. The dispatcher acts on the **player named in the message**: the engine already supports several humans.

| Type | Effect |
|---|---|
| 1 | order on an object (move…) |
| 2, 3, 7, 17, 18 | orders on the player's selection |
| 4 | build (`0x42E4E0`: player, type, x, y) |
| 8 | **net speed** (steps per turn) |
| 10 / 11 | **pause / resume** |
| 14 | **sync check**: carries the random seed; a mismatch shows "Network sync has been lost!" |
| 20 | **end of mission** (`0x428CE0`: +5 = 1 victory, 2 defeat) |
| 24 / 25 | music / sound effect |

### Local player: `0x4843F0`

The whole interface builds its commands with the player block of `0x4843F0`. In a network game each PC puts its seat here and in +0x0C of the network object.

### Determinism

- **Random**: a single generator (seed `0x48CBA4`), reset to `srand(1)` at each mission load. Most users belong to the simulation; a few are called from the display loop, sounds and the window procedure: they get a separate generator.
- **Clock**: the simulation does not read it (except message, music and sound functions without effect on the game).
- **Saving during a network game** also resets the random generator: it is not supported.

## 2. Loading and hooks

- The DLL is called `dsound.dll` and sits in the game folder. Windows loads it instead of the system DLL; it forwards `DirectSoundCreate` (the only function used by the game and QMixer) to the real one.
- **Without `mp_session.ini` (or `mp_editeur.ini`) it does nothing else**: single player is strictly unchanged.
- No file is modified. Hooks are written **in memory**, after checking the expected bytes; on any difference the module disables itself.
- Built with clang and lld-link, without SDK or C library.

| Address | Replaced by |
|---|---|
| `0x4012B0` `send()` | takes one command from the outbox and sends it with a hash of the game state |
| `0x4012E0` `ready()` | returns 1 only when the packet of the turn has arrived; puts each seat's command in its inbox; number of players = number of seats |
| `0x46BE20` / `0x46BE00` `rand` / `srand` | shared random during the simulation, separate random otherwise |
| call `0x40B5B7` (turn), `0x40B53F` (simulation step), `0x40B3ED` (init) | "simulation" context |
| call `0x4347BF` (object update) | versus: local player = owner of the object when human |
| call `0x4013AF` (command execution) | coop: selection of each seat |

During the simulation the local player is the same canonical player on every PC; during the update of a human object it is the object's owner, so every human gets the "human" treatment. Display-only reads of the local player (gold shown, hints, floating numbers, voices, harvest messages, "enemy in sight") are redirected to the player of this PC.

## 3. Network

- Star topology over TCP, default port **47621** at the host.
- Send number k of each PC is the command for turn k + delay (4 turns by default on a LAN, 8 over the Internet; one turn = 56 ms).
- The host broadcasts the packet of a turn as soon as it has every seat's command. A seat that left receives empty commands.
- Every command carries a hash of the state: random seed, position, type and owner of objects, players' gold. **A mismatch shows "DESYNC at turn N"** and is logged; the last turns are dumped to `mp_desync.bin`.
- Everything is logged in `mp_log.txt` in the game folder.
- **Map transfer**: guests download the map from the host and check its CRC.
- **Chat** (frame 13): Enter opens the input line; messages bypass the simulation. `/a message` = team chat. `/kick N` (or `/exclure N`) on the host stops waiting for player N.

### Session file `mp_session.ini` (written by the launchers)

| Key | Meaning |
|---|---|
| `role` | `host` or `client` |
| `host`, `port` | host address (guests) / listening port (host) |
| `name` | player name |
| `seats`, `players` | number of human seats; village of each seat |
| `mode` | `versus`, `coop` or `equipes` (teams) |
| `villages` | `h`, `o` or `a` per village: human, computer, absent |
| `teams` | team 0–3 of each village |
| `ai` | computer level 0–3 (passive, easy, normal, hard) |
| `delay` | network delay in turns |
| `map`, `mapcrc`, `slot` | map file, its CRC (guests), save slot used to load it |
| `disease`, `gold`, `tech`, `fow` | diseases %, starting gold, technology level, fog of war (empty = as in the map) |
| `lang` | `en` or `fr`: language of the in-game messages |

The host sends its settings to the guests in the WELCOME frame; every PC therefore applies the same settings.

## 4. Game rules added by the module

- **Versus = last village standing.** Participants: human and computer villages present at the start (creatures do not count). A village without villagers is eliminated; the last one standing wins.
- **Teams**: a team without any village standing loses; when only one team is left, all its humans win, including those already eliminated. Ownership comparisons in the simulation (18 sites, prey search, attack orders on allies, fog) use a team table identical on every PC.
- **Coop**: shared victory (no villager left in the opposing villages present at the start, or no creature if there was no opposing village) and shared defeat (no human villager left). Script end-of-mission actions of the map are ignored in network games.
- **Computer villages** (`ai_tick`, inside the simulation, so identical everywhere): reinforcements near the flag, then attacks with their soldiers against the nearest enemy villager.

  | Level | 1st reinforcement | Interval | 1st attack | Interval | Group | Max army |
  |---|---|---|---|---|---|---|
  | Easy | 4 min | 4 min | 12 min | 9 min | 2 | 12 |
  | Normal | 3 | 3 | 9 | 6 | 3 | 20 |
  | Hard | 2 | 2 | 6 | 4 | 4 | 30 |

  Passive: no order. An absent village has all its objects removed at the first turn. The computer's gold is topped up when it falls below 3/8 of the starting gold.
- **Fog of war**: each PC only uncovers what its own team sees; areas discovered but no longer watched are darkened, and enemy units there are hidden (also on the minimap). Display only: the simulation is untouched.
- **Diseases, starting gold, technology**: chosen by the host (or taken from the map) and written into the game every turn (`0x5E5CC1`, players' gold at +0x4A, `0x5E5CC0` = level allowed in the build menu).
- **Disasters** are spread fairly between human villages (shuffled bag, seeded by the map CRC).
- **End-of-game report**: about every minute of play, gold, villagers, soldiers, buildings and cattle of each village are recorded; `mp_resultats.html` (tables and SVG charts) is written in the game folder and copied by the launcher to `mp_tools\resultats`.

## 5. Disconnections and reconnection

- A player who disconnects (connection closed, 20 s of silence, or 60 s without a command while the game waits for them) is **waited for 60 s**, then the game **goes on without them**: their village stays and receives empty commands. Their **seat is kept 2 minutes** from the first disconnection; after that the village is abandoned.
- **Network cut, game still open**: the module reconnects by itself and the host resends only the missed turns.
- **Game crashed or closed**: start the launcher again, *Join*, same address. The host gives the seat back (same name first), the game reloads the map and **replays the whole game at high speed** ("CATCHING UP 45 PERCENT"), then "Game caught up: your turn to play!". During the replay the module returns an accelerated clock to the game loop and draws only 4 frames per second.
- The host and every guest keep all packets of the game (a few MB per hour) and the host keeps a reference hash per turn, so a replay can be checked.
- **Host gone**: guests try to reconnect for 2 minutes, then each continues alone ("ALONE: HOST LEFT").

## 6. Direct launch and the original editor

- With a session present, the intro videos are skipped and the module opens "Load game" on the map's slot by itself.
- **Original editor**: the flag `0x4842A0` (a compile-time setting, 0 in the release) unlocks F11: game → Edit Map → Edit Script. With `mp_editeur.ini`, the module sets it, adds **F9 = save the map** (`editeur_N.mis`), makes the whole map visible while editing, and draws an object **palette** (P player, Q/W category, wheel to choose, X or middle click to place; "Starting camp" places flag, campfire, crate and 6 villagers).
