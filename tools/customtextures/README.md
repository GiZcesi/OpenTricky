# Texture mods for OpenTricky

This folder holds the **texture tool**: it opens the textures of your own SSX Tricky disc, lets you export them to edit, imports your edited pictures and saves them as a **texture package** that OpenTricky reads from `mods\skins`, `mods\boards`, `mods\ui` or `mods\packs`. A package can be one outfit or board, or a **pack** of many (all of a rider's boards, or outfits, boards and UI together) in one folder with one `texture.json`. Nothing on the disc is changed.

Rest the mouse on any button of the tool to see what it does.

## What you get in the game

- **Skins** (`mods\skins`): on the **outfit** screen, a prompt reads **outfit mods** with the **R3** button (right stick pressed) when there is a skin for that rider. **R3** on an outfit opens the list: **Original** and every skin made for that outfit. Moving through the list shows each skin on the rider straight away. **select** keeps it, **previous** or **R3** puts back what was there before.
- **Boards** (`mods\boards`): the same on the **board** screen, with **board mods**.
- Once chosen, the name at the top of the screen (where the game shows "Bamboo Peace" or "Now and Zen") is the package's name for that outfit or board.
- **Packs** (`mods\packs`, or any of the folders): each outfit and board in a pack is offered on its own screen, under the name you gave it.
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
2. On the left, open **Skins**, **Boards** or **UI** and pick a texture. The menus' 3D scene (the platforms, speakers and the riders' banners) is under **UI > ssxfe.big > ssxfe.xsh**; its pictures have no names of their own, so they are numbered. For a skin: rider, outfit, then **Suit** or **Boots** (head and helmet are under **Every outfit**). Outfits and boards show the game's names and board types.
3. **Export PNG...** and edit the picture in any editor. Keep it the same size, or make it bigger at the same shape (512x512 can become 1024x1024 or 2048x2048) for an HD version. A picture of another shape is resized to the game's.
4. **Import...** your picture. It shows in place of the game's; tick **Show the game's own picture** to compare. Import as many pictures as you like, for as many outfits, boards and UI files as you like: they all go in one package.
5. **Name in the game**: with a texture of an outfit or board selected, type the name the game should show for it (for example "Element Alpine"). Left empty, the game shows the package's title.
6. **Save As...**: give a title, author, description and version, then pick where to save it. Pick OpenTricky's `mods\skins` (or `mods\boards`, `mods\ui`), next to `SSX Tricky.exe`: the game finds it the next time it starts.

**Open package...** opens a package you saved, to change it and save it again.

### Many at once

1. Select a group on the left (for example **Boards > Brodi**, or one outfit) and click **Export all here...**: every picture under it is saved as a PNG, named like `brodi3_bord_bord.png`.
2. Edit the ones you want. Keep the file names.
3. **Import folder...** and pick that folder: every picture you changed comes in at once; the ones you did not change are skipped.
4. Give each outfit or board its name, then **Save As...** once: one folder, one `texture.json`, one `.xsh` for each game file you changed.

**Export DDS...** gives the texture as the game stores it (DXT1/DXT3 kept as they are). Importing a DDS works too (DXT1/3/5 or 32-bit).

### Where to save

A package of only skins goes in `mods\skins`, only boards in `mods\boards`, only UI in `mods\ui`, and a pack that mixes them in `mods\packs` (the tool suggests the right one). The game reads all four, and each outfit or board in a package is offered on its own screen.

Head and helmet pictures are the rider's for every outfit, so they are offered on all of that rider's outfits.

Some pictures are the very same picture in several places (board 12, the UBERBOARD, is one picture for every rider; some normal and gloss maps are shared too). The tool says so when you import one: while the package is in use, those places change too.

## The package

```
mods\boards\ALL Element boards for Brodi\
    texture.json        title, author, description, version, and each board in it
    brodi1_bord.xsh     the game's own texture files with your pictures in them
    brodi2_bord.xsh
    ...
    preview.png         a small picture of it
```

`texture.json` lists each outfit, board or set of UI pictures (`items`): its type, rider, outfit or board number, the name to show, the game's own name and (boards) the board type, and its files: for each, the texture of the game it stands for (`data/char/brodi1_bord.xsh`), its `.xsh` in the folder and the pictures that replace the game's, with the key of each. The `.xsh` files keep the game's format (DXT1 / DXT3, or 32-bit with **Lossless**). The full format is described at the top of `lib/package.py`.

## Command line

```
python texturetool.py list skin                              every skin texture
python texturetool.py list data/char/brodi1_suit.xsh         the pictures in one
python texturetool.py export data/char/brodi1_suit.xsh#suit suit.png
python texturetool.py export data/char/brodi1_suit.xsh out\  every picture of it
python texturetool.py pack --out "C:\OpenTricky\mods\skins" --title "Gold Brodi" --author Me ^
       data/char/brodi1_suit.xsh#suit=gold_suit.png data/char/brodi1_boot.xsh#boot=gold_boots.png
python texturetool.py pack --out "C:\OpenTricky\mods\boards" --title "ALL Element boards for Brodi" ^
       --folder my_boards --name "data/char/brodi1_bord.xsh=Element Alpine"
```

Add `--disc <your disc image>` if the tool has not been opened with it before.

## For developers

- The game side is `port/src/customtextures.c` (packages, choices, the R3 lists on the outfit and board screens) with `xboxrecomp/src/nv2a/nv2a_modtex.c` (the swap). The R3 list itself is the custom maps' one (`port/src/custommaps.c`, shared through `port/src/r3menu.h`). The comments in those files explain each hook and address.
- Textures are replaced as they are sent to the GPU, matched by the FNV-1a 64 key of the game's level-0 bytes: the same key as the HD texture packs (`nv2a_hdtex.c`, `port/tools/hdtex_index.py`). After a choice changes, the texture cache is dropped once so the rider on screen picks it up.
- `lib/` holds the format code: `gamedisc.py` (Xbox disc images), `archives.py` (BIGF / c0fb archives, RefPack), `shpx.py` (SHPX banks: every bank of the disc reads and writes back byte for byte), `dds.py`, `catalog.py` (what each texture is), `package.py`.
