#!/usr/bin/env python3
"""OpenTricky texture tool: browse the game's textures, export them to edit,
import your edited pictures and save them as a texture package (one outfit or
board, or a pack of many) for mods\\skins, mods\\boards, mods\\ui or
mods\\packs. See README.md in this folder.

    python texturetool.py                      the window
    python texturetool.py --help               the command line (list, export, pack)
"""
import argparse
import json
import os
import sys
import threading
import traceback

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "lib"))

import numpy as np  # noqa: E402
from PIL import Image  # noqa: E402

from gamedisc import GameDisc, find_disc_from_settings  # noqa: E402
from catalog import Catalog, rider_name, tag_name, item_label, KIND_FOLDERS  # noqa: E402
from dds import write_dds, read_dds  # noqa: E402
from package import (build_package, write_package, read_package, safe_folder_name,  # noqa: E402
                     default_mods_folder, group_items, package_kind, summary, PackageError)

TOOL_NAME = "OpenTricky Texture Tool"
SETTINGS = os.path.join(HERE, "texturetool-settings.json")
PICTURE_EXTS = (".png", ".dds", ".tga", ".bmp", ".jpg", ".jpeg")
IMAGE_TYPES = [("Pictures", "*.png *.dds *.tga *.bmp *.jpg *.jpeg"), ("PNG", "*.png"), ("DDS", "*.dds"),
               ("All files", "*.*")]

# What each control does, shown when the mouse rests on it.
TIPS = {
    "disc": "Choose your SSX Tricky (USA) Xbox disc image (.iso). The tool only reads it: "
            "nothing on it is ever changed.",
    "package": "Open a texture package you saved before (the folder holding texture.json) "
               "to change it and save it again.",
    "tree": "Every texture of the game. Skins: rider, outfit, then suit or boots (head and helmet are under "
            "\"Every outfit\"). Boards: rider and board. UI: menus, HUD and loading pictures. "
            "Changed ones are shown in orange.",
    "png": "Save the selected picture as a PNG, to edit in any paint program. Keep its size, "
           "or make it 2x or 4x bigger for an HD version.",
    "dds": "Save the selected picture as a DDS, in the game's own compression (DXT1 / DXT3).",
    "all": "Save every picture of what is selected (a file, an outfit, a rider, or all boards...) "
           "as PNG files in a folder you choose. Edit the ones you want, then bring them back "
           "with \"Import folder...\".",
    "import": "Replace the selected picture with your own (PNG, DDS, TGA, BMP or JPG).",
    "folder": "Bring in every picture of a folder at once. The files must keep the names "
              "\"Export all here...\" gave them (for example brodi1_bord_bord.png). "
              "Pictures you did not change are skipped.",
    "undo": "Put the game's own picture back for the selected texture.",
    "original": "Compare: show the game's own picture instead of yours.",
    "name": "The name the game shows for this outfit or board when your package is chosen "
            "(in place of the game's own, like \"Bamboo Peace\"). Leave it empty to show the "
            "package's title.",
    "clear": "Undo every imported picture and start again.",
    "save": "Save everything you changed as one package: one folder with one texture.json, "
            "a .xsh file for each game file you changed and a preview picture. Outfits, boards "
            "and UI can all go in one pack.",
    "title": "The package's name. Its folder gets the same name.",
    "author": "Your name: the game shows it under the package in the R3 list.",
    "version": "Your package's version, shown in the R3 list (for example 1.0).",
    "desc": "A line about the package, shown in the R3 list.",
    "lossless": "Keep your pictures exactly as they are (32-bit). Bigger files. Off: the game's own "
                "compression, like the original textures.",
}


# -- shared helpers -----------------------------------------------------------------------

def load_settings():
    try:
        with open(SETTINGS, "r", encoding="utf-8") as h:
            return json.load(h)
    except (OSError, ValueError):
        return {}


def save_settings(s):
    try:
        with open(SETTINGS, "w", encoding="utf-8") as h:
            json.dump(s, h, indent=2)
    except OSError:
        pass


def read_picture(path):
    """(h, w, 4) RGBA uint8 of a PNG, DDS or other picture file."""
    with open(path, "rb") as h:
        data = h.read()
    if data[:4] == b"DDS ":
        return read_dds(data)
    im = Image.open(path)
    im.load()
    return np.array(im.convert("RGBA"))


def is_pow2(n):
    return n > 0 and n & (n - 1) == 0


def fit_picture(rgba, tex):
    """(picture to use, note) for an imported picture replacing `tex`.
    Same size: as it is. Larger or smaller with the same shape and sides that
    are powers of two (an HD version): kept at its own size. Anything else is
    resized to the texture's size."""
    h, w = rgba.shape[:2]
    if (w, h) == (tex.w, tex.h):
        return rgba, ""
    if is_pow2(w) and is_pow2(h) and w * tex.h == h * tex.w and max(w, h) <= 4096:
        return rgba, "kept at %dx%d (the game's is %dx%d)" % (w, h, tex.w, tex.h)
    im = Image.fromarray(rgba, "RGBA").resize((tex.w, tex.h), Image.LANCZOS)
    return np.array(im), "resized from %dx%d to the game's %dx%d" % (w, h, tex.w, tex.h)


