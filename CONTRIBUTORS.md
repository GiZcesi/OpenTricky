# Contributors

OpenTricky continues [SSX Tricky PC](https://github.com/MatiasRiveraC/SSX-Tricky-PC). The people who made SSX Tricky PC are listed after the OpenTricky section.

## OpenTricky

- **GiZcesi**: project lead of OpenTricky. Sets the goals (the original game first, then performance, then optional extras), decides what to fix and add, and tests every build on real PCs.
- **Archy (GlitcherOG)** and the [SSX-Library](https://github.com/GlitcherOG/SSX-Library) contributors (Erickson400, swax, 8bitgentleman): their research on SSX file formats was a reference for understanding the game's code and data (no code from it is included).
- **[DevCrashDay](https://github.com/DevCrashDay)** and the OpenTrickyNX contributors: the Nintendo Switch platform layer (devkitA64/libnx, SDL2, OpenGL and Vulkan NVK, the libnx clock/exception handling), merged forward onto OpenTricky 0.1.6 here. OpenTrickyNX keeps its own GPL-3.0-only history and credit.

## SSX Tricky PC

### MatiasRiveraC: project lead

- Started and directs the port.
- Decides what the port should do: the launcher, the display and graphics options, the controls, and what to fix next.
- Tests every build and plays it on their own PC, against the original running on xemu.

### sp00nznet: xboxrecomp

[xboxrecomp](https://github.com/sp00nznet/xboxrecomp) is the static recompiler and Xbox runtime this port is built on. It's MIT licensed and vendored in `xboxrecomp/` with changes for this port. SSX Tricky PC kept its commit history (up to upstream commit `32da238`); OpenTricky starts a new history, so see the two upstream repositories for who wrote what.

### Third-party work used

- [xemu](https://xemu.app): `xboxrecomp/src/nv2a/nv2a_psh.c` is a port of its register-combiner shader generator, and parts of `xboxrecomp/src/nv2a/` and `xboxrecomp/src/apu/` are adapted from its GPU and audio emulation (LGPL-2.1-or-later, see each file's header). Its GPU emulation was the reference for the renderer.
- [SMAA](https://www.iryoku.com/smaa/) by Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro and Diego Gutierrez (MIT): `xboxrecomp/src/d3d/smaa/`.
- [Capstone](https://www.capstone-engine.org/) disassembly, and [Ghidra](https://ghidra-sre.org/) for reverse engineering.
