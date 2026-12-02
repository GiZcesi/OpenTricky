"""Texture packages: what OpenTricky reads from mods\\skins, mods\\boards,
mods\\ui and mods\\packs.

A package is one folder with one texture.json. It can hold one outfit or
board, or many (a pack: all of Brodi's boards, or outfits, boards and UI
together); every texture file of the game it changes is its own .xsh in the
folder:

    mods\\boards\\ALL Element boards for Brodi\\
        texture.json        what the package is and what it replaces
        brodi1_bord.xsh     the game's bank with the new pictures (the whole bank;
        brodi2_bord.xsh     only the pictures listed in texture.json are used)
        ...
        preview.png         a small picture of the package

texture.json (packageFormat 2):
    {
      "title": "ALL Element boards for Brodi", "author": "...", "description": "...",
      "version": "1.0",
      "type": "board",                 skin | board | ui, or pack when it mixes them
      "items": [                       one per outfit, board, or the UI
        { "type": "board", "rider": "brodi", "board": 1,
          "name": "Element Alpine",    the name the game shows for it ("" = the title)
          "gameName": "Now and Zen",   the game's own (for people reading the file)
          "boardType": "Alpine",       boards: BX, Freestyle or Alpine (the same)
          "files": [
            { "target": "data/char/brodi1_bord.xsh",   the bank of the game it stands for
              "file": "brodi1_bord.xsh",               the bank in this folder
              "textures": [
                { "index": 0, "name": "bord",
                  "width": 256, "height": 256,          the new picture's size
                  "gameWidth": 256, "gameHeight": 256,  the game's picture it replaces:
                  "keys": ["2a8053746b4c95b0"] }        its size and its key (FNV-1a 64
              ] } ] },                                 of its level-0 bytes; two for
        { "type": "skin", "rider": "brodi", "outfit": 1, ... },   32-bit pictures)
        { "type": "ui", "files": [ ... ] }
      ],
      "packageFormat": 2
    }

A skin item with "outfit": 0 holds the rider's head or helmet (the same on
every outfit). Packages of format 1 (one outfit or board, its "rider",
"outfit" and "files" at the top) are still read.

In the game a package is offered with R3 on each outfit or board it has an
item for; its UI items are used whenever it is installed.
"""
import io
import json
import os
import re

import numpy as np

from catalog import KIND_FOLDERS, rider_name, item_label
from shpx import Bank

PACKAGE_JSON = "texture.json"
PACKAGE_FORMAT = 2
KIND_ORDER = {"skin": 0, "board": 1, "ui": 2}


class PackageError(Exception):
    pass


def safe_folder_name(title):
    s = re.sub(r"[^A-Za-z0-9 _.()+-]", "", title or "").strip().strip(".")
    s = re.sub(r"\s+", " ", s)
    return s[:60] or "texture mod"


def item_sort_key(item):
    return (KIND_ORDER[item[0]], item[1] or "", item[2])


def group_items(catalog, edits):
    """{item: [target, ...]} of a set of edits {target: {index: rgba}}."""
    items = {}
    for target in sorted(edits):
        if edits[target]:
            items.setdefault(catalog.ref(target).item, []).append(target)
    return items


def package_kind(items):
    kinds = {i[0] for i in items}
    return kinds.pop() if len(kinds) == 1 else "pack"


def summary(catalog, edits):
    """One line saying what a package of these edits holds."""
    items = group_items(catalog, edits)
    if not items:
        return "Nothing changed yet."
    if len(items) == 1:
        item = next(iter(items))
        if item[0] == "ui":
            return "UI pictures. In the game they are used whenever the package is installed."
        name, _ = catalog.item_game_name(item)
        return "%s. In the game: R3 on that %s." % (item_label(item, name), "outfit" if item[0] == "skin" else "board")
    parts = []
    for kind in ("skin", "board"):
        mine = [i for i in items if i[0] == kind]
        if mine:
            riders = sorted({i[1] for i in mine})
            who = rider_name(riders[0]) if len(riders) == 1 else "%d riders" % len(riders)
            parts.append("%d %s%s for %s" % (len(mine), "outfit" if kind == "skin" else "board",
                                             "" if len(mine) == 1 else "s", who))
    if ("ui", "", 0) in items:
        parts.append("UI pictures")
    return "A pack: %s. In the game each outfit and board is offered with R3 on its own screen." % ", ".join(parts)


