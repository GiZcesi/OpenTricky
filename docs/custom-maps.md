# Custom maps

OpenTricky can race maps made in [Slopesmith](https://github.com/swax/OpenSlope), the SSX Tricky map editor. A map is converted once into a **map package** and put in `mods\maps`; no game rebuild is needed.

Maps are converted with the **map converter** from [OpenTricky Tools](https://github.com/SlawSimulation/OpenTricky-Tools/tree/Custom-Maps-Converter), which has the step-by-step guide.

## In the game

- On **Select Venue**, a fourth prompt reads **custom maps** with the **R3** button (right stick pressed).
- **R3** opens the list of your maps. **Up / down** moves, **select** picks one, **previous** or **R3** closes the list.
- The picked map takes the place of the venue you are on: its title, description, author and preview picture are shown, and **select** races it in that venue's slot, with the venue's sky, sounds and music. Moving to another venue puts everything back.
- Custom maps can be raced in **Single Event** (race, showoff, time challenge) and **Practice**, not in **World Circuit** or the trick tutorial.

## Map packages

One folder per map in `mods\maps`, next to `SSX Tricky.exe`:

```
SSX Tricky.exe
mods\
    maps\
        SLAW-TRACKED\
            custom.big          the course (the game's own course format)
            Slopesmith.json     title, author, description, version
            preview.png         the picture on the venue's screen (optional)
```

### Slopesmith.json

| Field | Shown as |
|---|---|
| `title` | the map's name in the list and on the venue |
| `description` | the text under the venue |
| `author` | "Author: ..." after the description |
| `version` | "Version ..." after the author |
| `titleImage`, or the first of `screenshots`, or `preview` | the picture on the venue's screen |

A map without a picture shows a "CUSTOM MAP / no preview" card instead.

## Records

Best times and scores on custom maps are kept in `custom_map_records.json`, in the same folder as your saves (`UDATA\<title id>\`), one entry per map (its folder name) with the course's three leaderboards. While a custom map is raced, the results screen shows that map's own records; the venue's real records are put back before the game saves, so a normal save never holds custom map times.

## For developers

The game side is `port/src/custommaps.c` (the list, prompts, the venue's text, the archive redirect, records), `xboxrecomp/src/nv2a/nv2a_cmtex.c` (the preview on the venue's screen) and `xboxrecomp/src/nv2a/nv2a_btnicons.c` (the list's art). The comments in those files explain each hook.
