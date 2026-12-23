# xboxrecomp, as OpenTricky uses it

[xboxrecomp](https://github.com/sp00nznet/xboxrecomp) by sp00nznet is a static recompiler for original Xbox games, with the runtime
the translated code needs. OpenTricky is built on it. This folder is a copy of it, changed for *SSX Tricky*, without the parts it has no use for.

| Folder | What it is |
|---|---|
| `tools/xbe_parser`, `tools/disasm`, `tools/func_id`, `tools/recomp` | The recompiler: reads `default.xbe`, finds its functions and writes them in C. |
| `tools/audit` | Passes that correct the translated code, run in order by `port/tools/fork_regen.sh`. |
| `src/kernel`, `src/d3d`, `src/nv2a`, `src/apu`, `src/audio`, `src/input`, `src/platform` | The runtime: the Xbox's system, graphics, sound and controllers on a PC. |

To build the game, see [docs/building.md](../docs/building.md). To start a port of another game, use
[xboxrecomp's own repository](https://github.com/sp00nznet/xboxrecomp): its guides, templates and other tools are there.

## Licences

- xboxrecomp is under the MIT licence: [LICENSE](LICENSE).
- Parts of `src/nv2a/` and `src/apu/` are adapted from [xemu](https://xemu.app) and stay under LGPL-2.1-or-later
  ([LICENSE-LGPL-2.1.txt](LICENSE-LGPL-2.1.txt), see each file's header).
- `src/d3d/smaa/` (SMAA) and `src/nv2a/bcdec/` (bcdec) are MIT, with their own notices.
