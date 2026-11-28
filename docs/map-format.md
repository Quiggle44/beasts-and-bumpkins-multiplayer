# Beasts & Bumpkins data formats

Reverse-engineered from `BEASTS.EXE` (English version, 1997) and the game data. All values are little-endian. Addresses `0x4xxxxx` refer to code in the executable.

**Validation**
- The 30 missions are read and rewritten **byte for byte**, and `MISSIONS.BOX` is rebuilt identically.
- All 624 sprites of `VIDEO.BOX` decode.
- Rendering a map with the real tiles reproduces the look of the game.

| File | Content |
|---|---|
| `MISSIONS.BOX` | 30 `.MIS` missions |
| `MISTEXT0.BOX` | briefings and letters (`M1.TXT`, `MIS1-2.TXT`…) |
| `MISC.BOX` | `.fdf` fonts, localised strings `strings0-4.txt`, `setup*.txt` |
| `VIDEO.BOX` | **all graphics**: 624 `.MFB` sprites (tiles, buildings, units, interface) |
| `SPEECH0.BOX` | voices (`.M10`) |
| `BB*.FAT` | **sound banks** (16-bit samples), not graphics |
| `*.VID` | videos |
| `BEASTS.EXE` (resources) | 256-colour palettes: `PALETTE`, `SPRING`, `SUMMER`, `AUTUMN`, `WINTER`, `MISSIONPALETTE*`… |

---

## 1. `.BOX` archive

`BOX` + a 5-byte header, then the entries one after another until the end of the file. There is no table of contents.

| Offset | Size | Content |
|---|---|---|
| 0x000 | 256 | name (zero-terminated) |
| 0x100 | 256 | original source path |
| 0x200 | 16 | Windows `SYSTEMTIME` |
| 0x210 | 4 | size n |
| 0x214 | n | uncompressed data |

## 2. "Zero RLE" compression (inside `.MIS`)

`u32 size`, then the stream: a non-zero byte is copied as is; `00 n` produces n zeros.
The game's encoder sometimes reads past the end of its buffer: cut at the expected size.

## 3. `.MIS` mission (MAPV1.20 to 1.25; the game writes 1.25)

| Order | Field |
|---|---|
| 1 | `MAPV1.2x` (8 bytes), name (64 bytes), width and height (u8, always 192) |
| 2 | map: 192 compressed rows of 192 × 12 bytes |
| 3 | 2 × u32 (old pointers), u32 number of slots (5000) |
| 4 | objects: for each slot, u8 present → compressed object of 0x13A bytes + extras |
| 5 | u32 n + n × u32 |
| 6 | **5 player blocks** of 0xD00 bytes (players 0 to 3, then 4 = neutral / creatures) |
| 7 | u32 n + n × 0x408 bytes (messages) |
| 8 | 48 bytes of globals (camera…) |
| 9 | **scripts** (§ 3.4) |
| 10 | settings: tech (u8), diseases (u8), ?, mission number (u8), music (u8); + 2 × u32 if ≥ 1.24 |
| 11 | 2 bytes + compressed block of 0xB54 bytes + 12 bytes |
| 12 | terminator `0x40` (absent if ≤ 1.21) |

Version differences: the block cursor exists from 1.21, the block "tail" from 1.22, the 8 settings bytes from 1.24.

### 3.1 Map cell (12 bytes, index `(y*192+x)*12`)

| Byte | Meaning |
|---|---|
| 0 | **terrain** (see § 5.2) |
| 1 | **road overlay**: 0 = none, n = image n−1 of `roads.MFB` |
| 5 | height / mark cleared on load (before 1.15) |
| 6 | **counter of objects blocking the cell** (the game increments it when placing, decrements when removing) |
| 8–11 | flags (see § 8) |

### 3.2 Object (0x13A = 314 bytes)

