# Custom textures

OpenTricky can replace the game's textures with your own: rider outfits (**skins**), **boards**, and **UI** pictures (menus, HUD, loading screens). Nothing on the disc is changed: the textures are swapped as they are sent to the GPU.

Texture packages are made with the **texture tool** from [OpenTricky Tools](https://github.com/SlawSimulation/OpenTricky-Tools/tree/Custom-Texture-Tool): it opens the textures of your own disc, exports them to edit, imports your pictures and saves the package.

## In the game

- **Skins** (`mods\skins`): on the **outfit** screen, a prompt reads **outfit mods** with the **R3** button (right stick pressed) when there is a skin for that rider. **R3** on an outfit opens the list: **Original** and every skin made for that outfit. Moving through the list shows each one on the rider straight away; **select** keeps it, **previous** or **R3** puts back what was there before.
- **Boards** (`mods\boards`): the same on the **board** screen, with **board mods**.
- Once chosen, the package's name for that outfit or board is shown at the top of the screen in place of the game's own (for example "Bamboo Peace").
- **Packs** (`mods\packs`, or any of the folders): each outfit and board in a pack is offered on its own screen, under its own name.
- **UI** (`mods\ui`): used whenever the package is installed; take its folder out to stop using it.
- Choices are kept in `custom_texture_choices.json`, in the same folder as your saves.
- HD pictures stay HD: a 1024x1024 suit is shown at 1024x1024.

## Texture packages

One folder per package, in `mods\skins`, `mods\boards`, `mods\ui` or `mods\packs` next to `SSX Tricky.exe`:

```
mods\boards\ALL Element boards for Brodi\
    texture.json        what the package is and what it replaces
    brodi1_bord.xsh     the game's texture bank with the new pictures
    brodi2_bord.xsh     (one per game file the package changes)
    preview.png         a small picture of the package (not used by the game)
```

The `.xsh` files are the game's own texture banks (SHPX), with the new pictures in DXT1, DXT3, DXT5 or 32-bit. Only the pictures listed in `texture.json` are used.

### texture.json (packageFormat 2)

```json
{
  "title": "ALL Element boards for Brodi",
  "author": "SlawSimulation",
  "description": "Element boards for every one of Brodi's boards",
  "version": "1.0",
  "type": "board",
  "items": [
    {
      "type": "board", "rider": "brodi", "board": 1,
      "name": "Element Alpine",
      "gameName": "Now and Zen",
      "boardType": "Alpine",
      "files": [
        {
          "target": "data/char/brodi1_bord.xsh",
          "file": "brodi1_bord.xsh",
          "textures": [
            { "index": 0, "name": "bord", "width": 256, "height": 256,
              "gameWidth": 256, "gameHeight": 256, "keys": ["2a8053746b4c95b0"] }
          ]
        }
      ]
    }
  ],
  "packageFormat": 2
}
```

| Field | Meaning |
|---|---|
| `title`, `author`, `description`, `version` | shown in the R3 list |
| `type` | `skin`, `board` or `ui`, or `pack` when the items mix them |
| `items` | one per outfit, board, or the UI pictures |
| item `type`, `rider` | `skin` / `board` / `ui`; the rider's name as the game files spell it (`brodi`, `kaori`, `mmm`, ...) |
| item `outfit` / `board` | the outfit (1-7) or board (1-12) it is for; a skin item with `outfit` 0 holds the rider's head or helmet |
| item `name` | the name the game shows for it once chosen (empty: the package's title) |
| item `gameName`, `boardType` | the game's own name and board type (for people reading the file) |
| `target` | the game file the bank stands for |
| `file` | the bank in the package's folder |
| `textures` | the pictures it replaces: their `index` in the bank, their size, the size of the game's picture and its `keys` |

**Keys**: each game picture is found by the FNV-1a 64 hash of its level-0 bytes (as stored for DXT pictures; both linear and swizzled for 32-bit ones, hence up to two keys). This is the same key the HD texture packs use (`nv2a_hdtex.c`).

Packages of the first format (one outfit or board, with `rider`, `outfit` and `files` at the top level) are still read.

## For developers

The game side is `port/src/customtextures.c` (packages, choices, the R3 lists on the outfit and board screens, the names) with `xboxrecomp/src/nv2a/nv2a_modtex.c` (the swap at upload; the texture cache is dropped once after a choice changes). The R3 list is shared with custom maps through `port/src/r3menu.h`. With no package installed, nothing is hooked and nothing is looked up.
