"""Reading the game's files: your SSX Tricky (USA) Xbox disc image (.iso / .xiso)
or a folder of extracted game files (the one holding default.xbe and data\\).

Nothing is ever written to the disc image or the folder.
"""
import os
import struct

SECTOR = 2048
XISO_MAGIC = b"MICROSOFT*XBOX*MEDIA"
# Where the game partition starts in the common image layouts:
# a plain .xiso (0), a full Redump image (0x18300000), and two older rips.
XISO_BASES = (0, 0x18300000, 0x0FD90000, 0x02080000)


class GameDisc:
    """Files of the game by their disc path ("data/char/texxbx.big"),
    matched without regard to letter case."""

    def __init__(self, path):
        self.path = os.path.abspath(path)
        self._files = {}            # lower-case path -> (display path, offset, size) or host path
        self._is_dir = os.path.isdir(self.path)
        if self._is_dir:
            self._scan_folder()
        else:
            self._f = open(self.path, "rb")
            self._scan_iso()

    # -- folder of extracted files ------------------------------------------------
    def _scan_folder(self):
        root = self.path
        if not os.path.isdir(os.path.join(root, "data")):
            for sub in ("game_files", "game"):
                if os.path.isdir(os.path.join(root, sub, "data")):
                    root = os.path.join(root, sub)
                    break
        if not os.path.isdir(os.path.join(root, "data")):
            raise ValueError("no data folder found in %s" % self.path)
        for dirpath, _dirs, files in os.walk(root):
            for name in files:
                full = os.path.join(dirpath, name)
                rel = os.path.relpath(full, root).replace(os.sep, "/")
                self._files[rel.lower()] = (rel, full)

    # -- Xbox disc image ------------------------------------------------------------
    def _scan_iso(self):
        f = self._f
        base = None
        for b in XISO_BASES:
            f.seek(b + 32 * SECTOR)
            if f.read(20) == XISO_MAGIC:
                base = b
                break
        if base is None:
            raise ValueError("%s is not an Xbox disc image" % self.path)
        self._base = base
        f.seek(base + 32 * SECTOR + 20)
        root_sector, root_size = struct.unpack("<II", f.read(8))
        self._walk(root_sector, root_size, "")

    def _walk(self, sector, size, prefix):
        f = self._f
        f.seek(self._base + sector * SECTOR)
        table = f.read(size)
        todo = [0]
        seen = set()
        while todo:
            o = todo.pop()
            if o in seen or o + 14 > len(table):
                continue
            seen.add(o)
            left, right, start, length, attrs, nlen = struct.unpack_from("<HHIIBB", table, o)
            if left == 0xFFFF and right == 0xFFFF:
                continue
            name = table[o + 14:o + 14 + nlen].decode("ascii", "replace")
            path = prefix + name
            if attrs & 0x10:
                if length:
                    self._walk(start, length, path + "/")
            else:
                self._files[path.lower()] = (path, self._base + start * SECTOR, length)
            if left:
                todo.append(left * 4)
            if right:
                todo.append(right * 4)

    # -- access -----------------------------------------------------------------------
    def names(self):
        """Every file's disc path, sorted."""
        return sorted(v[0] for v in self._files.values())

    def exists(self, path):
        return path.replace("\\", "/").lower() in self._files

    def read(self, path):
        v = self._files.get(path.replace("\\", "/").lower())
        if v is None:
            raise FileNotFoundError(path)
        if self._is_dir:
            with open(v[1], "rb") as h:
                return h.read()
        self._f.seek(v[1])
        return self._f.read(v[2])

    def looks_like_ssx_tricky(self):
        return self.exists("data/char/texxbx.big") and self.exists("default.xbe")


def find_disc_from_settings(start_dir):
    """The disc image OpenTricky is set up with (settings.ini [Game] DiscImage),
    looked for beside OpenTricky.exe above start_dir and in
    Documents\\My Games\\SSX Tricky. None when there is none."""
    candidates = []
    d = os.path.abspath(start_dir)
    for _ in range(4):
        candidates.append(os.path.join(d, "settings.ini"))
        d = os.path.dirname(d)
    home = os.path.expanduser("~")
    candidates.append(os.path.join(home, "Documents", "My Games", "SSX Tricky", "settings.ini"))
    for ini in candidates:
        if not os.path.isfile(ini):
            continue
        section = ""
        try:
            with open(ini, "r", encoding="utf-8", errors="replace") as h:
                for line in h:
                    s = line.strip()
                    if s.startswith("[") and s.endswith("]"):
                        section = s[1:-1].strip().lower()
                    elif section == "game" and "=" in s:
                        k, v = s.split("=", 1)
                        if k.strip().lower() == "discimage":
                            v = v.strip().strip('"')
                            if v and not os.path.isabs(v):
                                v = os.path.join(os.path.dirname(ini), v)
                            if v and os.path.exists(v):
                                return v
        except OSError:
            continue
    return None
