#!/usr/bin/env python3
"""Fork pass: route the race HUD's reads of a place and a distance to go.

Five reads of the race HUD go through the macros of port/src/recomp/hud_reads.h:
  - HUD_DrawRaceOverlay sub_000C6730, the place it draws (0x000C67D3:
    `mov edi, [ebx+0x140]`, the view's rider) -> HUD_READ_COUNTER(ebx), and in
    its tail sub_000C6F59 the "/N" under it (0x000C6F6F: `mov al, [edx+0x88]`,
    the race; the view's rider at +0x2C of the frame) -> HUD_READ_COUNTER_OF;
  - the progress gauge's update sub_000C3EA0: the place of the view's rider
    (0x000C438C: `mov eax, [ebx+0x140]`) -> HUD_READ_PLACE(ebx), and its two
    calls of the distance to go 0x31FC0 (the view's rider at 0x000C42B2, each
    rider at 0x000C42F6) -> HUD_READ_TOGO().
The file that holds them includes hud_reads.h. In a build of the game alone
the macros are the game's own reads (the same code is compiled).

    fix_hudreads.py GEN_DIR [--dry-run]
Idempotent. Stops if a site is not found exactly as expected.
"""
import glob, io, os, sys

TAG = "/* fork_hudreads */"
INC_AFTER = '#include "../recomp_probe.h"\n'
INC = '#include "../hud_reads.h" ' + TAG + "\n"
TOGO_CALL = "PUSH32(esp, 0); sub_00031FC0(); /* call 0x00031FC0 */"
TOGO_NEW = "PUSH32(esp, 0); HUD_READ_TOGO(); " + TAG + " /* call 0x00031FC0 */"
# (function, old statement, new statement, count expected in the function)
SITES = (
    ("sub_000C6730", "    edi = MEM32(ebx + 0x140);\n", "    edi = HUD_READ_COUNTER(ebx); " + TAG + "\n", 1),
    ("sub_000C6F59", "    SET_LO8(eax, MEM8(edx + 0x88));\n",
     "    SET_LO8(eax, HUD_READ_COUNTER_OF(edx, MEM32(esp + 0x2C))); " + TAG + "\n", 1),
    ("sub_000C3EA0", "    eax = MEM32(ebx + 0x140);\n", "    eax = HUD_READ_PLACE(ebx); " + TAG + "\n", 1),
    ("sub_000C3EA0", TOGO_CALL, TOGO_NEW, 2),
)


def body_of(src, name, nl):
    head = "void %s(void)%s{%s" % (name, nl, nl)
    if src.count(head) != 1:
        return None
    start = src.index(head)
    end = src.index(nl + "}" + nl, start)
    return start, end


def main():
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    if not args:
        sys.exit(__doc__)
    gen, dry = args[0], "--dry-run" in sys.argv
    hits = []
    for path in sorted(glob.glob(os.path.join(gen, "recomp_*.c"))):
        src = io.open(path, encoding="utf-8", errors="surrogateescape", newline="").read()
        if "void sub_000C6730(void)" in src or "void sub_000C3EA0(void)" in src:
            hits.append((path, src))
    if len(hits) != 1:
        sys.exit("fix_hudreads: expected sub_000C6730 and sub_000C3EA0 in exactly 1 file, found %d" % len(hits))
    path, src = hits[0]
    nl = "\r\n" if "\r\n" in src else "\n"
    if TAG in src:
        print("%s: already patched" % os.path.basename(path))
        return
    new = src
    done = 0
    for name, old, rep, want in SITES:
        old, rep = old.replace("\n", nl), rep.replace("\n", nl)
        se = body_of(new, name, nl)
        if not se:
            sys.exit("fix_hudreads: %s not found once: stop rather than guess" % name)
        start, end = se
        body = new[start:end]
        if body.count(old) != want:
            sys.exit("fix_hudreads: %s holds %r %d time(s), %d expected: stop rather than guess"
                     % (name, old.strip(), body.count(old), want))
        new = new[:start] + body.replace(old, rep) + new[end:]
        done += want
    inc_after = INC_AFTER.replace("\n", nl)
    if new.count(inc_after) != 1:
        sys.exit("fix_hudreads: the include of recomp_probe.h is not there once: stop rather than guess")
    new = new.replace(inc_after, inc_after + INC.replace("\n", nl), 1)
    print("%s: %d reads routed (sub_000C6730 place, sub_000C6F59 count, sub_000C3EA0 place and 2 distances to go)"
          % (os.path.basename(path), done))
    if not dry:
        io.open(path, "w", encoding="utf-8", errors="surrogateescape", newline="").write(new)
    print("fix_hudreads: %d sites%s" % (done, " (dry run)" if dry else ""))


if __name__ == "__main__":
    main()
