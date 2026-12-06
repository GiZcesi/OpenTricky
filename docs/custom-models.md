# Custom models

Texture packages (see [custom-textures.md](custom-textures.md)) can also change a rider's or a board's **3D model**, chosen in the same **R3** lists on the outfit and board screens. "Original" puts the game's own model back. Nothing on the disc is changed.

OpenTricky comes with no model packages: they are installed separately into `mods\skins` or `mods\boards`, like any texture package.

## In texture.json

A skin item can name a `model` as well as (or instead of) pictures:

- **One of the game's own characters**: `"model": "mmm"` (or `{ "character": "mmm" }`) puts that character's model on the rider, for example Mix Master Mike's, with his own suit and head pictures. An item with `"rider": "any"` and `"outfit": 0` is offered on every outfit of every rider.
- **Model files of the package**: `"model": { "body": "x.mxf", "head": "y.mxf" }` on a skin item, `"model": { "board": "z.mxf" }` on a board item. They are in the game's own `.mxf` format (RefPack-compressed or not), in the package's folder.

```json
{
  "type": "skin", "rider": "any", "outfit": 0,
  "name": "Mix Master Mike",
  "model": { "character": "mmm" },
  "files": []
}
```

## How it works

A package's model files are added to `data\char\mdlxbx.big` / `brdxbx.big` as the game opens them, and loaded in place of the rider's own model for the outfit or board they are chosen on. A change chosen on the outfit or board screen is loaded when the game next loads that rider (in the menus, at character select and in races).

## For developers

The game side is in `port/src/customtextures.c` (the model items, the archive additions, the reloads in the menus and races) with its hooks listed in `port/src/customtextures.h`. With no package installed, nothing is hooked and nothing is looked up.