| Offset | Meaning |
|---|---|
| 0x04–0x37 | 13 pointers to other objects (rebased on load) |
| 0x62 / 0x66 | world position, 16.16 fixed point (tile × 65536 + 0x8000) |
| 0x86 | **depth** = X + Y (16.16), sort key of the object list (§ 8.1) |
| 0xD4 | **type** (0–231) |
| 0xD8 / 0xD9 | **tile x / y** |
| 0xF2 | sub-type (e.g. potion: 0x54 to 0x56) |
| 0xF3 / 0xF4 | trade or species (villager, creature) |
| 0xF7 (= 0xF8) | **owner**: 0–3 = player, 4 = neutral. Scenery (trees…) often belongs to player 0. |

Extras written after the object, in this order: `[0xF0]` bytes if the pointer at 0xEC ≠ 0; 32 bytes if the type = 0x62; 2 bytes if the pointer at 0x38 ≠ 0.
Function `0x454370` maps each type to its sprite.

**Main types** (official names from `strings0.txt`): 0/5/6 tree, 1 church, 2 peasant hut, 29 stone wall, 36 spike trap, 47 well, 51 farm, 53 bakery, 54 brewery, 66 town hall, 69 builders guild, 75 tower, 78 wheat, 79 apple tree, 86 wizards guild, 98 ownership flag, 103 **villager**, 104 **creature**, 108 zombie, 110 cow, 111 chicken, 129 fence, 145 archers guild, 152 knights guild, 154 prison, 157 stables, 161 gold, 169 gate, 207 footmen guild, 221 lookout post…
Types 113 to 127, 137, 146, 153… appear to be the **under construction** versions of buildings (same sprite).

### 3.3 Player block (0xD00 bytes)

| Offset | Meaning |
|---|---|
| 0x44 | u32: set to 1 for the 5 players at the start of every game (not a "human" flag) |
| 0x49 | u8: player number |
| 0x4A | i32: **gold** (8000 by default) |
| 0x7E | u16[232]: number of the player's objects **per type** (must match the map) |
| 0x2BF…, 0x300… | state tables (64 entries) cleared on load |
| 0xA00… | statistics (Stats screen: population, births…) |
| 0xC38–0xC44 | 4 × u32: territory rectangle (0, 0, 191, 191 by default) |

### 3.4 Scripts

5 pages (0 to 4, one per player) of 32 blocks each. A block reads "**IF** all its conditions are true **THEN** run its actions".

```
per page: 32 × block, then u8 flag
block:  u32 nA, nA × ACTION [14-byte header][u16 L][L-byte body]
        u32 cursor (≥1.21)
        u32 nC, nC × CONDITION (24 bytes)
        u32 tail (≥1.22)
```

**Condition (24 bytes)**: `u8 type`; `u32 a` at +2, `u32 b` at +6, `u32 c` at +0xA.

| Type | Name | Parameters |
|---|---|---|
| 1 | TIME | a = time |
| 2 / 3 | GOLD_ABOVE / BELOW | a = player, b = gold |
| 4 / 5 | COUNT_ABOVE / BELOW | a = player, b = object type, c = count |
| 6 | DESTROYED | a = object |
| 7 | IN_TILE | a = object, b = x, c = y |
| 8 | UNHAPPY | a = object |
| 9 | CAPTURED | a = player, b = object |
| 10 | REACH_OBJECT | a = object, b = target |
| 11 | GLOBAL_FLAG | a = flag, b = value |
| 12 | TYPE_REACH_OBJECT | a = type, b = target |
| 13 | SEX_REACH_OBJECT | a = sex, b = target |
| 14 | SACRIFICE | a = object |

**Action**: the body starts with `u16 type, u16 L`.

