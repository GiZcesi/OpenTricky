#!/usr/bin/env python3
"""
ui_glyphs.py -- the launcher's display face against the words written in it.

A character the display face does not have is drawn by the fallback face (Inter): thinner, upright, at its own
height (a curly apostrophe floating above the capitals, an ellipsis of three thin dots). This reads the style
sheets of the given folders, finds the rules that set the display face (font-family: $display$ or var(--display),
the class list of `.h-display`), finds the elements of the markup those rules reach (their last compound on the
element, each earlier compound on one of its ancestors), and checks every character of their written words
(entities decoded) against the face's character map. In {{data}} the quoted words are checked too; with
--src, the words the program writes into the data a {{data}} names are checked as well: the string literals of
its assignments (Bind("name", &x) then x = ...; BindFunc("name", ...) its body; a list row's member
RegisterMember("m", ...) then .m = ..., by the member's name only: a hit may be another list's member), C escapes
decoded.

  python ui_glyphs.py <display face .otf/.ttf> <folder> [<folder> ...] [--src <code folder> ...]

Exit 0: every character is in the face; 1: the list of those that are not (file:line, character, words, rule).
"""
import html
import html.parser
import os
import re
import struct
import sys
import unicodedata


def cmap_of(path):
    """the code points of a font's character map (formats 4 and 12, the Unicode subtables)"""
    data = open(path, "rb").read()
    num = struct.unpack(">H", data[4:6])[0]
    tables = {}
    for i in range(num):
        tag, _, off, ln = struct.unpack(">4sIII", data[12 + 16 * i: 28 + 16 * i])
        tables[tag] = (off, ln)
    off = tables[b"cmap"][0]
    n = struct.unpack(">H", data[off + 2: off + 4])[0]
    cps = set()
    for i in range(n):
        pid, eid, sub = struct.unpack(">HHI", data[off + 4 + 8 * i: off + 12 + 8 * i])
        if not (pid == 0 or (pid == 3 and eid in (1, 10))):
            continue
        p = off + sub
        fmt = struct.unpack(">H", data[p: p + 2])[0]
        if fmt == 4:
            segx2 = struct.unpack(">H", data[p + 6: p + 8])[0]
            ends = struct.unpack(">%dH" % (segx2 // 2), data[p + 14: p + 14 + segx2])
            starts = struct.unpack(">%dH" % (segx2 // 2), data[p + 16 + segx2: p + 16 + 2 * segx2])
            deltas = struct.unpack(">%dh" % (segx2 // 2), data[p + 16 + 2 * segx2: p + 16 + 3 * segx2])
            ro = p + 16 + 3 * segx2
            ranges = struct.unpack(">%dH" % (segx2 // 2), data[ro: ro + segx2])
            for k, (s, e) in enumerate(zip(starts, ends)):
                for c in range(s, e + 1):
                    if c == 0xFFFF:
                        continue
                    if ranges[k] == 0:
                        g = (c + deltas[k]) & 0xFFFF
                    else:
                        a = ro + 2 * k + ranges[k] + 2 * (c - s)
                        g = struct.unpack(">H", data[a: a + 2])[0]
                        g = (g + deltas[k]) & 0xFFFF if g else 0
                    if g:
                        cps.add(c)
        elif fmt == 12:
            ng = struct.unpack(">I", data[p + 12: p + 16])[0]
            for k in range(ng):
                s, e, g = struct.unpack(">III", data[p + 16 + 12 * k: p + 28 + 12 * k])
                cps.update(range(s, e + 1))
    return cps


LIT = re.compile(r'"((?:[^"\\\n]|\\.)*)"')


def c_string(body):
    """a C string literal's text (\\xHH bytes, \\n, \\", \\\\), as UTF-8"""
    out, i = bytearray(), 0
    while i < len(body):
        ch = body[i]
        if ch == "\\" and i + 1 < len(body):
            n = body[i + 1]
            if n == "x":
                m = re.match(r"[0-9A-Fa-f]{1,2}", body[i + 2:])
                out.append(int(m.group(0), 16))
                i += 2 + len(m.group(0))
                continue
            out += {"n": b"\n", "t": b"\t", "0": b"\0"}.get(n, n.encode())
            i += 2
            continue
        out += ch.encode("utf-8")
        i += 1
    return out.decode("utf-8", "replace")


def statement(src, at):
    """the string literals from at to the end of the statement (the first ; outside a literal)"""
    lits, i = [], at
    while i < len(src):
        if src[i] == ";":
            break
        if src[i] == '"':
            m = LIT.match(src, i)
            if m:
                lits.append((src.count("\n", 0, i) + 1, c_string(m.group(1))))
                i = m.end()
                continue
        i += 1
    return lits


def code_words(folders):
    """name -> [(file:line, words)]: what the program writes into each bound datum and list-row member"""
    files = {}
    for d in folders:
        for f in sorted(os.listdir(d)):
            if f.endswith((".inc", ".cpp", ".h")):
                files[f] = open(os.path.join(d, f), encoding="utf-8", errors="replace").read()
    out = {}

    def assigned(name, target):
        pat = re.compile(r"(?<![\w.])" + re.escape(target) + r"\s*(=(?!=)|\+=|\.push_back\(|\.assign\()")
        for f, src in files.items():
            for m in pat.finditer(src):
                out.setdefault(name, []).extend(("%s:%d" % (f, ln), w) for ln, w in statement(src, m.end()))

    for f, src in files.items():
        for m in re.finditer(r'\bBind\(\s*"(\w+)"\s*,\s*&\s*([\w.]+)\s*\)', src):
            assigned(m.group(1), m.group(2))
        for m in re.finditer(r'\bBindFunc\(\s*"(\w+)"', src):
            body = src[m.end(): src.find("});", m.end())]
            out.setdefault(m.group(1), []).extend(
                ("%s:%d" % (f, src.count("\n", 0, m.end()) + 1 + body.count("\n", 0, k.start())), c_string(k.group(1)))
                for k in LIT.finditer(body))
        for m in re.finditer(r'\bRegisterMember\(\s*"(\w+)"\s*,\s*&\s*\w+::(\w+)', src):
            for g, gsrc in files.items():
                for a in re.finditer(r"\.\s*" + re.escape(m.group(2)) + r"\s*(=(?!=)|\+=)", gsrc):
                    out.setdefault("." + m.group(1), []).extend(("%s:%d" % (g, ln), w) for ln, w in statement(gsrc, a.end()))
    return out


def display_rules(folders):
    """the selectors whose rule sets the display face: [(selector, file:line)]"""
    out = []
    for d in folders:
        for f in sorted(os.listdir(d)):
            if not f.endswith(".rcss"):
                continue
            path = os.path.join(d, f)
            src = open(path, encoding="utf-8").read()
            src = re.sub(r"/\*.*?\*/", lambda m: re.sub(r"[^\n]", " ", m.group(0)), src, flags=re.S)
            for m in re.finditer(r"([^{}]+)\{([^{}]*)\}", src):
                body = m.group(2)
                if not re.search(r"font-family\s*:\s*(\$display\$|var\(--display\))", body):
                    continue
                line = src.count("\n", 0, m.start(1) + len(m.group(1)) - len(m.group(1).lstrip())) + 1
                for sel in m.group(1).split(","):
                    sel = sel.strip()
                    if sel and not sel.startswith("@"):
                        out.append((sel, "%s:%d" % (f, line)))
    return out


def compound(c):
    """a compound selector ("div.a.b#id:hover") -> (tag, classes, id)"""
    c = re.sub(r":[a-z-]+(\([^)]*\))?", "", c)
    tag = re.match(r"[a-zA-Z][\w-]*", c)
    return (tag.group(0).lower() if tag else None, set(re.findall(r"\.([\w-]+)", c)),
            (re.findall(r"#([\w-]+)", c) or [None])[0])


def matches(el, comp):
    tag, cls, eid = comp
    return (tag is None or el["tag"] == tag) and cls <= el["cls"] and (eid is None or el["id"] == eid)


class Tree(html.parser.HTMLParser):
    VOID = {"img", "br", "input", "link", "meta", "hr"}

    def __init__(self, name):
        super().__init__(convert_charrefs=False)
        self.name = name
        self.root = {"tag": "#root", "cls": set(), "id": None, "kids": [], "text": [], "up": None}
        self.cur = self.root

    def handle_starttag(self, tag, attrs):
        a = dict(attrs)
        el = {"tag": tag.lower(), "cls": set((a.get("class") or "").split()), "id": a.get("id"), "kids": [], "text": [],
              "up": self.cur, "line": self.getpos()[0], "attrs": a}
        self.cur["kids"].append(el)
        if tag.lower() not in self.VOID:
            self.cur = el

    def handle_startendtag(self, tag, attrs):
        self.handle_starttag(tag, attrs)
        if tag.lower() not in self.VOID:
            self.cur = self.cur["up"]

    def handle_endtag(self, tag):
        e = self.cur
        while e is not None and e["tag"] != tag.lower():
            e = e["up"]
        if e is not None and e["up"] is not None:
            self.cur = e["up"]

    def handle_data(self, data):
        self.cur["text"].append((self.getpos()[0], data))

    def handle_entityref(self, name):
        self.cur["text"].append((self.getpos()[0], html.unescape("&%s;" % name)))

    def handle_charref(self, name):
        self.cur["text"].append((self.getpos()[0], html.unescape("&#%s;" % name)))


def walk(el):
    yield el
    for k in el["kids"]:
        yield from walk(k)


def reached(el, comps):
    """the selector (compounds, the last one first checked on el) reaches el"""
    if not matches(el, comps[-1]):
        return False
    up, i = el["up"], len(comps) - 2
    while i >= 0 and up is not None:
        if matches(up, comps[i]):
            i -= 1
        up = up["up"]
    return i < 0


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    have = cmap_of(sys.argv[1])
    args = sys.argv[2:]
    src = args[args.index("--src") + 1:] if "--src" in args else []
    folders = args[:args.index("--src")] if "--src" in args else args
    words = code_words(src) if src else {}
    rules = [(s, w, [compound(c) for c in s.replace(">", " ").split()]) for s, w in display_rules(folders)]
    bad = []
    seen = set()
    for d in folders:
        for f in sorted(os.listdir(d)):
            if not f.endswith(".rml"):
                continue
            t = Tree(f)
            t.feed(open(os.path.join(d, f), encoding="utf-8").read())
            for el in walk(t.root):
                hit = next(((s, w) for s, w, c in rules if c and reached(el, c)), None)
                if not hit:
                    continue
                for sub in walk(el):   # its words and its children's (the face is inherited)
                    texts = list(sub["text"]) + [(sub["line"], "{{%s}}" % v) for k, v in sub.get("attrs", {}).items()
                                                 if k == "data-rml" and v]
                    for line, data in texts:
                        exprs = re.findall(r"\{\{(.*?)\}\}", data, flags=re.S)
                        plain = re.sub(r"\{\{.*?\}\}", "", data, flags=re.S)
                        quoted = [q for e in exprs for q in re.findall(r"'([^']*)'", e)]
                        found = [("", plain)] + [("{{'%s'}}" % q, q) for q in quoted]
                        for e in exprs:
                            e = re.sub(r"'[^']*'", "", e)
                            for name in set(re.findall(r"(?<![\w.])[A-Za-z_]\w*(?:\.\w+)*", e)):
                                key = name if "." not in name else "." + name.split(".")[-1]
                                for where, w in words.get(key, []):
                                    found.append(("{{%s}} <- %s" % (name, where), w))
                        for how, text in found:
                            for ch in text:
                                if ch.isspace() or ord(ch) in have or ord(ch) < 32:
                                    continue
                                key = (f, line, ch, how)
                                if key not in seen:
                                    seen.add(key)
                                    bad.append("%s:%d  U+%04X %s  in %s%s  (display face: %s, %s)" %
                                               (f, line, ord(ch), unicodedata.name(ch, "?"), ascii(text.strip()[:60]),
                                                "  " + how if how else "", hit[0], hit[1]))
    for b in bad:
        print(b)
    print("%d rule(s) set the display face; %d character(s) it does not have" % (len(rules), len(bad)))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
