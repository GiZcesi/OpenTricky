"""What the game's textures are: every SHPX bank on the disc, sorted into
skins (the riders' suits, boots, heads and helmets), boards and UI (the menus,
HUD and loading pictures).

A bank is named by its target: the path the game knows it by.
  data/char/brodi1_suit.xsh                a member of data/char/texxbx.big
  data/textures/fe_1.xsh                   a file of the disc
  data/textures/xboxload.big:ldtrackgari.xsh   a member of a .big of data/textures
  data/models/ssxfe.big:data/models/ssxfe.xsh  the menus' 3D scene (MENU_SCENE)
"""
import re
import struct

from archives import big_members
from shpx import Bank

CHAR_ARCHIVE = "data/char/texxbx.big"
# The menus' 3D scene (the platforms, speakers and the riders' banners): its
# textures are matched in the game by their pictures, like any UI picture.
MENU_SCENE = ("data/models/ssxfe.big",)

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

KIND_FOLDERS = {"skin": "skins", "board": "boards", "ui": "ui", "pack": "packs"}
KIND_NAMES = {"skin": "skin", "board": "board", "ui": "UI"}

# The game's own names, read from default.xbe (SSX Tricky USA, Xbox):
#   0x1B8998  the riders, 12 pointers: eddie, kaori, ..., marisol (the game's rider numbers)
#   0x1B61D0  outfit names, 8 bytes per outfit (name pointer, price), 7 per rider
#   0x1B5690  boards, 20 bytes per board (name pointer, number, type, ...), 12 per rider
# The board type is the language file's string 0x13 (BX), 0x14 (Freestyle) or 0x12 (Alpine)
# for type 0, 1, 2 (the board screen, 0x88DC0).
XBE_RIDERS, XBE_OUTFITS, XBE_BOARDS = 0x1B8998, 0x1B61D0, 0x1B5690
BOARD_TYPES = {0: "BX", 1: "Freestyle", 2: "Alpine"}

_CHAR = re.compile(r"^data/char/([a-z]+?)(\d*)_(suit|boot|head|helm|bord)\.xsh$", re.I)


class BankRef:
    def __init__(self, target, kind, rider=None, outfit=0, part=None):
        self.target = target          # see the module's notes
        self.kind = kind              # "skin", "board" or "ui"
        self.rider = rider            # skins and boards: "brodi", ...
        self.outfit = outfit          # suit/boot: outfit 1..6; board: 1..12; 0: every outfit
        self.part = part              # "suit", "boot", "head", "helm", "bord"
        self.game_name = ""           # the outfit's or board's name in the game
        self.board_type = ""          # boards: BX, Freestyle or Alpine

    @property
    def item(self):
        """What it belongs to in a package: one outfit, one board, or the UI.
        ("skin", rider, outfit) / ("board", rider, board) / ("ui", "", 0)"""
        if self.kind == "ui":
            return ("ui", "", 0)
        return (self.kind, self.rider, self.outfit)

    @property
    def file_name(self):
        return self.target.split(":")[-1].split("/")[-1]

    @property
    def label(self):
        if self.kind == "ui":
            return self.target.split("/", 2)[-1]
        name = PART_NAMES.get(self.part, self.part)
        if self.kind == "board":
            text = "Board %d" % self.outfit if self.outfit else "Board"
            if self.game_name:
                text += " - " + self.game_name
            if self.board_type:
                text += " (%s)" % self.board_type
            return text
        return name

    @property
    def group_label(self):
        if self.kind == "skin":
            if not self.outfit:
                return "Every outfit"
            return "Outfit %d" % self.outfit + (" - " + self.game_name if self.game_name else "")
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
            if not low.startswith("data/textures/") and low not in MENU_SCENE:
                continue
            if low.endswith(".xsh"):
                self.refs.append(BankRef(path, "ui"))
            elif low.endswith(".big"):
                for name, data in self._archive(path):
                    if name.lower().endswith(".xsh") and data[:4] == b"SHPX":
                        self.refs.append(BankRef(path + ":" + name, "ui"))
        self.by_target = {r.target.lower(): r for r in self.refs}
        try:
            self._name_refs(disc.read("default.xbe"))
        except Exception:               # another version of the game: no names, nothing else changes
            pass

    def _name_refs(self, xbe):
        """The outfits' and boards' names, from the game's own tables."""
        if xbe[:4] != b"XBEH":
            return
        base = struct.unpack_from("<I", xbe, 0x104)[0]
        nsec, secs = struct.unpack_from("<II", xbe, 0x11C)
        table = []
        for i in range(nsec):
            _, va, _, raw, size = struct.unpack_from("<IIIII", xbe, secs - base + i * 56)
            table.append((va, raw, size))

        def off(va):
            for v, raw, size in table:
                if v <= va < v + size:
                    return raw + va - v
            raise ValueError(va)

        def u32(va):
            return struct.unpack_from("<I", xbe, off(va))[0]

        def text(va):
            o = off(va)
            e = xbe.index(b"\0", o)
            t = xbe[o:e]
            if not t or len(t) > 40 or any(c < 32 or c > 126 for c in t):
                raise ValueError(va)
            return t.decode("latin1")

        riders = [text(u32(XBE_RIDERS + 4 * r)) for r in range(12)]
        if riders[0] != "eddie" or riders[10] != "brodi":
            return
        for ref in self.refs:
            if ref.kind not in ("skin", "board") or ref.rider not in riders or not ref.outfit:
                continue
            r = riders.index(ref.rider)
            if ref.kind == "skin" and ref.outfit <= 7:
                ref.game_name = text(u32(XBE_OUTFITS + (r * 7 + ref.outfit - 1) * 8))
            elif ref.kind == "board" and ref.outfit <= 12:
                rec = XBE_BOARDS + (r * 12 + ref.outfit - 1) * 20
                ref.game_name = text(u32(rec))
                ref.board_type = BOARD_TYPES.get(u32(rec + 8), "")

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
            bank = Bank.parse(self.raw(target))
            # Each picture's name in the tool and its exported file: its tag,
            # with its number when the bank has the tag more than once (the
            # menus' scene names all 131 of its pictures "ssxf").
            count = {}
            for t in bank.textures:
                count[t.tag.lower()] = count.get(t.tag.lower(), 0) + 1
            for i, t in enumerate(bank.textures):
                t.uid = t.tag if count[t.tag.lower()] == 1 else "%s_%03d" % (t.tag, i)
            self._loaded[key] = bank
        return self._loaded[key]

    def item_refs(self, item):
        return [r for r in self.refs if r.item == item]

    def item_game_name(self, item):
        """(the outfit's or board's name in the game, the board type) of an item."""
        for r in self.item_refs(item):
            if r.game_name:
                return r.game_name, r.board_type
        return "", ""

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


def item_label(item, game_name=""):
    """"Brodi outfit 1 (Bamboo Peace)", "Brodi board 3 (Siddhartha)", "UI"."""
    kind, rider, num = item
    if kind == "ui":
        return "UI"
    if kind == "skin" and not num:
        what = "every outfit"
    else:
        what = "%s %d" % ("outfit" if kind == "skin" else "board", num)
    return "%s %s%s" % (rider_name(rider), what, " (%s)" % game_name if game_name else "")


def rider_name(rider):
    return RIDERS.get(rider, rider.capitalize() if rider else "")


def tag_name(tag):
    return TAG_NAMES.get(tag, tag)