| Type | Name | Body fields |
|---|---|---|
| 1 | WALK | u32 object at +8, x at +5, y at +6 |
| 2 / 3 | ATTACK / ATTACK_OBJECT | — |
| 4 | CREATE_OBJECT | type at +5, x at +6, y at +7 |
| 6 | POST_LETTER | text at +5 (e.g. `open[mis1-2.txt]`, a file of MISTEXT0.BOX) |
| 17 / 18 | ACTION / SPELLCAST | — |
| 19 | SET_STAT | u32 object at +6, stat at +0xA, u32 value at +0xC |
| 20 | END_MISSION | +5 = 1 → victory, otherwise defeat |
| 21 | SET_GLOBAL | flag at +5, u32 value at +6 |
| 22 | REWARD | player at +5, u32 gold at +6 |
| 23 | DELETE_OBJECT | u32 object at +6 |
| 24 | PLAY_TRACK | u32 track at +6 |
| 25 | PLAY_SAMPLE | u32 at +6 (or +0xA) |

An object is designated by its slot number in the table of 5000.
Example, mission 1: `IF villagers(p0) > 5 AND cows(p0) > 3 THEN victory`.

---

## 4. `.MFB` sprites (VIDEO.BOX)

18-byte header: `MFB100|MFB101`, `u16 w`, `u16 h`, `i16 ox`, `i16 oy` (anchor = foot of the sprite), `u16 flags`, `u16 frame count`.
- `flags & 2 = 0`: raw frames of w×h bytes. The transparent colour is that of pixel (0,0), except for ground tiles where it is 0.
- `flags & 2`: each frame = `u32 size` + RLE stream. The escape byte E is constant per file: it is the transparent colour and the first byte of the stream. `E n` = n transparent pixels; any other byte = one pixel.

## 5. Terrain

### 5.1 Tiles
- `maptile.MFB` (summer, spring, autumn) and `winter.MFB` each hold 132 diamonds of 77×45 px.
- The isometric grid advances by half a diamond: 38 px in x, 19 px in y. Screen position of tile (x, y) = ((x−y)·38, (x+y)·19).
- Palette = the season resource of the executable (`SUMMER`, `WINTER`…).

### 5.2 Terrain byte → image (render code `0x40C9C2`)

| Value | Image |
|---|---|
| 0–97, 114–131 | `maptile[v]` (0–3 grass, 6–26 water and shores, 27–79 sand and grass, 80+ dirt, rock…) |
| 98–113 | `rockrim[v-98]` (cliff edges) |
| 200 / 201 | `forest1` / `forest2` (frame 1 in winter), on grass |
| 202–217 | grass (`maptile[0]`), relief drawn elsewhere |
| 225 / 226 | `tester` / `tester2` |
| 227–231 | `rock02` … `rock06` (rock masses) |
| 234–250 | `maptile[v-119]` |

Walkable = bit 0x4 of the tile table at `0x6A9092` (8 bytes per tile). Not walkable: water 6/7 and shores 10–26, forest 200/201 and its edge 202–217, rocks 227–231 and their edge 98–113.

## 6. `.FAT` sound banks

Header `0.30` + `u32 n`; then n entries of 16 bytes: `u32 offset`, `u32 size`, `u32 (1|2)`, 4 bytes. The content is 16-bit PCM.

## 7. Still unknown (irrelevant for the editor and multiplayer)
- The 14-byte header of actions, the block "cursor" and "tail".
- Most of the 0xD00 bytes of the player block (statistics).
- The season of a map is not stored in the `.MIS`.

---

## 8. Rules for writing a map (used by the Map Workshop)

