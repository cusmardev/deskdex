# Creature pack

This folder holds the creatures you catch. It ships with a **starter pack**: 1024 original
creatures drawn by code. `node tools/make-starter-pack.mjs` rebuilds it exactly.

## Add your own designs

Your own characters, your studio's mascots, artwork from a license you hold: anything works as
long as it's an animated GIF.

1. Empty `creatures/` and `shiny/`, then drop in your files.
2. From the project root, run:

   ```bash
   node tools/pack.mjs
   ```

   The script indexes everything into `pack.json`. Entries you already edited by hand are kept.
3. Restart the relay.

> Only publish images you have the right to share: your own work, artwork under a license you
> hold, or freely licensed art.

| Folder        | Contents                                                                  |
|---------------|---------------------------------------------------------------------------|
| `creatures/`  | one animated GIF per creature; **the file name is the creature's name**    |
| `shiny/`      | the shiny version, with the **same file name** as in `creatures/`          |
| `orb/`        | the orb animation: a GIF, or a PNG sprite sheet (frames side by side)      |
| `types/`      | one icon per type: `water.png`, `fire.png`… (file name = type key)         |

**Image tips.** Creatures are cropped to their visible pixels and scaled up to 2× to fit a
140×112 area on the board, so small pixel-art GIFs (around 40 to 70 px) look best. The board keeps
at most 8 frames per creature (longer GIFs are sampled) and 255 colors. Transparency is supported.

With no shiny file, the colors are shifted automatically. With no orb, one is drawn by code.

## Set up each creature in pack.json

```json
{
  "id": 12,
  "name": "EXAMPLE",
  "file": "creatures/example.gif",
  "shiny": "shiny/example.gif",
  "types": ["water"],
  "rarity": "rare",
  "activity": "nocturnal",
  "legend": { "period": "night", "weather": "storm" }
}
```

| Key | Meaning | Values |
|---|---|---|
| `name` | display name | free text |
| `file` / `shiny` | GIF paths | relative to `pack/` |
| `types` | one or more type keys | see below |
| `rarity` | how often it appears | `common` · `uncommon` · `rare` · `epic` · `legendary` |
| `activity` | when it shows up | `always` · `diurnal` (day) · `nocturnal` (night) · `twilight` (dawn and dusk) |
| `legend` | legendaries only: appears only in this combination | `period`: `dawn` `day` `dusk` `night`; `weather`: `sun` `clouds` `rain` `storm` `snow` `fog` |
| `biome` | optional: always show this creature in one landscape | a biome key (list below) |

Built-in types: `leaf`, `water`, `fire`, `ice`, `thunder`, `shadow`, `ghost`, `light`, `wind`,
`rock`, `normal`. To add a new type, declare it under `"types"`:

```json
"types": {
  "steel": { "name": "Steel", "color": "#a8b0c0", "icon": "types/steel.png",
             "biome": "mountain", "weather": { "fog": 1.5 }, "period": { "night": 1.2 } }
}
```

`biome` is the landscape where the type appears most. `weather` and `period` are multipliers on how
often it appears in that weather or at that time of day.

Biomes: `meadow`, `forest`, `lake`, `beach`, `desert`, `volcano`, `mountain`, `snow`, `swamp`,
`ruins`, `cave`, `sky`, `plateau`.

Orb sprite sheet: `"orb": { "file": "orb/orb.png", "width": 32, "height": 32, "frames": 8 }`.

## Names (translating, renaming)

Put a **`names.csv`** file in this folder, one line per creature:

    file;name
    bulu;My name
    kotix;Another name

- First column: the file name without its extension. The base name is enough: variants follow
  (`bulu-night.gif` becomes "MY NAME NIGHT"). Separator: `;`, `,` or tab. The header line is ignored.
- Then run `node tools/pack.mjs`: the names go into `pack.json`. Restart the relay so it picks
  them up.

Easier: a **`names.xlsx`** spreadsheet. `python3 tools/names_xlsx.py create` creates it with one
base name per row: fill in column B in Excel or Numbers. It takes priority over `names.csv`. If you
add GIFs later, run `create` again: it adds the new rows and keeps what you typed.
