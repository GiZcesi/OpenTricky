# Contributors

## OpenTricky

- **GiZcesi**: project lead of OpenTricky. Sets the goals (the original game first, then performance, then optional extras), decides what to fix and add, and tests every build on real PCs.
- **Archy (GlitcherOG)** and the [SSX-Library](https://github.com/GlitcherOG/SSX-Library) contributors (Erickson400, swax, 8bitgentleman): their research on SSX file formats was a reference for understanding the game's code and data (no code from it is included).
- [RmlUi](https://github.com/mikke89/RmlUi), [SDL](https://www.libsdl.org/) and [FreeType](https://freetype.org/): the launcher's interface, window, input and text (MIT, zlib, FreeType License).

## What it is built on

### sp00nznet: xboxrecomp

[xboxrecomp](https://github.com/sp00nznet/xboxrecomp) is the static recompiler and Xbox runtime this port is built on. It's MIT licensed and vendored in `xboxrecomp/` with changes for this port. The copy here started from its commit `32da238`. OpenTricky starts a new history, so see that repository for who wrote what.

### Third-party work used

- [xemu](https://xemu.app): `xboxrecomp/src/nv2a/nv2a_psh.c` is a port of its register-combiner shader generator, and parts of `xboxrecomp/src/nv2a/` and `xboxrecomp/src/apu/` are adapted from its GPU and audio emulation (LGPL-2.1-or-later, see each file's header). Its GPU emulation was the reference for the renderer.
- [SMAA](https://www.iryoku.com/smaa/) by Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro and Diego Gutierrez (MIT): `xboxrecomp/src/d3d/smaa/`.
- [Capstone](https://www.capstone-engine.org/) disassembly, and [Ghidra](https://ghidra-sre.org/) for reverse engineering.
