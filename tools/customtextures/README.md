# Texture mods for OpenTricky

This folder holds the **texture tool**: it opens the textures of your own SSX Tricky disc, lets you export them to edit, imports your edited pictures and saves them as a **texture package** that OpenTricky reads from `mods\skins`, `mods\boards` or `mods\ui`. Nothing on the disc is changed.

## What you get in the game

- **Skins** (`mods\skins`): on the **outfit** screen, a prompt reads **outfit mods** with the **R3** button (right stick pressed) when there is a skin for that rider. **R3** on an outfit opens the list: **Original** and every skin made for that outfit. Moving through the list shows each skin on the rider straight away. **select** keeps it, **previous** or **R3** puts back what was there before.
- **Boards** (`mods\boards`): the same on the **board** screen, with **board mods**.
- **UI** (`mods\ui`): menus, HUD and loading pictures. A UI package is used whenever it is in `mods\ui`; take its folder out to stop using it.
- Your choices are kept in `custom_texture_choices.json`, in the same folder as your saves, and come back the next time you play.
- An HD picture stays HD: a 1024x1024 suit is shown at 1024x1024.

## What you need

| You need | For |
|---|---|
| OpenTricky built from the `custom-texture-support` branch | using the packages |
| [Python 3](https://www.python.org/downloads/) (tick **Add python.exe to PATH**; keep **tcl/tk** ticked) | the tool |
| Your SSX Tricky (USA) **Xbox** disc image (`.iso`), or a folder of its files | the tool reads the textures from it |

numpy and Pillow, the Python libraries the tool uses, are installed the first time if they are missing. If OpenTricky is already set up with your disc image, the tool finds it on its own (from `settings.ini`).

## Making a package

1. Double-click **`texture-tool.cmd`**. The first time, pick your disc image.
2. On the left, open **Skins**, **Boards** or **UI** and pick a texture. For a skin: rider, outfit, then **Suit** or **Boots** (head and helmet are under **Every outfit**).
3. **Export PNG...** and edit the picture in any editor. Keep it the same size, or make it bigger at the same shape (512x512 can become 1024x1024 or 2048x2048) for an HD version. A picture of another shape is resized to the game's.
4. **Import...** your picture. It shows in place of the game's; tick **Show the game's own picture** to compare. Import more pictures if you like: a skin can hold the suit, the boots and their normal and gloss maps together.
5. **Save As...**: give a title, author, description and version, then pick where to save it. Pick OpenTricky's `mods\skins` (or `mods\boards`, `mods\ui`), next to `SSX Tricky.exe`: the game finds it the next time it starts.

**Open package...** opens a package you saved, to change it and save it again.

**Export DDS...** gives the texture as the game stores it (DXT1/DXT3 kept as they are). Importing a DDS works too (DXT1/3/5 or 32-bit).

### One package, one outfit

A skin package is for one rider's outfit, a board package for one rider's board, and a UI package for any UI pictures. The tool tells you when the changes you made do not fit in one package.

Head and helmet pictures are the rider's for every outfit, so a package holding only those is offered on all of that rider's outfits.

Some pictures are the very same picture in several places (board 12, the UBERBOARD, is one picture for every rider; some normal and gloss maps are shared too). The tool says so when you import one: while the package is in use, those places change too.

## The package

```
mods\skins\Gold Brodi\
    texture.json        title, author, description, version, what it replaces
    brodi1_suit.xsh     the game's own texture file with your pictures in it
    brodi1_boot.xsh
    preview.png         a small picture of it
```

`texture.json` names, for each file, the texture of the game it stands for (`data/char/brodi1_suit.xsh`) and the pictures in it that replace the game's, with the key of each of the game's pictures. The `.xsh` files keep the game's format (DXT1 / DXT3, or 32-bit with **Lossless**).

## Command line

```
python texturetool.py list skin                              every skin texture
python texturetool.py list data/char/brodi1_suit.xsh         the pictures in one
python texturetool.py export data/char/brodi1_suit.xsh#suit suit.png
python texturetool.py export data/char/brodi1_suit.xsh out\  every picture of it
python texturetool.py pack --out "C:\OpenTricky\mods\skins" --title "Gold Brodi" --author Me ^
       data/char/brodi1_suit.xsh#suit=gold_suit.png data/char/brodi1_boot.xsh#boot=gold_boots.png
```

Add `--disc <your disc image>` if the tool has not been opened with it before.

## For developers

- The game side is `port/src/customtextures.c` (packages, choices, the R3 lists on the outfit and board screens) with `xboxrecomp/src/nv2a/nv2a_modtex.c` (the swap). The R3 list itself is the custom maps' one (`port/src/custommaps.c`, shared through `port/src/r3menu.h`). The comments in those files explain each hook and address.
- Textures are replaced as they are sent to the GPU, matched by the FNV-1a 64 key of the game's level-0 bytes: the same key as the HD texture packs (`nv2a_hdtex.c`, `port/tools/hdtex_index.py`). After a choice changes, the texture cache is dropped once so the rider on screen picks it up.
- `lib/` holds the format code: `gamedisc.py` (Xbox disc images), `archives.py` (BIGF / c0fb archives, RefPack), `shpx.py` (SHPX banks: every bank of the disc reads and writes back byte for byte), `dds.py`, `catalog.py` (what each texture is), `package.py`.
