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
| `gari.big` from your own game | converting | `xbox\gari.big` in this folder |
| Snowknife (Windows build) | only to convert a `.snowknife.zip` | `snowknife\` in this folder |
| SSX Tricky PS2 (USA) ISO | only to convert a `.snowknife.zip` | `ps2\` in this folder |

`gari.big` is Garibaldi's course file. Copy it from your OpenTricky install: `game\data\models\gari.big`. The converter only reads one value from it. If this folder sits inside an OpenTricky install (`<install>\tools\custommaps`), it finds `gari.big` there on its own.

numpy, a Python library the converter uses, is installed automatically the first time if it is missing.

None of these files are in the repository, and the converter never modifies them.

## Converting a map

Slopesmith can give you a map in two forms. Either works.

### A: the map's `.snowknife.zip` (Slopesmith's export)

1. Put Snowknife in `snowknife\` and your SSX Tricky PS2 (USA) ISO in `ps2\` (once).
2. Drag the `.snowknife.zip` onto **`convert-map.cmd`**.
3. Wait about a minute and a half: Snowknife builds the course first, then it is converted for OpenTricky.

### B: the map's "Snowknife - Mod Manager" export (`.snowknife`)

The course in this file has already been built, so neither Snowknife nor the PS2 ISO is needed.

1. In Slopesmith, choose **Export** and then **Snowknife - Mod Manager**.
2. Drag the `.snowknife` file onto **`convert-map.cmd`**. If you also have the map's `.snowknife.zip`, select both files and drag them on together, in any order. The `.snowknife.zip` adds the map's real title, author, description and title image; without it, these come from the `.snowknife` file, which has fewer details.
3. Wait about 45 seconds.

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

If something goes wrong, `convert-map.cmd` says what is missing. Snowknife's own messages are in `work\repack.log`.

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
- The converter is `converter/make_package.py`, which calls `converter/build_course.py` to turn the PS2 course into an Xbox `custom.big` with the stem `custom`. `lib/` holds the format code it uses.
- You can also run the converter by hand:

  ```
  python converter/make_package.py --auto <out maps folder> --xsf-donor <gari.big or gari.xsf> <.snowknife and/or .snowknife.zip>
  ```

- The plan is to read the `.snowknife.zip` directly from the player's Xbox game files, so that neither Snowknife nor the PS2 ISO is needed.