def save_picture(rgba, tex, path):
    if path.lower().endswith(".dds"):
        with open(path, "wb") as h:
            h.write(write_dds(tex.fmt, tex.w, tex.h, tex.pixels, rgba))
    else:
        Image.fromarray(rgba, "RGBA").save(path)


def texture_label(ref, tex):
    if ref.kind == "ui":
        uid = getattr(tex, "uid", tex.tag)
        return tex.long_name if tex.long_name != tex.tag else uid
    return tag_name(tex.tag)


def export_name(ref, tex):
    """The file name "Export all here..." gives a picture, and "Import folder..." reads back."""
    return "%s_%s" % (os.path.splitext(ref.file_name)[0], getattr(tex, "uid", tex.tag))


def open_disc(path):
    disc = GameDisc(path)
    if not disc.looks_like_ssx_tricky():
        raise ValueError("%s is not SSX Tricky's Xbox disc (no data/char/texxbx.big)." % path)
    return Catalog(disc)


def match_folder(catalog, folder):
    """[(path, ref, index)] for the pictures of a folder named as the export
    names them, and [path] of the pictures whose name matches no texture."""
    bases = sorted(((os.path.splitext(r.file_name)[0].lower(), r) for r in catalog.refs),
                   key=lambda x: -len(x[0]))
    found, unknown = [], []
    for name in sorted(os.listdir(folder)):
        stem, ext = os.path.splitext(name)
        if ext.lower() not in PICTURE_EXTS:
            continue
        path = os.path.join(folder, name)
        low = stem.lower()
        hit = None
        for base, ref in bases:
            if low.startswith(base + "_"):
                tag = stem[len(base) + 1:]
                try:
                    bank = catalog.bank(ref.target)
                except ValueError:
                    continue
                for i, t in enumerate(bank.textures):
                    if getattr(t, "uid", t.tag).lower() == tag.lower():
                        hit = (path, ref, i)
                        break
                if hit:
                    break
        if hit:
            found.append(hit)
        else:
            unknown.append(path)
    return found, unknown


# -- the window -----------------------------------------------------------------------------