def build_package(catalog, edits, meta, names=None, lossless=False):
    """(kind, {file name: bytes}) of a package for `edits` ({target: {index: rgba}}).
    meta: title, author, description, version. names: {item: name shown in the game}."""
    names = names or {}
    items = group_items(catalog, edits)
    if not items:
        raise PackageError("Nothing has been changed yet: import a picture first.")
    files = {}
    used = set()
    out_items = []
    for item in sorted(items, key=item_sort_key):
        kind, rider, num = item
        entries = []
        for target in items[item]:
            bank = catalog.bank(target)
            new = Bank(bank.group, list(bank.textures))
            listed = []
            for index in sorted(edits[target]):
                old = bank.textures[index]
                pic = edits[target][index]
                new.textures[index] = old.replaced(pic, 0x7D if lossless else None)
                listed.append({"index": index, "name": old.tag,
                               "width": int(pic.shape[1]), "height": int(pic.shape[0]),
                               "gameWidth": old.w, "gameHeight": old.h,
                               "keys": ["%016x" % k for k in old.level0_keys()]})
            name = catalog.ref(target).file_name
            base, ext = os.path.splitext(name)
            k = 2
            while name.lower() in used:
                name = "%s_%d%s" % (base, k, ext)
                k += 1
            used.add(name.lower())
            files[name] = new.write()
            entries.append({"target": catalog.ref(target).target, "file": name, "textures": listed})
        entry = {"type": kind}
        if kind != "ui":
            game_name, board_type = catalog.item_game_name(item)
            entry["rider"] = rider
            entry["outfit" if kind == "skin" else "board"] = num
            entry["name"] = (names.get(item) or "").strip()
            entry["gameName"] = game_name
            if kind == "board":
                entry["boardType"] = board_type
        entry["files"] = entries
        out_items.append(entry)
    info = {
        "title": meta.get("title", "").strip(),
        "author": meta.get("author", "").strip(),
        "description": meta.get("description", "").strip(),
        "version": meta.get("version", "").strip(),
        "type": package_kind(items),
        "items": out_items,
        "packageFormat": PACKAGE_FORMAT,
    }
    files[PACKAGE_JSON] = (json.dumps(info, indent=2) + "\n").encode("utf-8")
    first_target = sorted(edits)[0]
    files["preview.png"] = preview_png(edits[first_target][sorted(edits[first_target])[0]])
    return info["type"], files


def preview_png(rgba, side=256):
    from PIL import Image
    im = Image.fromarray(np.ascontiguousarray(rgba), "RGBA")
    im.thumbnail((side, side), Image.LANCZOS)
    out = io.BytesIO()
    im.save(out, "PNG")
    return out.getvalue()


def write_package(folder, files):
    os.makedirs(folder, exist_ok=True)
    for name, data in files.items():
        with open(os.path.join(folder, name), "wb") as h:
            h.write(data)


def default_mods_folder(kind, start_dir):
    """mods\\<skins|boards|ui|packs> of the OpenTricky install above start_dir, if any."""
    d = os.path.abspath(start_dir)
    for _ in range(4):
        for exe in ("SSX Tricky.exe", "OpenTricky.exe"):
            if os.path.isfile(os.path.join(d, exe)):
                return os.path.join(d, "mods", KIND_FOLDERS[kind])
        d = os.path.dirname(d)
    return None


def read_package(folder, catalog):
    """(meta, edits, names) of a package folder, to edit it again."""
    path = os.path.join(folder, PACKAGE_JSON)
    try:
        with open(path, "r", encoding="utf-8") as h:
            info = json.load(h)
    except (OSError, ValueError) as e:
        raise PackageError("%s could not be read: %s" % (path, e))
    meta = {k: str(info.get(k, "")) for k in ("title", "author", "description", "version")}
    items = info.get("items")
    if items is None:                       # format 1: one item, its files at the top
        items = [{"files": info.get("files", [])}]
    edits, names = {}, {}
    for it in items:
        for f in it.get("files", []):
            target = f.get("target", "")
            ref = catalog.ref(target)
            if not ref:
                raise PackageError("%s names %s, which is not a texture bank of this game." % (PACKAGE_JSON, target))
            with open(os.path.join(folder, f.get("file", "")), "rb") as h:
                bank = Bank.parse(h.read())
            for t in f.get("textures", []):
                i = int(t["index"])
                edits.setdefault(ref.target, {})[i] = bank.textures[i].rgba()
            if it.get("name"):
                names[ref.item] = str(it["name"])
    return meta, edits, names
