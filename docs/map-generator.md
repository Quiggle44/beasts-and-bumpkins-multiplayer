# Map generator

*Generate…* in the Map Workshop builds a 192 × 192 map for 2, 3 or 4 players where **every player gets the same terrain, the same camp and the same scenery**, and every village can reach the others on foot.

## Principle

1. One quarter of the map (96 × 96) is designed around a virtual camp: terrain style, paths to the neighbours and to the centre, lakes, rocks, woods, scattered trees…
2. The quarter is copied to the whole map according to the chosen **symmetry**, using exact grid transformations (mirrors, quarter turns, diagonal mirrors). For sector layouts (3 players, diamond, face to face, diagonal) the quarter is bent into angular sectors around the centre, then the exact symmetries are imposed cell by cell.
3. Each player's camp (buildings, inhabitants, animals, starting kit) is placed at its site, cleared of terrain on every symmetric copy.
4. Scenery is placed for player 1 in its own area and copied to the other players with the same transformations; a group (graveyard, pen) is placed for all players or not at all.
5. The result is checked: walkability from every camp (breadth-first search), the Workshop's *Check*, and exact symmetry. If a seed fails, the next variants are tried.

## Terrain styles

Open plain, countryside (meadows, dirt, groves), islands linked by causeways, archipelago, forest with clearings and paths, rivers and fords, lakes and marshes, desert and oases, canyon, valleys and narrow passes, rock maze, or random. Lakes, rocks, woods, trees, flowers, meadows, dirt and sand are adjustable on every style.

## Symmetries

| Players | Symmetry | Layout |
|---|---|---|
| 4 | **Mirrors** | camps in the corners, map mirrored on both axes |
| 4 | **Pinwheel** | camps shifted along the edges, terrain and scenery turn by a quarter turn from one player to the next, spiral arms |
| 4 | **Diamond** | camps at the middle of the edges, symmetric along both axes and both diagonals (neighbour distance limited to about 110 tiles by the geometry) |
| 3 | **Triangle** | left-right mirror; walking distances equalised (8-direction moves) |
| 3 | **Whirl** | same sites, rotation without mirror, spiral arms |
| 2 | **Opposite corners** | point symmetry |
| 2 | **Face to face** | left against right |
| 2 | **Diagonal** | opposite corners, mirrored along the diagonals |

Round layouts fill the map corners by folding the terrain back inwards.

## Teams (4 players)

*Teams* chooses which players are allied: 1+2 against 3+4, 1+3 against 2+4, or 1+4 against 2+3. Allies start side by side and the map is mirrored left-right and top-bottom, so both teams and both allies have exactly the same ground. Two distances are set: between neighbouring villages (the closest opponent) and between allies; the Workshop shows the possible range for the current camp.

## Other settings

Free space around camps, path width, map centre (pagan stones, fountain of youth, dark altar, lake, rocky massif, grove, nothing), roads from the villages to the centre, buildings of each camp, cows and chickens, starting inhabitants (peasants, builders, guards, footmen, archers, knights), apple trees, beehives, poisonous mushrooms, complete graveyards, traps, treasures, wild creatures and their species, starting gold and technology. The seed gives a new variant with the same settings.

## Info sheet (`<map>.json`)

*Save into the game's maps folder* writes, next to `<map>.MIS`, a small JSON file that the launchers display under the map preview:

```json
{
 "format": 1,
 "nom": "Generated map",
 "joueurs": 4,
 "enregistree": "2026-11-08T12:40:24.371Z",
 "generee": true,
 "retouchee": false,
 "terrain": "Open plain",
 "symetrie": "Teams, allies side by side (Players 1 and 2 against 3 and 4)",
 "distance": 139,
 "graine": 5,
 "or": 8000,
 "technologie": 5,
 "equipes": [0, 0, 1, 1],
 "allies": 50
}
```

| Key | Meaning |
|---|---|
| `nom`, `joueurs` | map name, number of villages |
| `generee`, `retouchee` | made by the generator; edited by hand afterwards |
| `terrain`, `symetrie` | labels in the language used when saving |
| `distance`, `allies` | walking distance between neighbouring villages / between allies (tiles) |
| `graine`, `or`, `technologie` | seed, starting gold, technology level |
| `equipes` | team of each village: the launchers switch to teams mode and preset the alliances |

The keys are French for compatibility with existing maps.
