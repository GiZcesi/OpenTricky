#!/usr/bin/env python3
"""Fork pass: mark what the race HUD draws as one thing: the Tricky gauge, and each message of the tricks' counter.

The HUD draws with one function per view (HUD_DrawWorldSpaceMarkers sub_000C44E0) and the end of another (sub_000C6F59, the
tail of HUD_DrawRaceOverlay 0xC6730). In them, a block of code draws one thing with all its pieces:
  - the Tricky gauge (0xC4648-0xC4F6E): the rail and its rings, the head, the logo's letters, the marks, the S;
  - the points of the trick under way (0xC5D40-0xC60A5), the last seconds' countdown (0xC6657-0xC6706);
  - one label: an entry of the rider's twelve (rider + 0x577C, 0x14 bytes each: kind, value, duration, elapsed time),
    each kind in its own block, most in a loop over the twelve.
The pass calls hud_anchor_item(gauge, label) where such a block starts -- label: the address of the entry it draws, 0 for
none -- and hud_anchor_item_end() where it ends (port/src/hud_anchor.c): the HUD records appended in between are one
element of the race HUD. An end reached without its start does nothing.

    fix_huditems.py GEN_DIR [--dry-run]
Idempotent. Stops if a block is entered or left anywhere else than at its two labels.
"""
import glob, io, os, re, sys

TAG = "/* fork_huditems */"
DECL = "extern void hud_anchor_item(int gauge, uint32_t label); extern void hud_anchor_item_end(void); " + TAG + "\n"
# function: [(starts, end, gauge, the label's address in the registers there, what it draws)]
SITES = {
    "000C44E0": [
        (["000C4648"], "000C4F6E", 1, "0", "the Tricky gauge"),
        (["000C57EA"], "000C5971", 0, "edi - 4", "a label of kind 0xF"),
        (["000C59BA"], "000C5B0F", 0, "edi - 8", "a label of kind 0x10"),
        (["000C5B6A"], "000C5C34", 0, "edi - 8", "a label of kind 4"),
        (["000C5C8D"], "000C5D14", 0, "eax", "a label of kind 0x11"),
        (["000C5D40"], "000C60A5", 0, "0", "the points of the trick under way"),
        (["000C60D0"], "000C6499", 0, "ebp - 8", "a label of kind 1, 2, 3 or 0xE"),
        (["000C64D1"], "000C65D5", 0, "ebp - 8", "a label of kind 0xA or 0xB"),
        (["000C6657"], "000C6706", 0, "0", "the countdown of the last seconds"),
    ],
    "000C6F59": [
        (["000C7017"], "000C7131", 0, "eax", "a label of kind 0xD"),
        (["000C7306"], "000C7266", 0, "eax", "a label of kind 0xC"),
        (["000C766E", "000C7774"], "000C7892", 0, "edx", "a label of kind 0xA or 0xB"),
    ],
}


def stop(why):
    sys.exit("fix_huditems: %s: stop rather than guess" % why)


def blocks(body):
    """[(label, its code)] of a function, in order."""
    cut = [(m.group(1), m.start(), m.end()) for m in re.finditer(r"^loc_([0-9A-F]{8}): ;\r?\n", body, re.M)]
    return [(l, body[e:cut[i + 1][1] if i + 1 < len(cut) else len(body)]) for i, (l, s, e) in enumerate(cut)]


def check(body, starts, end, what):
    """Everything reached from the starts comes to the end (or returns), and nothing else jumps or falls into it."""
    bl = blocks(body)
    code, order = dict(bl), [l for l, _ in bl]
    for l in starts + [end]:
        if order.count(l) != 1:
            stop("label %s of %s found %d times" % (l, what, order.count(l)))
    nxt = {l: order[i + 1] if i + 1 < len(order) else None for i, l in enumerate(order)}
    last = lambda l: [x.strip() for x in code[l].splitlines() if x.strip() and not x.strip().startswith(("/*", "#", "RECOMP_LOC"))][-1:]
    falls = lambda l: not (last(l) and re.match(r"(goto loc_|.*\breturn; */\*|return;)", last(l)[0]))
    to = {l: set(re.findall(r"goto loc_([0-9A-F]{8});", code[l])) | ({nxt[l]} if falls(l) and nxt[l] else set()) for l in order}
    inside, todo = set(), list(starts)
    while todo:
        l = todo.pop()
        if l in inside or l == end:
            continue
        inside.add(l)
        todo += [t for t in to[l] if t in code]
    # (a switch's table has a way out for a value it does not know, RECOMP_ITAIL: never taken)
    if any(re.search(r"\breturn;", x) and "RECOMP_ITAIL(" not in x for l in inside for x in code[l].splitlines()):
        stop("%s returns before its end" % what)
    if len(inside) > 90:
        stop("%s runs on to %d blocks" % (what, len(inside)))
    bad = [(l, t) for l in order if l not in inside for t in to[l] if t in inside and t not in starts]
    if bad:
        stop("%s is also entered at %s" % (what, bad))
    return len(inside)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if not args:
        sys.exit(__doc__)
    gen, dry, n = args[0], "--dry-run" in sys.argv, 0
    files = {p: io.open(p, encoding="utf-8", errors="surrogateescape", newline="").read()
             for p in sorted(glob.glob(os.path.join(gen, "recomp_*.c")))}
    changed = set()
    for fn, sites in SITES.items():
        head = "void sub_%s(void)" % fn
        hits = [p for p, s in files.items() if re.search(r"^%s\r?\n\{" % re.escape(head), s, re.M)]
        if len(hits) != 1:
            stop("sub_%s in %d files" % (fn, len(hits)))
        path, src = hits[0], files[hits[0]]
        nl = "\r\n" if "\r\n" in src else "\n"
        start = src.index(head + nl + "{")
        end = src.index(nl + "}" + nl, start)
        body = src[start:end]
        if TAG in body:
            print("%s: sub_%s already patched" % (os.path.basename(path), fn))
            continue
        for starts, stop_at, gauge, label, what in sites:
            size = check(body, starts, stop_at, what)
            for l in starts:
                at = "loc_%s: ;%s" % (l, nl)
                body = body.replace(at, at + "    hud_anchor_item(%d, %s); %s /* %s starts */%s" % (gauge, label, TAG, what, nl), 1)
                n += 1
            at = "loc_%s: ;%s" % (stop_at, nl)
            body = body.replace(at, at + "    hud_anchor_item_end(); %s /* %s ends */%s" % (TAG, what, nl), 1)
            n += 1
            print("%s: sub_%s %s 0x%s-0x%s (%d blocks)" % (os.path.basename(path), fn, what, starts[0][2:], stop_at[2:], size))
        files[path] = src[:start] + body + src[end:]
        changed.add(path)
    for path in changed:
        src = files[path]
        nl = "\r\n" if "\r\n" in src else "\n"
        if DECL.replace("\n", nl) not in src:
            first = src.index(nl + "void sub_")
            src = src[:first + len(nl)] + DECL.replace("\n", nl) + src[first + len(nl):]
        if not dry:
            io.open(path, "w", encoding="utf-8", errors="surrogateescape", newline="").write(src)
    print("fix_huditems: %d sites%s" % (n, " (dry run)" if dry else ""))


if __name__ == "__main__":
    main()
