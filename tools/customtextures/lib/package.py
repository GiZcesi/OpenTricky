"""Texture packages: what OpenTricky reads from mods\\skins, mods\\boards and mods\\ui.

    mods\\skins\\<package>\\
        texture.json        what the package is and which pictures it replaces
        brodi1_suit.xsh     the game's bank with the new pictures (the whole bank;
        brodi1_boot.xsh     only the pictures listed in texture.json are used)
        preview.png         a small picture of the package (optional)

texture.json:
    {
      "title": "Gold Brodi", "author": "...", "description": "...", "version": "1.0",
      "type": "skin",                  skin | board | ui
      "rider": "brodi", "outfit": 1,   skins and boards: whose, and which outfit or
                                       board (0: every outfit, for heads and helmets)
      "files": [
        { "target": "data/char/brodi1_suit.xsh",   the bank of the game it stands for
          "file": "brodi1_suit.xsh",               the bank in this folder
          "textures": [
            { "index": 0, "name": "suit",
              "width": 512, "height": 512,         the new picture's size
              "gameWidth": 512, "gameHeight": 512, the game's picture it replaces: its size
              "keys": ["508db9d4b7431264"] }       and its key, FNV-1a 64 of its level-0
          ] }                                      bytes (two for 32-bit pictures)
      ]
    }

In the game a skin or board package is chosen with R3 on the outfit or board
screen; a UI package is used whenever it is installed.
"""
import io
import json
import os
import re

import numpy as np

from catalog import KIND_FOLDERS, rider_name
from shpx import Bank

PACKAGE_JSON = "texture.json"
PACKAGE_FORMAT = 1


class PackageError(Exception):
    pass


def safe_folder_name(title):
    s = re.sub(r"[^A-Za-z0-9 _.()+-]", "", title or "").strip().strip(".")
    s = re.sub(r"\s+", " ", s)
    return s[:60] or "texture mod"


def describe_group(catalog, edits):
    """(kind, rider, outfit) of a set of edits {target: {index: rgba}}, or
    raises PackageError when they cannot go in one package."""
    refs = [catalog.ref(t) for t in edits]
    kinds = {r.kind for r in refs}
    if len(kinds) != 1:
        raise PackageError("A package holds one kind of texture: skins, boards or UI. "
                           "These changes mix %s." % ", ".join(sorted(kinds)))
    kind = kinds.pop()
    if kind == "ui":
        return kind, None, 0
    riders = {r.rider for r in refs}
    if len(riders) != 1:
        raise PackageError("A %s package is for one rider. These changes are for %s."
                           % (kind, ", ".join(rider_name(x) for x in sorted(riders))))
    outfits = {r.outfit for r in refs if r.outfit}
    if len(outfits) > 1:
        what = "outfit" if kind == "skin" else "board"
        raise PackageError("A %s package is for one %s. These changes are for %ss %s."
                           % (kind, what, what, ", ".join(str(o) for o in sorted(outfits))))
    return kind, riders.pop(), (outfits.pop() if outfits else 0)


def build_package(catalog, edits, meta, lossless=False):
    """{file name: bytes} of a package for `edits` ({target: {index: rgba}}).
    meta: title, author, description, version."""
    kind, rider, outfit = describe_group(catalog, edits)
    files = {}
    entries = []
    used = set()
    for target in sorted(edits):
        changes = edits[target]
        if not changes:
            continue
        bank = catalog.bank(target)
        new = Bank(bank.group, list(bank.textures))
        listed = []
        for index in sorted(changes):
            old = bank.textures[index]
            new.textures[index] = old.replaced(changes[index], 0x7D if lossless else None)
            listed.append({"index": index, "name": old.tag,
                           "width": int(changes[index].shape[1]), "height": int(changes[index].shape[0]),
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
    if not entries:
        raise PackageError("Nothing has been changed yet: import a picture first.")
    info = {
        "title": meta.get("title", "").strip(),
        "author": meta.get("author", "").strip(),
        "description": meta.get("description", "").strip(),
        "version": meta.get("version", "").strip(),
        "type": kind,
    }
    if kind != "ui":
        info["rider"] = rider
        info["outfit"] = outfit
    info["files"] = entries
    info["packageFormat"] = PACKAGE_FORMAT
    files[PACKAGE_JSON] = (json.dumps(info, indent=2) + "\n").encode("utf-8")
    first_target = sorted(edits)[0]
    first = edits[first_target][sorted(edits[first_target])[0]]
    files["preview.png"] = preview_png(first)
    return kind, files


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
    """mods\\<skins|boards|ui> of the OpenTricky install above start_dir, if any."""
    d = os.path.abspath(start_dir)
    for _ in range(4):
        for exe in ("SSX Tricky.exe", "OpenTricky.exe"):
            if os.path.isfile(os.path.join(d, exe)):
                return os.path.join(d, "mods", KIND_FOLDERS[kind])
        d = os.path.dirname(d)
    return None


def read_package(folder, catalog):
    """(meta, edits) of a package folder, to edit it again."""
    path = os.path.join(folder, PACKAGE_JSON)
    try:
        with open(path, "r", encoding="utf-8") as h:
            info = json.load(h)
    except (OSError, ValueError) as e:
        raise PackageError("%s could not be read: %s" % (path, e))
    meta = {k: str(info.get(k, "")) for k in ("title", "author", "description", "version")}
    edits = {}
    for f in info.get("files", []):
        target = f.get("target", "")
        if not catalog.ref(target):
            raise PackageError("%s names %s, which is not a texture bank of this game." % (PACKAGE_JSON, target))
        with open(os.path.join(folder, f.get("file", "")), "rb") as h:
            bank = Bank.parse(h.read())
        for t in f.get("textures", []):
            i = int(t["index"])
            edits.setdefault(catalog.ref(target).target, {})[i] = bank.textures[i].rgba()
    return meta, edits
