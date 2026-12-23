"""
Which functions follow MXCSR's flush-to-zero mode (recomp_types.h, "Flush-to-zero").

The rule, on the instructions alone: a function in which a rsqrtps / rsqrtss
takes a value that one of the function's own SSE operations computed. A
reciprocal square root answers an infinity to a denormal, and the title guards
it with a test against zero: with the mode off that test misses the denormal.

Where each register's value comes from is followed through the function, over
all its paths:
    op      computed by a single-precision SSE operation of this function
    mem     read from memory (or from a general register)
    entry   in the register when the function was entered
    call    left there by a function called before
A value may have several origins (the lanes of a shuffle, two paths that meet).
Only "op" makes the function follow the mode. A rsqrtps fed by the others alone
is reported (report()): such a value was computed elsewhere, and whether it can
be a denormal is a question for a person.
"""

from collections import defaultdict

RSQRT = ("rsqrtps", "rsqrtss")
ARITH = {"addps", "subps", "mulps", "divps", "addss", "subss", "mulss", "divss"}
SCALAR = {"addss", "subss", "mulss", "divss"}
# These replace the destination; every other one also keeps something of it.
MOVES = {"movaps", "movups", "movapd", "movupd", "movdqa", "movdqu", "movd", "movq",
         "sqrtps", "rcpps", "rsqrtps", "cvtdq2ps", "cvtps2dq", "cvttps2dq", "pshufd"}
XMM = tuple(f"xmm{i}" for i in range(8))

sites = []      # (function, address, origins, followed), one for each rsqrtps seen


def _is_xmm(op):
    return op.type == "reg" and op.reg in XMM


def _step(insn, state):
    """The origins after one instruction."""
    m, ops = insn.mnemonic, insn.operands
    if insn.is_call:
        for r in XMM:
            state[r] = frozenset({"call"})
        return
    if not ops or not _is_xmm(ops[0]):
        return
    d = ops[0].reg
    if m in ("xorps", "pxor") and len(ops) > 1 and _is_xmm(ops[1]) and ops[1].reg == d:
        state[d] = frozenset()                      # a zero
        return
    src = frozenset()
    for op in ops[1:]:
        if _is_xmm(op):
            src |= state[op.reg]
        elif op.type in ("mem", "reg"):
            src |= {"mem"}
    if m in ARITH:
        # the low lane alone for the scalar forms: the others stay
        state[d] = frozenset({"op"}) | (state[d] if m in SCALAR else frozenset())
    elif m in MOVES or (m == "movss" and len(ops) > 1 and ops[1].type == "mem"):
        state[d] = src
    else:
        state[d] = state[d] | src


def follows_mode(name, blocks, start):
    """True if the function's packed operations follow the mode."""
    if not any(i.mnemonic in RSQRT for b in blocks for i in b.instructions):
        return False
    known = {b.start: b for b in blocks}
    preds = defaultdict(list)
    for b in blocks:
        for s in b.successors:
            if s in known:
                preds[s].append(b.start)
    entry = {r: frozenset({"entry"}) for r in XMM}
    outs, out_of = {}, {}
    changed = True
    while changed:
        changed = False
        for b in blocks:
            states = [outs[p] for p in preds[b.start] if p in outs]
            if b.start == start or not preds[b.start]:
                states.append(entry)
            if not states:
                continue
            cur = {r: frozenset().union(*(s[r] for s in states)) for r in XMM}
            for insn in b.instructions:
                if insn.mnemonic in RSQRT:
                    op = insn.operands[1]
                    out_of[insn.address] = cur[op.reg] if _is_xmm(op) else frozenset({"mem"})
                _step(insn, cur)
            if outs.get(b.start) != cur:
                outs[b.start] = cur
                changed = True
    seen = [i.address for b in blocks for i in b.instructions if i.mnemonic in RSQRT]
    follow = any("op" in out_of.get(a, ("op",)) for a in seen)      # an unreached one: followed
    for a in seen:
        sites.append((name, a, tuple(sorted(out_of.get(a, ("unreached",)))), follow))
    if follow and any(i.mnemonic in SCALAR for b in blocks for i in b.instructions):
        # None in SSX Tricky. The scalar forms have no flush-to-zero macro: write one first.
        raise NotImplementedError(f"{name}: scalar SSE operations in a function that follows flush-to-zero")
    return follow


def report():
    """One line for each rsqrtps / rsqrtss of the title."""
    out = [f"flush-to-zero: {len({s[0] for s in sites if s[3]})} functions follow the mode, "
           f"{len(sites)} rsqrtps / rsqrtss in all"]
    for name, a, origins, follow in sorted(sites, key=lambda s: s[1]):
        out.append(f"   0x{a:08X} {name}: input from {' + '.join(origins) or 'zero'}"
                   f"{'' if follow else '  NOT FOLLOWED: look at it'}")
    return "\n".join(out)
