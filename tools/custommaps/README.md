# Custom maps for OpenTricky

This folder turns a map made in [Slopesmith](https://github.com/swax/OpenSlope) into a map you can race in OpenTricky. It is self-contained: everything you need to convert maps is described on this page.

## What you get in the game

- On **Select Venue**, a fourth prompt reads **custom maps** with the **R3** button (right stick pressed).
- **R3** opens the list of your custom maps. Use **up / down** to move, **select** to pick one, **previous** or **R3** to close the list.
- The picked map takes the place of the venue you are on: its title, description, author and preview picture are shown, and **select** races it in that venue's slot. Moving to another venue puts everything back.
- Custom maps can be raced in **Single Event** (race, showoff, time challenge) and **Practice**. They are not offered in **World Circuit** or the trick tutorial.
- Your best times and scores on custom maps are kept in their own file (see [Records](#records)). The records of the real venues are never changed.

## What you need

| You need | For | Where it goes |
|---|---|---|
| OpenTricky built from the `custom-map-support` branch | playing custom maps | as usual |
| [Python 3](https://www.python.org/downloads/) (tick **Add python.exe to PATH** when installing) | converting | installed on your PC |
| your own SSX Tricky (USA) Xbox disc image | converting | where OpenTricky already uses it |

The converter reads the course files (`data\models\gari.big`, and the course the map takes its sky from, for example `snow.big`) straight from your disc image. It uses the image OpenTricky is set up with (`settings.ini`), so there is nothing to copy. If it can't find one, copy `gari.big` and `snow.big` from the game's `data\models` folder into `xbox\` in this folder instead.

numpy and Pillow, the Python libraries the converter uses, are installed automatically the first time if they are missing.

Nothing else is needed. The disc image is only ever read, and none of the game's files are in the repository.

## Converting a map

1. In Slopesmith, export the map. You get its `.snowknife.zip`.
2. Drag the `.snowknife.zip` onto **`convert-map.cmd`**.
3. Wait about half a minute.

### Then

The converted map is in `output\mods\maps\<map name>\`:

```
output\mods\maps\SLAW-TRACKED\
    custom.big          the course
    Slopesmith.json     title, author, description, version
    preview.png         the picture shown on the venue's screen (if the map has one)
```

Copy that `<map name>` folder into `mods\maps` next to `SSX Tricky.exe`:

```
SSX Tricky.exe
mods\
    maps\
        SLAW-TRACKED\
        ANOTHER-MAP\
```

Start the game: the maps are in the R3 list on Select Venue. A new map never needs a game rebuild.

If something goes wrong, `convert-map.cmd` says what is missing.

## Map details (Slopesmith.json)

The list and the venue screen show these fields from the map's `Slopesmith.json`:

| Field | Shown as |
|---|---|
| `title` | the map's name in the list and on the venue |
| `description` | the text under the venue |
| `author` | "Author: ..." after the description |
| `version` | "Version ..." after the author |
| `titleImage`, or the first of `screenshots`, or `preview` | the picture on the venue's screen |

Map makers set these in Slopesmith under **Scene > Map Details**. A map without a picture shows a "CUSTOM MAP / no preview" card instead.

## Records

Best times and scores on custom maps are saved in `custom_map_records.json`, in the same folder as your saves (`UDATA\<title id>\` in your save folder). There is one entry per map (its folder name). Each entry holds the course's three leaderboards (race, showoff and the third), five places each, with the name, rider and value. The `block` line is the same data as the game keeps it, and it is what the game reads back.

While you race a custom map, the results screen shows that map's own records. Before the game saves, and when you return to Select Venue, the venue's real records are put back, so your normal save never contains custom map times.

## For developers

- The game side is `port/src/custommaps.c`, together with `xboxrecomp/src/nv2a/nv2a_cmtex.c` and the list pictures in `xboxrecomp/src/nv2a/nv2a_btnicons.c`. The comments in those files explain each hook.
- The converter is `converter/make_package.py`. It reads the map's export and builds the Xbox `custom.big` (stem `custom`) with `lib/nc_package.py`: the course file (`nc_course.py`, with `nc_patches`, `nc_models`, `nc_instances`, `nc_materials`, `nc_texslots`, `nc_splines`, `nc_hash`), the world grid (`nc_ltg.py`), the course logic (`nc_ssfgen.py`, `nc_effects.py`), the AI and Show Off paths (`nc_paths.py`), the sounds (`nc_adl.py`) and the texture banks (`nc_textures.py`). The map is placed on Garibaldi as Snowknife does it: Garibaldi's own objects stay in the files (hidden) so every index still holds, and the map's are added after them.
- You can also run the converter by hand:

  ```
  python converter/make_package.py --auto <out maps folder> --xbox <disc image, or folder with gari.big> <map>.snowknife.zip
  ```

- A Snowknife "Mod Manager" export (`.snowknife`) also still converts, through `converter/build_course.py`, if one is dropped instead.
- The course building is a port of [Snowknife](https://github.com/swax/OpenSlope) and [SSX-Library](https://github.com/swax/SSX-Library) (both GPL-3.0); the comments in `lib/nc_*.py` name the parts each one follows.
