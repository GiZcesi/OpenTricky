#!/usr/bin/env python3
"""Fork pass: the lines of the tricks' names no longer touch each other.

The race HUD writes the names of the tricks under way with sub_000CF010, called once from the end of its overlay
(sub_000C6F59): the words stacked upwards from a fixed last line, each line measured (sub_000C2940) and written centred
(sub_000C24F0, a text and its shadow), one under the other by the font's line height times the text's scale plus 4 units
of the 640x480 screen. The names are drawn about 1.4 times the font's size, and with the shadow 2 units lower a line's
descenders fall on the next line's capitals, at every screen shape.

The pitch, the words of each line and the shadow stay the title's; the letters are written a tenth smaller
(port/src/hud_anchor.c, hud_anchor_names). The pass tells the HUD when that call writes:

    hud_anchor_names(1); g_seh_ebp = ebp; PUSH32(esp, 0); sub_000CF010(); hud_anchor_names(0); /* call 0x000CF010 */

The menus' calls of sub_000CF010 (0x57410, 0x57530, 0x577BF) are left alone.

    fix_namesscale.py GEN_DIR [--dry-run]
Idempotent. Stops if the call is not there exactly once.
"""
import glob, io, os, re, sys

TAG = "/* fork_namesscale */"
DECL = "extern void hud_anchor_names(int on); " + TAG + "\n"
HEAD = "void sub_000C6F59(void)"
CALL = "    g_seh_ebp = ebp; PUSH32(esp, 0); sub_000CF010(); /* call 0x000CF010 */"
NEW = ("    hud_anchor_names(1); g_seh_ebp = ebp; PUSH32(esp, 0); sub_000CF010(); hud_anchor_names(0); /* call 0x000CF010 */ "
       + TAG)


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if not args:
        sys.exit(__doc__)
    gen, dry = args[0], "--dry-run" in sys.argv
    hits = []
    for p in sorted(glob.glob(os.path.join(gen, "recomp_*.c"))):
        s = io.open(p, encoding="utf-8", errors="surrogateescape", newline="").read()
        if re.search(r"^%s\r?\n\{" % re.escape(HEAD), s, re.M):
            hits.append((p, s))
    if len(hits) != 1:
        sys.exit("fix_namesscale: %s in %d files: stop rather than guess" % (HEAD, len(hits)))
    path, src = hits[0]
    nl = "\r\n" if "\r\n" in src else "\n"
    start = src.index(HEAD + nl + "{")
    end = src.index(nl + "}" + nl, start)
    body = src[start:end]
    if TAG in body:
        print("%s: sub_000C6F59 already patched" % os.path.basename(path))
        return
    lines = body.split(nl)
    at = [i for i, l in enumerate(lines) if l == CALL]
    if len(at) != 1:
        sys.exit("fix_namesscale: the call of sub_000CF010 found %d times in sub_000C6F59: stop rather than guess" % len(at))
    lines[at[0]] = NEW
    src = src[:start] + nl.join(lines) + src[end:]
    if DECL.replace("\n", nl) not in src:
        first = src.index(nl + "void sub_")
        src = src[:first + len(nl)] + DECL.replace("\n", nl) + src[first + len(nl):]
    if not dry:
        io.open(path, "w", encoding="utf-8", errors="surrogateescape", newline="").write(src)
    print("fix_namesscale: %s: the names' writing marked in sub_000C6F59%s" % (os.path.basename(path), " (dry run)" if dry else ""))


if __name__ == "__main__":
    main()