def run_window(initial_disc):
    import tkinter as tk
    from tkinter import ttk, filedialog, messagebox
    from PIL import ImageTk

    class Tip:
        """A note shown when the mouse rests on a control."""

        def __init__(self, widget, text):
            self.widget, self.text, self.win, self.job = widget, text, None, None
            widget.bind("<Enter>", self.enter, add="+")
            widget.bind("<Leave>", self.leave, add="+")
            widget.bind("<ButtonPress>", self.leave, add="+")

        def enter(self, _e=None):
            self.cancel()
            self.job = self.widget.after(450, self.show)

        def cancel(self):
            if self.job:
                self.widget.after_cancel(self.job)
                self.job = None

        def show(self):
            self.job = None
            if self.win:
                return
            x = self.widget.winfo_rootx() + 12
            y = self.widget.winfo_rooty() + self.widget.winfo_height() + 6
            self.win = tw = tk.Toplevel(self.widget)
            tw.wm_overrideredirect(True)
            tw.attributes("-topmost", True)
            tk.Label(tw, text=self.text, justify="left", wraplength=360, background="#ffffe8",
                     foreground="#222", relief="solid", borderwidth=1, padx=8, pady=5).pack()
            tw.update_idletasks()
            sw = tw.winfo_screenwidth()
            if x + tw.winfo_width() > sw - 8:
                x = max(8, sw - tw.winfo_width() - 8)
            tw.wm_geometry("+%d+%d" % (x, y))

        def leave(self, _e=None):
            self.cancel()
            if self.win:
                self.win.destroy()
                self.win = None

    class SaveDialog(tk.Toplevel):
        def __init__(self, master, meta, what):
            super().__init__(master)
            self.title("Save texture package")
            self.transient(master)
            self.resizable(False, False)
            self.result = None
            pad = {"padx": 8, "pady": 4}
            ttk.Label(self, text=what, wraplength=440).grid(row=0, column=0, columnspan=2, sticky="w", **pad)
            self.vars = {}
            for r, (key, label) in enumerate((("title", "Title"), ("author", "Author"), ("version", "Version")), 1):
                ttk.Label(self, text=label).grid(row=r, column=0, sticky="e", **pad)
                v = tk.StringVar(value=meta.get(key, "" if key != "version" else "1.0"))
                e = ttk.Entry(self, textvariable=v, width=50)
                e.grid(row=r, column=1, sticky="w", **pad)
                Tip(e, TIPS[key])
                self.vars[key] = v
            ttk.Label(self, text="Description").grid(row=4, column=0, sticky="ne", **pad)
            self.desc = tk.Text(self, width=50, height=4, wrap="word")
            self.desc.insert("1.0", meta.get("description", ""))
            self.desc.grid(row=4, column=1, sticky="w", **pad)
            Tip(self.desc, TIPS["desc"])
            self.lossless = tk.BooleanVar(value=bool(meta.get("lossless")))
            c = ttk.Checkbutton(self, text="Lossless (32-bit pictures: exact colours, larger files)",
                                variable=self.lossless)
            c.grid(row=5, column=1, sticky="w", **pad)
            Tip(c, TIPS["lossless"])
            b = ttk.Frame(self)
            b.grid(row=6, column=0, columnspan=2, sticky="e", **pad)
            ttk.Button(b, text="Choose folder and save...", command=self.ok).pack(side="left", padx=4)
            ttk.Button(b, text="Cancel", command=self.destroy).pack(side="left")
            self.bind("<Escape>", lambda e: self.destroy())
            self.grab_set()
            self.wait_window(self)

        def ok(self):
            if not self.vars["title"].get().strip():
                messagebox.showwarning(TOOL_NAME, "Give the package a title.", parent=self)
                return
            self.result = {k: v.get() for k, v in self.vars.items()}
            self.result["description"] = self.desc.get("1.0", "end").strip()
            self.result["lossless"] = self.lossless.get()
            self.destroy()

    class App:
        def __init__(self, root):
            self.root = root
            self.settings = load_settings()
            self.catalog = None
            self.edits = {}            # target -> {index: rgba}
            self.notes = {}            # (target, index) -> note; ("shared", target, index) -> note
            self.names = {}            # item -> the name the game shows for it
            self.meta = {}
            self.node = {}             # tree item -> ("bank", target) / ("tex", target, index) / ("group", [targets])
            self.bank_items = {}       # target -> tree item
            self.current = None        # (target, index or None) or ("group", targets)
            self.show_original = tk.BooleanVar(value=False)
            self.name_var = tk.StringVar()
            self.name_item = None
            self._photo = None

            root.title(TOOL_NAME)
            root.geometry("1240x800")
            root.minsize(1040, 640)

            top = ttk.Frame(root, padding=(8, 6))
            top.pack(fill="x")
            b = ttk.Button(top, text="Open game disc...", command=self.ask_disc)
            b.pack(side="left")
            Tip(b, TIPS["disc"])
            b = ttk.Button(top, text="Open package...", command=self.ask_package)
            b.pack(side="left", padx=6)
            Tip(b, TIPS["package"])
            self.disc_label = ttk.Label(top, text="No game disc open", foreground="#555")
            self.disc_label.pack(side="left", padx=8)

            body = ttk.PanedWindow(root, orient="horizontal")
            body.pack(fill="both", expand=True, padx=8)

            left = ttk.Frame(body)
            self.tree = ttk.Treeview(left, columns=("size", "format"), selectmode="browse")
            self.tree.heading("#0", text="Texture")
            self.tree.heading("size", text="Size")
            self.tree.heading("format", text="Format")
            self.tree.column("#0", width=300)
            self.tree.column("size", width=80, anchor="center", stretch=False)
            self.tree.column("format", width=100, anchor="center", stretch=False)
            self.tree.tag_configure("changed", foreground="#b06000")
            sb = ttk.Scrollbar(left, orient="vertical", command=self.tree.yview)
            self.tree.configure(yscrollcommand=sb.set)
            self.tree.pack(side="left", fill="both", expand=True)
            sb.pack(side="left", fill="y")
            self.tree.bind("<<TreeviewSelect>>", self.on_select)
            self.tree.bind("<<TreeviewOpen>>", self.on_open)
            Tip(self.tree, TIPS["tree"])
            body.add(left, weight=1)

            right = ttk.Frame(body, padding=(8, 0))
            self.canvas = tk.Canvas(right, width=512, height=440, background="#2b2b2b", highlightthickness=0)
            self.canvas.pack(fill="both", expand=True)
            self.canvas.bind("<Configure>", lambda e: self.show())
            self.info = ttk.Label(right, text="", justify="left", wraplength=560)
            self.info.pack(fill="x", pady=(6, 2))
            self.c_orig = ttk.Checkbutton(right, text="Show the game's own picture", variable=self.show_original,
                                          command=self.show)
            self.c_orig.pack(anchor="w")
            Tip(self.c_orig, TIPS["original"])

            namebox = ttk.Frame(right)
            namebox.pack(fill="x", pady=(6, 2))
            self.name_label = ttk.Label(namebox, text="Name in the game:")
            self.name_label.pack(side="left")
            self.name_entry = ttk.Entry(namebox, textvariable=self.name_var, width=34)
            self.name_entry.pack(side="left", padx=6)
            self.name_for = ttk.Label(namebox, text="", foreground="#555")
            self.name_for.pack(side="left")
            self.name_var.trace_add("write", self.on_name)
            Tip(self.name_entry, TIPS["name"])
            Tip(self.name_label, TIPS["name"])

            row = ttk.Frame(right)
            row.pack(fill="x", pady=(6, 2))
            self.b_png = ttk.Button(row, text="Export PNG...", command=lambda: self.export(".png"))
            self.b_dds = ttk.Button(row, text="Export DDS...", command=lambda: self.export(".dds"))
            self.b_all = ttk.Button(row, text="Export all here...", command=self.export_many)
            for b, tip in ((self.b_png, "png"), (self.b_dds, "dds"), (self.b_all, "all")):
                b.pack(side="left", padx=(0, 6))
                Tip(b, TIPS[tip])
            row = ttk.Frame(right)
            row.pack(fill="x", pady=(2, 4))
            self.b_imp = ttk.Button(row, text="Import...", command=self.do_import)
            self.b_dir = ttk.Button(row, text="Import folder...", command=self.import_folder)
            self.b_rev = ttk.Button(row, text="Undo import", command=self.revert)
            for b, tip in ((self.b_imp, "import"), (self.b_dir, "folder"), (self.b_rev, "undo")):
                b.pack(side="left", padx=(0, 6))
                Tip(b, TIPS[tip])
            body.add(right, weight=2)

            bottom = ttk.Frame(root, padding=(8, 6))
            bottom.pack(fill="x")
            self.status = ttk.Label(bottom, text="")
            self.status.pack(side="left")
            b = ttk.Button(bottom, text="Save As...", command=self.save_as)
            b.pack(side="right")
            Tip(b, TIPS["save"])
            b = ttk.Button(bottom, text="Clear all changes", command=self.clear_all)
            b.pack(side="right", padx=6)
            Tip(b, TIPS["clear"])

            self.update_buttons()
            self.update_status()
            disc = initial_disc or self.settings.get("disc") or find_disc_from_settings(HERE)
            if disc and os.path.exists(disc):
                root.after(100, lambda: self.load_disc(disc))
            else:
                root.after(100, self.ask_disc)

        # ---- disc ------------------------------------------------------------------
        def ask_disc(self):
            path = filedialog.askopenfilename(
                title="Your SSX Tricky (USA) Xbox disc image",
                filetypes=[("Xbox disc image", "*.iso *.xiso"), ("All files", "*.*")])
            if path:
                self.load_disc(path)

        def load_disc(self, path):
            if self.edits and not messagebox.askyesno(TOOL_NAME, "Open another disc? Your unsaved changes are lost."):
                return
            self.disc_label.config(text="Reading %s ..." % os.path.basename(path))
            self.root.config(cursor="watch")
            result = {}

            def work():
                try:
                    result["cat"] = open_disc(path)
                except Exception as e:      # shown to the user
                    result["err"] = str(e)

            th = threading.Thread(target=work, daemon=True)
            th.start()

            def wait():
                if th.is_alive():
                    self.root.after(100, wait)
                    return
                self.root.config(cursor="")
                if "err" in result:
                    self.disc_label.config(text="No game disc open")
                    messagebox.showerror(TOOL_NAME, result["err"])
                    return
                self.catalog = result["cat"]
                self.edits, self.notes, self.names, self.meta, self.current = {}, {}, {}, {}, None
                self.settings["disc"] = path
                save_settings(self.settings)
                self.disc_label.config(text=path)
                self.fill_tree()
                self.show()
                self.update_buttons()
                self.update_status()
            wait()

        # ---- tree --------------------------------------------------------------------
        def fill_tree(self):
            t = self.tree
            t.delete(*t.get_children())
            self.node, self.bank_items = {}, {}
            cat = self.catalog
            roots = {k: t.insert("", "end", text=label, open=False)
                     for k, label in (("skin", "Skins"), ("board", "Boards"), ("ui", "UI"))}
            groups = {}
            members = {}               # group item -> [targets]

            def group(key, parent, text):
                if key not in groups:
                    groups[key] = t.insert(parent, "end", text=text)
                    members[groups[key]] = []
                return groups[key]

            for k in roots:
                members[roots[k]] = []
            for r in sorted(cat.refs, key=lambda r: (r.kind, rider_name(r.rider or ""), r.outfit or 99,
                                                    r.part or "", r.target.lower())):
                chain = [roots[r.kind]]
                if r.kind == "ui":
                    parent = roots["ui"]
                    if ":" in r.target:
                        arch = r.target.split(":")[0].split("/")[-1]
                        parent = group(("ui", arch), parent, arch)
                        chain.append(parent)
                    text = r.file_name
                else:
                    parent = group((r.kind, r.rider), roots[r.kind], rider_name(r.rider))
                    chain.append(parent)
                    if r.kind == "skin":
                        parent = group((r.kind, r.rider, r.outfit), parent, r.group_label)
                        chain.append(parent)
                    text = r.label
                item = t.insert(parent, "end", text=text, values=("", ""))
                t.insert(item, "end", text="...")      # filled when opened
                self.node[item] = ("bank", r.target)
                self.bank_items[r.target] = item
                for g in chain:
                    members[g].append(r.target)
            for g, targets in members.items():
                self.node[g] = ("group", targets)

        def on_open(self, _e=None):
            item = self.tree.focus()
            n = self.node.get(item)
            if n and n[0] == "bank":
                self.fill_bank(item, n[1])

        def fill_bank(self, item, target):
            t = self.tree
            kids = t.get_children(item)
            if kids and self.node.get(kids[0]):
                return
            t.delete(*kids)
            ref = self.catalog.ref(target)
            try:
                bank = self.catalog.bank(target)
            except ValueError as e:
                t.insert(item, "end", text="(could not be read: %s)" % e)
                return
            for i, tex in enumerate(bank.textures):
                c = t.insert(item, "end", text=texture_label(ref, tex),
                             values=("%dx%d" % (tex.w, tex.h), tex.format_name))
                self.node[c] = ("tex", target, i)
            self.mark(target)

        def mark(self, target):
            item = self.bank_items.get(target)
            if not item:
                return
            changed = self.edits.get(target, {})
            self.tree.item(item, tags=("changed",) if changed else ())
            for c in self.tree.get_children(item):
                n = self.node.get(c)
                if n and n[0] == "tex":
                    self.tree.item(c, tags=("changed",) if n[2] in changed else ())

        def on_select(self, _e=None):
            sel = self.tree.selection()
            n = self.node.get(sel[0]) if sel else None
            if n and n[0] == "bank":
                self.fill_bank(sel[0], n[1])
                self.current = (n[1], None)
            elif n and n[0] == "tex":
                self.current = (n[1], n[2])
            elif n and n[0] == "group":
                self.current = ("group", n[1])
            else:
                self.current = None
            self.show_original.set(False)
            self.show()
            self.update_buttons()
            self.update_name()

        def selected_ref(self):
            if self.current and self.current[0] != "group":
                return self.catalog.ref(self.current[0])
            return None

        # ---- the name in the game --------------------------------------------------------
        def update_name(self):
            ref = self.selected_ref()
            item = None
            if ref is None and self.current and self.current[0] == "group":
                items = {self.catalog.ref(t).item for t in self.current[1]}
                if len(items) == 1:
                    item = items.pop()
            elif ref is not None:
                item = ref.item
            if item and (item[0] == "ui" or not item[2]):
                item = None                    # UI, heads and helmets: no name of their own
            self.name_item = None
            self.name_var.set(self.names.get(item, "") if item else "")
            self.name_item = item
            if item:
                game, btype = self.catalog.item_game_name(item)
                self.name_entry.state(["!disabled"])
                self.name_for.config(text="for %s%s" % (item_label(item, game), ", " + btype if btype else ""))
            else:
                self.name_entry.state(["disabled"])
                self.name_for.config(text="(pick an outfit or a board)")

        def on_name(self, *_a):
            if self.name_item:
                v = self.name_var.get()
                if v.strip():
                    self.names[self.name_item] = v
                else:
                    self.names.pop(self.name_item, None)

        # ---- preview -------------------------------------------------------------------
        def picture(self):
            """(rgba, tex, ref, changed) of the selected texture, or None."""
            if not self.current or self.current[0] == "group" or self.current[1] is None:
                return None
            target, i = self.current
            tex = self.catalog.bank(target).textures[i]
            new = self.edits.get(target, {}).get(i)
            if new is not None and not self.show_original.get():
                return new, tex, self.catalog.ref(target), True
            return tex.rgba(), tex, self.catalog.ref(target), new is not None

        def show(self):
            c = self.canvas
            c.delete("all")
            cw, ch = max(c.winfo_width(), 64), max(c.winfo_height(), 64)
            p = self.picture() if self.catalog else None
            if not p:
                msg = "Open your SSX Tricky Xbox disc image to start." if not self.catalog else \
                      "Pick a texture on the left."
                if self.current and self.current[0] == "group":
                    n = sum(len(self.edits.get(t, {})) for t in self.current[1])
                    msg = "%d texture files here%s.\n\"Export all here...\" saves all their pictures." % (
                        len(self.current[1]), ", %d pictures changed" % n if n else "")
                elif self.current and self.current[1] is None:
                    ref = self.catalog.ref(self.current[0])
                    msg = "%s\n%d pictures. Open it to see them." % (
                        ref.target, len(self.catalog.bank(ref.target).textures))
                c.create_text(cw // 2, ch // 2, text=msg, fill="#ccc", justify="center")
                self.info.config(text="")
                return
            rgba, tex, ref, changed = p
            h, w = rgba.shape[:2]
            scale = min((cw - 16) / w, (ch - 16) / h, 4.0)
            dw, dh = max(1, int(w * scale)), max(1, int(h * scale))
            im = Image.fromarray(rgba, "RGBA").resize((dw, dh), Image.NEAREST if scale >= 1 else Image.LANCZOS)
            board = Image.new("RGBA", (dw, dh), (200, 200, 200, 255))
            sq = 8
            dark = Image.new("RGBA", (sq, sq), (150, 150, 150, 255))
            for y in range(0, dh, sq):
                for x in range((y // sq) % 2 * sq, dw, 2 * sq):
                    board.paste(dark, (x, y))
            board.alpha_composite(im)
            self._photo = ImageTk.PhotoImage(board)
            c.create_image(cw // 2, ch // 2, image=self._photo)
            lines = ["%s  -  %s" % (ref.target, texture_label(ref, tex)),
                     "Game: %dx%d %s" % (tex.w, tex.h, tex.format_name)]
            if changed:
                i = self.current[1]
                mine = self.edits[ref.target][i]
                note = self.notes.get((ref.target, i))
                lines.append("Changed: your picture, %dx%d%s" % (mine.shape[1], mine.shape[0],
                                                                 "; " + note if note else ""))
                lines.append(self.shared_note(ref.target, i))
            self.info.config(text="\n".join(x for x in lines if x))

        def shared_note(self, target, i):
            key = ("shared", target, i)
            if key not in self.notes:
                shared = self.catalog.shared_with(target, i)
                note = ""
                if shared:
                    names = ", ".join("%s %s" % (r.file_name, self.catalog.bank(r.target).textures[k].tag)
                                      for r, k in shared[:6])
                    more = " and %d more" % (len(shared) - 6) if len(shared) > 6 else ""
                    note = ("The game uses this same picture on %s%s: while this package is used, "
                            "they change too." % (names, more))
                self.notes[key] = note
            return self.notes[key]

        def update_buttons(self):
            tex = bool(self.current and self.current[0] != "group" and self.current[1] is not None)
            many = bool(self.current)
            changed = tex and self.current[1] in self.edits.get(self.current[0], {})
            for b, on in ((self.b_png, tex), (self.b_dds, tex), (self.b_imp, tex), (self.b_rev, changed),
                          (self.b_all, many), (self.b_dir, bool(self.catalog))):
                b.state(["!disabled"] if on else ["disabled"])
            self.c_orig.state(["!disabled"] if changed else ["disabled"])

        def update_status(self):
            n = sum(len(v) for v in self.edits.values())
            if not n:
                self.status.config(text="No changes")
                return
            files = sum(1 for v in self.edits.values() if v)
            items = group_items(self.catalog, self.edits)
            parts = []
            for kind, word in (("skin", "outfit"), ("board", "board")):
                k = sum(1 for i in items if i[0] == kind)
                if k:
                    parts.append("%d %s%s" % (k, word, "" if k == 1 else "s"))
            if ("ui", "", 0) in items:
                parts.append("UI")
            self.status.config(text="%d picture%s changed in %d file%s: %s" % (
                n, "" if n == 1 else "s", files, "" if files == 1 else "s", ", ".join(parts)))

        def changed_all(self, targets):
            for t in targets:
                self.mark(t)
            self.show()
            self.update_buttons()
            self.update_status()

        # ---- export / import -------------------------------------------------------------
        def last_dir(self, key):
            d = self.settings.get(key)
            return d if d and os.path.isdir(d) else os.path.expanduser("~")

        def remember(self, key, folder):
            self.settings[key] = folder
            save_settings(self.settings)

        def export(self, ext):
            p = self.picture()
            if not p:
                return
            rgba, tex, ref, _ = p
            path = filedialog.asksaveasfilename(
                title="Export picture", initialdir=self.last_dir("export_dir"), initialfile=export_name(ref, tex) + ext,
                defaultextension=ext, filetypes=[("PNG", "*.png")] if ext == ".png" else [("DDS", "*.dds")])
            if not path:
                return
            self.remember("export_dir", os.path.dirname(path))
            if ext == ".dds" and self.edits.get(ref.target, {}).get(self.current[1]) is not None \
                    and not self.show_original.get():
                tex = tex.replaced(rgba)
            try:
                save_picture(rgba, tex, path)
            except OSError as e:
                messagebox.showerror(TOOL_NAME, str(e))

        def export_many(self):
            if not self.current:
                return
            targets = self.current[1] if self.current[0] == "group" else [self.current[0]]
            folder = filedialog.askdirectory(title="Export every picture of the %d file%s here to" % (
                len(targets), "" if len(targets) == 1 else "s"), initialdir=self.last_dir("export_dir"))
            if not folder:
                return
            self.remember("export_dir", folder)
            self.root.config(cursor="watch")
            self.root.update()
            n = 0
            try:
                for target in targets:
                    ref = self.catalog.ref(target)
                    for i, tex in enumerate(self.catalog.bank(target).textures):
                        rgba = self.edits.get(target, {}).get(i)
                        Image.fromarray(tex.rgba() if rgba is None else rgba, "RGBA").save(
                            os.path.join(folder, export_name(ref, tex) + ".png"))
                        n += 1
            except (OSError, ValueError) as e:
                messagebox.showerror(TOOL_NAME, str(e))
                return
            finally:
                self.root.config(cursor="")
            messagebox.showinfo(TOOL_NAME, "%d pictures saved in %s\n\nEdit the ones you want, then use "
                                           "\"Import folder...\" to bring them all back." % (n, folder))

        def do_import(self):
            if not self.current or self.current[0] == "group" or self.current[1] is None:
                return
            target, i = self.current
            tex = self.catalog.bank(target).textures[i]
            path = filedialog.askopenfilename(title="Import your picture for %s" % tex.tag,
                                              initialdir=self.last_dir("import_dir"), filetypes=IMAGE_TYPES)
            if not path:
                return
            self.remember("import_dir", os.path.dirname(path))
            try:
                rgba = read_picture(path)
            except Exception as e:
                messagebox.showerror(TOOL_NAME, "%s could not be read:\n%s" % (os.path.basename(path), e))
                return
            rgba, note = fit_picture(rgba, tex)
            self.edits.setdefault(target, {})[i] = rgba
            self.notes[(target, i)] = note
            self.show_original.set(False)
            self.changed_all([target])

        def import_folder(self):
            if not self.catalog:
                return
            folder = filedialog.askdirectory(title="A folder of your pictures, named as \"Export all here...\" "
                                                   "names them", initialdir=self.last_dir("import_dir"))
            if not folder:
                return
            self.remember("import_dir", folder)
            self.root.config(cursor="watch")
            self.root.update()
            done, same, bad = [], 0, []
            try:
                found, unknown = match_folder(self.catalog, folder)
                for path, ref, i in found:
                    tex = self.catalog.bank(ref.target).textures[i]
                    try:
                        rgba = read_picture(path)
                    except Exception as e:
                        bad.append("%s: %s" % (os.path.basename(path), e))
                        continue
                    if rgba.shape == (tex.h, tex.w, 4) and np.array_equal(rgba, tex.rgba()):
                        same += 1                  # exported and not changed
                        continue
                    rgba, note = fit_picture(rgba, tex)
                    self.edits.setdefault(ref.target, {})[i] = rgba
                    self.notes[(ref.target, i)] = note
                    done.append(ref.target)
            finally:
                self.root.config(cursor="")
            self.changed_all(set(done))
            lines = ["%d picture%s imported." % (len(done), "" if len(done) == 1 else "s")]
            if same:
                lines.append("%d skipped: the same as the game's." % same)
            if unknown:
                lines.append("%d not matched to a texture (their names are not as Export names them):\n  %s" % (
                    len(unknown), "\n  ".join(os.path.basename(u) for u in unknown[:8]) +
                    ("\n  ..." if len(unknown) > 8 else "")))
            if bad:
                lines.append("%d could not be read:\n  %s" % (len(bad), "\n  ".join(bad[:5])))
            messagebox.showinfo(TOOL_NAME, "\n\n".join(lines))

        def revert(self):
            if not self.current or self.current[0] == "group" or self.current[1] is None:
                return
            target, i = self.current
            self.edits.get(target, {}).pop(i, None)
            if not self.edits.get(target):
                self.edits.pop(target, None)
            self.changed_all([target])

        def clear_all(self):
            if self.edits and messagebox.askyesno(TOOL_NAME, "Undo every imported picture?"):
                targets = list(self.edits)
                self.edits, self.notes, self.names, self.meta = {}, {}, {}, {}
                self.update_name()
                self.changed_all(targets)

        # ---- packages ----------------------------------------------------------------------
        def save_as(self):
            if not self.catalog:
                return
            if not self.edits:
                messagebox.showinfo(TOOL_NAME, "Nothing has been changed yet: pick a texture and Import your picture.")
                return
            kind = package_kind(group_items(self.catalog, self.edits))
            dlg = SaveDialog(self.root, self.meta, summary(self.catalog, self.edits))
            if not dlg.result:
                return
            meta = dlg.result
            start = self.settings.get("save_dir_" + kind) or default_mods_folder(kind, HERE) or \
                self.last_dir("export_dir")
            if start and not os.path.isdir(start):
                start = os.path.dirname(start) if os.path.isdir(os.path.dirname(start)) else None
            folder = filedialog.askdirectory(
                title="Save in (OpenTricky's mods\\%s folder, or anywhere)" % KIND_FOLDERS[kind],
                initialdir=start or os.path.expanduser("~"))
            if not folder:
                return
            dest = os.path.join(folder, safe_folder_name(meta["title"]))
            if os.path.exists(os.path.join(dest, "texture.json")) and not messagebox.askyesno(
                    TOOL_NAME, "%s already holds a package. Replace it?" % dest):
                return
            self.root.config(cursor="watch")
            self.root.update()
            try:
                _, files = build_package(self.catalog, self.edits, meta, self.names, lossless=meta.get("lossless"))
                write_package(dest, files)
            except (PackageError, OSError, ValueError) as e:
                messagebox.showerror(TOOL_NAME, str(e))
                return
            finally:
                self.root.config(cursor="")
            self.meta = meta
            self.remember("save_dir_" + kind, folder)
            n = len(files) - 2
            hint = "" if os.path.basename(os.path.normpath(folder)).lower() == KIND_FOLDERS[kind] else \
                "\n\nCopy that folder into mods\\%s next to SSX Tricky.exe." % KIND_FOLDERS[kind]
            messagebox.showinfo(TOOL_NAME, "Saved, with %d texture file%s and one texture.json:\n%s%s" % (
                n, "" if n == 1 else "s", dest, hint))

        def ask_package(self):
            if not self.catalog:
                messagebox.showinfo(TOOL_NAME, "Open the game disc first.")
                return
            folder = filedialog.askdirectory(title="A texture package folder (it holds texture.json)",
                                             initialdir=self.last_dir("export_dir"))
            if not folder:
                return
            if self.edits and not messagebox.askyesno(TOOL_NAME, "Open this package? Your unsaved changes are lost."):
                return
            try:
                meta, edits, names = read_package(folder, self.catalog)
            except (PackageError, OSError, ValueError, KeyError, IndexError) as e:
                messagebox.showerror(TOOL_NAME, str(e))
                return
            old = list(self.edits)
            self.edits, self.notes, self.names, self.meta = edits, {}, names, meta
            self.update_name()
            self.changed_all(set(old) | set(edits))

    root = tk.Tk()
    try:
        ttk.Style().theme_use("vista" if sys.platform == "win32" else "clam")
    except tk.TclError:
        pass
    App(root)
    root.mainloop()


# -- the command line ------------------------------------------------------------------------

def parse_target(s):
    """"<target>" or "<target>#<index or tag>"."""
    if "#" in s:
        t, i = s.rsplit("#", 1)
        return t, i
    return s, None


def find_index(bank, which):
    if which is None:
        return None
    if which.isdigit():
        return int(which)
    for i, t in enumerate(bank.textures):
        if t.tag == which:
            return i
    raise SystemExit("no picture %r in that file (it has %s)" % (which, ", ".join(t.tag for t in bank.textures)))


def cli(argv):
    ap = argparse.ArgumentParser(prog="texturetool.py", description=TOOL_NAME + " (command line)")
    ap.add_argument("--disc", help="your SSX Tricky (USA) Xbox disc image, or a folder of its files "
                                   "(default: the last one used, or OpenTricky's settings.ini)")
    sub = ap.add_subparsers(dest="cmd", required=True)
    p = sub.add_parser("list", help="the texture files, or the pictures of one")
    p.add_argument("what", nargs="?", default="", help="skin, board, ui, or a file such as data/char/brodi1_suit.xsh")
    p = sub.add_parser("export", help="save pictures as PNG or DDS")
    p.add_argument("target", help="data/char/brodi1_suit.xsh, or ...#suit / ...#0 for one picture")
    p.add_argument("out", help="a .png or .dds file for one picture, else a folder")
    p = sub.add_parser("pack", help="make a texture package (one outfit or board, or a pack of many)")
    p.add_argument("--out", required=True, help="the folder to save the package in (e.g. mods/boards)")
    p.add_argument("--title", required=True)
    p.add_argument("--author", default="")
    p.add_argument("--description", default="")
    p.add_argument("--version", default="1.0")
    p.add_argument("--lossless", action="store_true", help="32-bit pictures instead of the game's formats")
    p.add_argument("--name", action="append", default=[], metavar="FILE=NAME",
                   help="the name the game shows for the outfit or board of FILE, "
                        "e.g. data/char/brodi1_bord.xsh=\"Element Alpine\" (repeat for each)")
    p.add_argument("--folder", help="also every picture of this folder named as export names them")
    p.add_argument("pictures", nargs="*", help="<file>#<picture>=<your picture>, "
                                               "e.g. data/char/brodi1_suit.xsh#suit=my_suit.png")
    a = ap.parse_args(argv)

    disc = a.disc or load_settings().get("disc") or find_disc_from_settings(HERE)
    if not disc:
        raise SystemExit("no game disc: give --disc <your SSX Tricky Xbox disc image>")
    cat = open_disc(disc)

    if a.cmd == "list":
        if a.what in ("", "skin", "board", "ui"):
            for r in cat.refs:
                if not a.what or r.kind == a.what:
                    extra = "" if r.kind == "ui" else "  %s %s" % (rider_name(r.rider), r.group_label or r.label)
                    print("%-6s %s%s" % (r.kind, r.target, extra))
        else:
            ref = cat.ref(a.what)
            if not ref:
                raise SystemExit("no texture file %s" % a.what)
            for i, t in enumerate(cat.bank(ref.target).textures):
                print("#%d %-5s %4dx%-4d %-13s %-20s keys %s" % (
                    i, t.tag, t.w, t.h, t.format_name, texture_label(ref, t),
                    " ".join("%016x" % k for k in t.level0_keys())))
        return 0

    if a.cmd == "export":
        target, which = parse_target(a.target)
        ref = cat.ref(target)
        if not ref:
            raise SystemExit("no texture file %s" % target)
        bank = cat.bank(ref.target)
        i = find_index(bank, which)
        if i is not None and a.out.lower().endswith((".png", ".dds")):
            tex = bank.textures[i]
            save_picture(tex.rgba(), tex, a.out)
            print(a.out)
            return 0
        os.makedirs(a.out, exist_ok=True)
        for k, tex in enumerate(bank.textures):
            if i is None or k == i:
                path = os.path.join(a.out, export_name(ref, tex) + ".png")
                save_picture(tex.rgba(), tex, path)
                print(path)
        return 0

    if a.cmd == "pack":
        edits = {}

        def add(ref, i, pic_path, rgba=None):
            tex = cat.bank(ref.target).textures[i]
            rgba, note = fit_picture(read_picture(pic_path) if rgba is None else rgba, tex)
            if note:
                print("%s: %s" % (pic_path, note))
            edits.setdefault(ref.target, {})[i] = rgba

        for spec in a.pictures:
            if "=" not in spec:
                raise SystemExit("%s: expected <file>#<picture>=<your picture>" % spec)
            left, pic = spec.split("=", 1)
            target, which = parse_target(left)
            ref = cat.ref(target)
            if not ref or which is None:
                raise SystemExit("%s: expected <file>#<picture>=<your picture>" % spec)
            add(ref, find_index(cat.bank(ref.target), which), pic)
        if a.folder:
            found, unknown = match_folder(cat, a.folder)
            for path, ref, i in found:
                tex = cat.bank(ref.target).textures[i]
                rgba = read_picture(path)
                if rgba.shape == (tex.h, tex.w, 4) and np.array_equal(rgba, tex.rgba()):
                    continue
                add(ref, i, path, rgba)
            for u in unknown:
                print("%s: not matched to a texture" % u)
        names = {}
        for spec in a.name:
            if "=" not in spec:
                raise SystemExit("--name %s: expected FILE=NAME" % spec)
            target, name = spec.split("=", 1)
            ref = cat.ref(target)
            if not ref:
                raise SystemExit("--name %s: no texture file %s" % (spec, target))
            names[ref.item] = name
        try:
            kind, files = build_package(cat, edits, {"title": a.title, "author": a.author,
                                                     "description": a.description, "version": a.version},
                                        names, lossless=a.lossless)
        except PackageError as e:
            raise SystemExit(str(e))
        dest = os.path.join(a.out, safe_folder_name(a.title))
        write_package(dest, files)
        print("%s package saved: %s (%s)" % (kind, dest, summary(cat, edits)))
        return 0
    return 1


def main():
    if len(sys.argv) > 1 and sys.argv[1] not in ("--window",):
        if sys.argv[1].lower().endswith((".iso", ".xiso")) and len(sys.argv) == 2:
            run_window(sys.argv[1])
            return 0
        return cli(sys.argv[1:])
    try:
        run_window(None)
    except Exception:
        traceback.print_exc()
        input("Press Enter to close.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
