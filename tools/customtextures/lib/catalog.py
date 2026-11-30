"""What the game's textures are: every SHPX bank on the disc, sorted into
skins (the riders' suits, boots, heads and helmets), boards and UI (the menus,
HUD and loading pictures).

A bank is named by its target: the path the game knows it by.
  data/char/brodi1_suit.xsh                a member of data/char/texxbx.big
  data/textures/fe_1.xsh                   a file of the disc
  data/textures/xboxload.big:ldtrackgari.xsh   a member of a .big of data/textures
"""
import re

from archives import big_members
from shpx import Bank

CHAR_ARCHIVE = "data/char/texxbx.big"

RIDERS = {
    "brodi": "Brodi", "eddie": "Eddie", "elise": "Elise", "jp": "JP", "kaori": "Kaori",
    "luther": "Luther", "mac": "Mac", "marisol": "Marisol", "moby": "Moby", "psymon": "Psymon",
    "seeiah": "Seeiah", "zoe": "Zoe", "mmm": "Mix Master Mike", "mallora": "Mallora",
    "anette": "Anette",
}
PART_NAMES = {"suit": "Suit", "boot": "Boots", "head": "Head", "helm": "Helmet", "bord": "Board"}
# The pictures inside a rider's bank, by their 4-letter tag.
TAG_NAMES = {
    "suit": "suit", "st_b": "suit normal map", "st_g": "suit gloss",
    "boot": "boots", "bt_b": "boots normal map", "bt_g": "boots gloss",
    "bord": "board", "bd_g": "board gloss",
    "head": "head", "hd_b": "head normal map", "hd_g": "head gloss",
    "helm": "helmet", "hm_b": "helmet normal map", "hm_g": "helmet gloss",
}

KIND_FOLDERS = {"skin": "skins", "board": "boards", "ui": "ui"}

_CHAR = re.compile(r"^data/char/([a-z]+?)(\d*)_(suit|boot|head|helm|bord)\.xsh$", re.I)


class BankRef:
    def __init__(self, target, kind, rider=None, outfit=0, part=None):
        self.target = target          # see the module's notes
        self.kind = kind              # "skin", "board" or "ui"
        self.rider = rider            # skins and boards: "brodi", ...
        self.outfit = outfit          # suit/boot: outfit 1..6; board: 1..12; 0: every outfit
        self.part = part              # "suit", "boot", "head", "helm", "bord"

    @property
    def file_name(self):
        return self.target.split(":")[-1].split("/")[-1]

    @property
    def label(self):
        if self.kind == "ui":
            return self.target.split("/", 2)[-1]
        name = PART_NAMES.get(self.part, self.part)
        if self.kind == "board":
            return "Board %d" % self.outfit if self.outfit else "Board"
        return name

    @property
    def group_label(self):
        if self.kind == "skin":
            return "Outfit %d" % self.outfit if self.outfit else "Every outfit"
        return ""


def classify(target):
    m = _CHAR.match(target)
    if m:
        rider, num, part = m.group(1).lower(), m.group(2), m.group(3).lower()
        kind = "board" if part == "bord" else "skin"
        return BankRef(target, kind, rider, int(num) if num else 0, part)
    return BankRef(target, "ui")


class Catalog:
    """Every texture bank of the disc, loaded on first use."""

    def __init__(self, disc):
        self.disc = disc
        self.refs = []
        self._loaded = {}            # target -> Bank
        self._raw = {}               # target -> bytes
        self._archives = {}
        if disc.exists(CHAR_ARCHIVE):
            for name, _ in self._archive(CHAR_ARCHIVE):
                if name.lower().endswith(".xsh"):
                    self.refs.append(classify(name.replace("\\", "/")))
        for path in disc.names():
            low = path.lower()
            if not low.startswith("data/textures/"):
                continue
            if low.endswith(".xsh"):
                self.refs.append(BankRef(path, "ui"))
            elif low.endswith(".big"):
                for name, data in self._archive(path):
                    if name.lower().endswith(".xsh") and data[:4] == b"SHPX":
                        self.refs.append(BankRef(path + ":" + name, "ui"))
        self.by_target = {r.target.lower(): r for r in self.refs}

    def _archive(self, path):
        if path not in self._archives:
            members = big_members(self.disc.read(path))
            self._archives[path] = members
            if path == CHAR_ARCHIVE:
                for name, data in members:
                    self._raw[name.replace("\\", "/").lower()] = data
            else:
                for name, data in members:
                    self._raw[(path + ":" + name).lower()] = data
        return self._archives[path]

    def ref(self, target):
        return self.by_target.get(target.replace("\\", "/").lower())

    def raw(self, target):
        key = target.replace("\\", "/").lower()
        if key not in self._raw:
            if ":" in target:
                self._archive(target.split(":", 1)[0])
            else:
                self._raw[key] = self.disc.read(target)
        return self._raw[key]

    def bank(self, target):
        key = target.replace("\\", "/").lower()
        if key not in self._loaded:
            self._loaded[key] = Bank.parse(self.raw(target))
        return self._loaded[key]

    def kind_refs(self, kind):
        return [r for r in self.refs if r.kind == kind]

    def shared_with(self, target, index):
        """Other textures of the same kind that are the very same picture
        (the game would show a replacement on them too)."""
        t = self.bank(target).textures[index]
        keys = set(t.level0_keys())
        me = self.ref(target)
        out = []
        for r in self.refs:
            if r.kind != me.kind or r.target == me.target:
                continue
            try:
                b = self.bank(r.target)
            except ValueError:
                continue
            for i, u in enumerate(b.textures):
                if u.w == t.w and u.h == t.h and u.fmt == t.fmt and keys & set(u.level0_keys()):
                    out.append((r, i))
        return out


def rider_name(rider):
    return RIDERS.get(rider, rider.capitalize() if rider else "")


def tag_name(tag):
    return TAG_NAMES.get(tag, tag)