- **Object list**: all present objects form a doubly linked list. The pointer at +4 is the next object, +8 the previous one; the first u32 after the map ("selection pointer") is the **head**. The list is sorted by depth (§ 8.1). A pointer is `base + slot × 0x13A`, where `base` is the 2nd u32. Checked on the 30 missions; an unsorted list means objects are not drawn.
- **Other object pointers** (0x0C–0x37: targets, home…): rare; 0 is accepted.
- **Counters**: `player block +0x7E` must equal exactly the number of the player's objects per type (checked on 34,800 values); they are recomputed on save.
- **Position** of an object: 0x62/0x66 (16.16), the x/y pairs at 0xD6/0xD7, 0xD8/0xD9, 0xDB/0xDC, 0xDD/0xDE, 0xDF/0xE0, and the depth at +0x86.
- **Camera**: globals 1 to 6 = isometric screen coordinates ((x−y)·38, (x+y)·19); global 0 = elapsed time (0 for a new map).
- **Scripts = state machines.** Each page starts at block 0. Entering a block runs its actions. Each condition is a **transition**: its byte +0x0E is the target block, and byte +0x0F is 1.
- **Known action bodies**: victory `14 00 06 00 00 01`, defeat `14 00 06 00 00 02`, create object `04 00 0A 00 [player] [type] [x] [y] 00 CD`, reward `16 00 0A 00 [player] 00 [u32 gold]`. The 14-byte header is `01 CD 00 00 00 00` + 8 zeros (the game rewrites the pointer on load).
- **Starting kit** of mission 1 (player 0): ownership flag (98), campfire (143), crate (144), 6 villagers (103), placed around the flag.
- **Ground marks of a finished building** (u32 of the cell at +8): `0x2 | 0x200000` on the building area, `0x100000` on the entrance tile, `0x400` on the doorstep in front of it. Without the entrance mark, a villager sent into the building walks there and then ignores it.

### 8.1 Object depth (+0x86)
- `+0x86` = X + Y in 16.16 (sum of the u32 at +0x62 and +0x66). Checked on 1,591 of the 1,592 mission objects. It is the sort key of the list and the renderer uses it.
- `0x434830` walks the list up to the visible depth: objects beyond it do not get their screen frame or draw counter updated. A value inherited from a template placed elsewhere makes the object **invisible** on screen (the minimap, which reads cells, still shows it).

### 8.2 Ground marks placed by the game
- Placing an object: `0x448680`. Bit 0x4 if the type table (+0x52) asks for it; 0x200000 for types 49, 57, 78, 111; then the 11×11 grid of the type table (`0x663538 + 0x392·t`, +0x150) centred on (−5,−5) → bits 0x2|0x200000. Removing: `0x448B40`.
- The type table is built at start-up (`0x40ED09`), not read from a file.
- The loader (`0x415ED0`) recomputes +0x58 (sprite set), clears +0x5C, rewrites +0x8E (slot number) and rebases the pointers +0x04…+0x34; it does **not** redo the ground marks (version ≥ 1.25): the editor must write them.

## 9. Loading a map without touching the missions: saved games

- A **saved game is a complete .MIS file**: `savegam0.sav` to `savegam9.sav` in the game folder, written by the same routine as the mission editor (`0x4159C0`) and read by the same loader (`0x415ED0`).
- The "Load game" menu lists the **10 slots** and shows the **64-byte name** of the map as description.
- "Restart mission" reloads the last file loaded (name kept at `0x5116D0`).
- Custom maps use mission number 30 (the last one) so that a victory does not chain into the campaign.
- The launchers install a map from the maps folder into slot 10, start the game, then restore the original save. `MISSIONS.BOX` and `BEASTS.EXE` are never modified.

## 10. Object templates generated outside the game

90 object types appear in no mission. To get templates for them, the game code was run under Linux in 32-bit mode with every Windows import stubbed: `0x40D020` fills the type table (`0x6635A0 + type × 0x24A`, fully hard-coded), then object creation `0x433BA0` (thiscall, `ecx = 0x553F90`, args player, type, x, y, z in 16.16) is called for each type. The static map grid at `0x559B60` (192 × 192 × 12 bytes) then shows each object's footprint and ground marks. The result (44 templates, footprints, doors) is in `editor/data.json`; the Map Workshop only uses them when no mission provides the type. `Extract-Objects.bat` can dump templates from a running game instead.
