# PPSA38500 v01.002.001 graphics preset analysis

The Base preset is `0xCAFED00D`. The Pro preset is `0xCAFEBABE`. They share the same graphics settings schema. Hardware capability and preset quality are separate inputs. The Base shader selectors choose the unsuffixed variants when the hardware BVH8 flag is zero. RT-local quality controls a separate allocation and graph path that can request additional memory on Base PS5.

This analysis is static. Base PS5 target allocation, graphics output, game stability and the installed loader’s debugger permissions remain console validation items. The delivered config stages the requested values with `enabled=0`.

## Input identity and archive evidence

Inputs are in `C:\Users\AIR\Documents\Codex\2026-12-04\ps5-chatgpt-conversation-6b0ebd2d-5314-83ea\work\mandy-head-mod\device-facts`. The local `param.json` identifies `PPSA38500` and `01.002.001`, required SDK version `0x0451000000000000`. The executable is x86-64.

| Input | Bytes | SHA-256 |
| --- | ---: | --- |
| `eboot-analysis.elf` | 195,233,998 | `3bda2e2c441e2a2e4415d0a7bc5b1a40b43d4f18d4b79d87cc1b8883f4dcb71f` |
| `common.rpf` | 58,591,712 | `b1ead8c4c5ae39a0d35be31470a413aff409ca5874c263f1a49530cab8b290c1` |
| `data.rpf` | 121,714,736 | `d568aef1a09e2d3a2c91e911cd50279c09ac3ffe3401565c5223792e7c06776c` |
| `coexistence_map.txt` | 15,201 | `018e878776eae585a8943126a773d8cafc057912868cc97fe9bf4ec72316d608` |
| VI-Patch `PPSA38500.xml` | | `ec5496f67ab6a324a2f0b207a49850d7bcf0171204137821f85a73dfff9e5d7e` |

The dump’s ELF section header offset `0x28D82AB8` points beyond its end. The executable segment maps `0x00000000..0x08F692DC` from file offset `0x4000`. The read-only segment starts at RVA `0x08F6C000` and offset `0x08F70000`. The verifier uses program headers and the file-backed dynamic relocation range. Runtime address is `0x400000 + RVA` for this build.

| Archive row | Stored asset | Hash | File offset | Stored / decoded bytes |
| --- | --- | --- | --- | ---: |
| `common.rpf` #5 | `data/graphics/graphics_definitions.meta` | `5c33030f6402b9dd` | `0x4D64E0` | 121,472 / 121,460 |
| `data.rpf` #447 | `data/settings/presets` | `821cb1bbe8362f84` | `0x5B67380` | 1,968 / 8,808 |

ViceViewerVI resolved the RPF9 table and decoded the entries using the supplied local executable. The preset entry has RBF0 codec 1 and the graphics definitions entry is stored XML. OpenRage 0.2.0 converted the preset to XML and round-tripped its RBF0 bytes. OpenRage’s RPF9 archive reader did not resolve this build’s RPF9 table with the available inputs. [Extraction script](_tmp_re/archive_work/extract-presets.ps1) · [Extraction output](_tmp_re/archive_work/archive-extraction.log)

| Exact extraction | SHA-256 |
| --- | --- |
| [presets.rbf0](_tmp_re/archive_work/presets.rbf0) | `15e1243dc0d55c46aa625a8bbcffda8f5f858038d339b16fd0b64b7f1c07ad63` |
| [presets.xml](_tmp_re/archive_work/presets.xml) | `30a08679388d9ce2c81a6029414a9681adafe73dc568d8f4f2bb79b27420ceca` |
| [graphics_definitions.meta](_tmp_re/archive_work/graphics_definitions.meta) | `c83b0e1c993cd671bb477829adea705f33212d9e3bdffef5b5123f42c7ea2c81` |

The preset contains five records and 67 distinct authored fields across `graphics` and `advancedGraphics`. The tables below list all of them. The common archive’s graphics definitions describe colors, alpha channels and dirt definitions. The engine schema registers 108 graphics members, including 41 that none of these five profiles assigns.

## Preset parser and publication timing

1. At `0x03F71EDE` the mode-dependent selection reads `[0x0E0E7650]`. It stores `0xCAFED00D` at `0x03F71F01` and `0xCAFEBABE` at `0x03F71EF5`. The boot apply path queries the hardware tier via `0x038E6AB0` at `0x03F72CF5`. It chooses the Pro key when the tier equals 3 and writes the selected key to the staged root at `0x03F72D10`.
2. `0x03F72010` decodes `platform:/data/settings/presets.pmt` and opens the preset collection. `0x03F720DF` passes `presets` to the node lookup. The code then resolves `key` at `0x03F7211B`, parses `0x%x` and stores key/node pairs at `0x03F72183/88`. `0x03F72D18 → 0x03F72DB0` finds the selected node and dispatches the reflection parser through the root descriptor at `0x0AB77AB0`. Its staged result stays at `rbp-0x6D0`.
3. `0x03F72D37` contains `E8 24 08 00 00`, calling `ApplyGraphicsSettings` at `0x03F73560(owner=rdi, settings=rsi, flag=edx)`. Alternate callers at `0x01751A26`, `0x06F77950` and `0x06F78188` enter the same function. Its 16-byte-aligned entry prologue is `55 48 89 E5 41 57 41 56` (`push rbp; mov rbp, rsp; push r15; push r14`). The daemon installs a zero-`ptrace` `.text` cave trampoline at `0x08F6BAA0` (346 B inside verified `FREE (ALL) 0x08F6BA9E..0x08F6BC00`), writes the 352-byte control/telemetry block at `.bss` `0x0E7C5910` (inside verified `FREE BSS 0x0E7C5908..0x0E7C6000`), and replaces `0x03F73560..0x03F73567` atomically with `E9 3B 85 FF 04 90 41 56` (`jmp 0x08F6BAA0; nop; push r14`).
4. `0x03F73C30` takes the destination `owner+0x808`. `0x03F73CE0 → 0x03F73070` copies the staged settings into it and later publishes `[0x0BED56EC]=1` at `0x03F73F18`. Because the hook sits on `0x03F73560` entry rather than a single-shot boot breakpoint, both the boot call (`0x03F72D37`) and all three alternate re-apply callers (`0x01751A26`, `0x06F77950`, `0x06F78188`) are intercepted without `PT_ATTACH`, `SIGSTOP`, or `INT3`.

The daemon raises debugger credentials (`AUTHID_DEBUGGER = 0x4800000000010003`, full caps) via `kernel_set_ucred_*` and uses direct-map `phys_rw` first (with `mdbg_copyin` fallback and read-back verification), matching `vi-patch` and `mandy-face-only` so it never collides with `vi-patch` `120 Hz` `SIGSTOP`/`SIGCONT` startup loops or `.text` vnode CoW state. Before arming, it verifies 7 read-only eboot signatures and `isPs5Pro==0 && BVH8==0 && APPLIED==0`. At runtime, the cave preserves all GPRs and `rflags`, verifies `magic=="GFXU"`, `enabled==1`, `field_count==12`, `isPs5Pro==0`, `BVH8==0`, canonical user pointers `[0x10000, 1<<47)`, vtable `0x0A3B20E8`, key `0xCAFED00D`, `bvhQuality==2`, and all 12 fields matching `stock` or `desired` (fail-closed Pass 1 before Pass 2 writes), then replays the displaced 6-byte prologue and jumps to `0x03F73566`. Unhooking clears `bss.enabled=0` first and atomically restores the original 8 bytes at `0x03F73560`. Boot-bound render-target allocations still require closing the game process to release.

### Field offsets

Dynamic relocations point to the member index table for each class. `0x0256B0E2..0x0256B0FC` takes the descriptor index and reads the destination offset from `registry+0x1A+4*index`. The stage root has `system` at `+0x410`. The system’s `graphics` block is at `+0x10` and `advancedGraphics` at `+0x90`. The root, system, graphics and advanced registries are at `0x0AB77AB0`, `0x0AB77E30`, `0x0AB75BD8` and `0x0AB77148`. The `0x010E` enum members occupy four bytes. The `0x0000` LOD switch occupies one byte.

| RAGE field | Block offset | Stage offset | Owner offset | Base / Pro |
| --- | ---: | ---: | ---: | --- |
| `ambientLightingQuality` | `+0x30` | `+0x450` | `+0xC58` | Medium / Medium |
| `directionalShadowQuality` | `+0x3C` | `+0x45C` | `+0xC64` | High / Low |
| `globalIlluminationQuality` | `+0x44` | `+0x464` | `+0xC6C` | Medium / High |
| `lightingQuality` | `+0x50` | `+0x470` | `+0xC78` | Medium / Medium |
| `localShadowQuality` | `+0x54` | `+0x474` | `+0xC7C` | High / Low |
| `reflectionQuality` | `+0x60` | `+0x480` | `+0xC88` | Low / Low |
| `bvhQuality` | `+0x14` | `+0x4B4` | `+0xCBC` | High / Ultra |
| `POMQuality` | `+0xA0` | `+0x540` | `+0xD48` | Medium / Medium |
| `rtDirectionalShadows` | `+0xA4` | `+0x544` | `+0xD4C` | omitted (0) / High |
| `rtLocalShadows` | `+0xA8` | `+0x548` | `+0xD50` | omitted (0) / High |
| `rtLODLightShadows` | `+0xAC` | `+0x54C` | `+0xD54` | omitted (false) / true |
| `rtDynamicShadows` | `+0xAD` | `+0x54D` | `+0xD55` | omitted / omitted |
| `shadowAlphaShadowQuality` | `+0xB8` | `+0x558` | `+0xD60` | Medium / High |
| `shadowGrassShadows` | `+0xC0` | `+0x560` | `+0xD68` | Medium / Medium |

The advanced settings constructor at `0x03E51D10` initializes the two RT enum dwords to zero at `0x03E51DDA` and the LOD byte at `0x03E51DD4`. The shared parser enum is `Low=0`, `Medium=1`, `High=2`, `Ultra=3`, `Custom=4` and `Special=5`. `0` is Off for RT shadow execution, even though the enum token is Low. The payload exposes the Low through High values and the separate LOD boolean. Reading `+0x4B4` guards Base BVH High. The LOD write stops one byte before `rtDynamicShadows`. [Raw descriptors](_tmp_re/archive_work/parser-schema.txt)

## Hardware path and shader selection

At `0x0851CA79` the renderer compares `[0x0E0E7650]` to 1. The branch at `0x0851CA80` skips `0x0851CA82`, the decoded direct setter of `[0x0E7C2180]=1`, when the comparison fails. The subsequent test at `0x0851CA8B` reads adjacent `0x0E7C217D`. This distinction matters when identifying the hardware feature gate.

Each resolver below loads the unsuffixed name into `RDI` and the corresponding `_bvh8` name into `RAX`. A `cmovne rdi, rax` selects the suffixed name only when `[0x0E7C2180]` is nonzero. Each pair then reaches shader resolver `0x03948FC0`. With the Base value of zero these paths use the RDNA 2/BVH4 family. The five selectors test the hardware byte independently of the configurable quality levels.

| Pass | Compare RVA | Conditional move RVA | Resolver call RVA |
| --- | ---: | ---: | ---: |
| `sr_tracing` | `0x063254FE` | `0x06325547` | `0x0632554D` |
| `indirect_diffuse_lighting` | `0x062FE632` | `0x062FE67B` | `0x062FE681` |
| `indirect_light_probes` | `0x02998352` | `0x02998359` | `0x02998362` |
| `shadowmask` | `0x03949B7C` | `0x03949B98` | `0x03949B9E` |
| `rtdirectionalshadows` | `0x0299DE76` | `0x0299DE8E` | `0x0299DE94` |

The verifier resolves all 44 stock hardware-byte instructions identified by the two VI-Patch XML blocks. The PSSR variant contains 22 displacement changes and the TAA variant extends that set by 22. All are outside the daemon’s write ranges. The same applies to the Trinity setter and all three Pro allocator sites. The runtime guard reads `isPs5Pro` and `BVH8` and requires both to be zero. [Shader disassembly](_tmp_re/selector_work/shader-selectors.txt) · [Protected sites](_tmp_re/selector_work/protected-sites.txt)

| Protected selector RVA | Stock allocation choice |
| --- | --- |
| `0x03E0FB69` | `0x2D80` / `0x3550` chunks |
| `0x041C587F` | Table `0x09D65710`, stride `0x50`, base sizes `0x320000000` / `0x36C000000` bytes (12.5 / 13.6875 GiB) |
| `0x063EF6AE` | `0x1F400000` / `0x2BC00000` bytes (500 / 700 MiB) |

## Quality branches and unresolved costs

- Reflection at `0x03F73F11..0x03F73F40` tests `owner+0xC88` above zero. It changes derived state at `0x0BED22D0`, sets the `0x0BED22B8` value from 128 to 256, sets `0x0BED22BC` from 7 to 8 and sets a dirty byte at `0x0BE848C0`. This branch uses the same settings for Medium and High. The Pro profile also ships Low.
- GI `0x02998C33 → 0x04248F00` selects from the table at `0x09DCA910` with a `0x100` stride and clamps to the range 0–3. The Medium and High rows share allocator inputs `+0xF0=16` and `+0xF8=5`. They differ at entries in `+0x60..0xAC` and `+0xC0`. This establishes the table and the input equality, with GPU cost still pending.
- Alpha shadow High is authored in the Pro record. The independent stage value and the Base-to-Pro increment are confirmed. The complete GPU cost remains open.
- POM High is a valid parser level. The five profiles each use Medium or Low. No high-cost or low-cost characterization can be made from those entries alone.
- Lighting `0x013225B0` observes a zero test, so Medium and High take the same branch there. Ambient is published to `0x0D0B548C` by `0x03F741D1/0x03F741D7`. Grass uses a zero comparison and updates the state at `0x0C08BB18` and a dirty flag at `0x0C08BB1C` after `0x03F741E9`. None of these observations measures the whole-frame cost of raising the setting.
- Other Base Medium settings include particle quality, subsurface scattering, volumetric lighting and raymarch, scattering volumes, imposter quality, terrain quality and shadows, texture streaming, timecycle, tree quality and weapon texture ceilings. The full preset inventory gives the values. The archive evidence does not identify another confirmed low-overhead default increase.

### RT local and raster shadow interaction

The boot chain `0x064D7E29 → 0x029A0DF0 → 0x041BC090` prepares the shadow graph. `0x041BC60B` reads root `+0x474` for raster local quality and `0x041BC618` reads `+0x548` for RT local. `0x0642E640` maps raster levels 0, 1, 2 and 3 to size inputs 384, 512, 512 and 1024. `0x041BC625` calls `0x01BC8CF0` with the raster-derived size and a boolean derived from the RT-local enum. In that path both nonzero RT quality levels enable the same allocation branch.

The allocator creates raster groups first. `0x01BC8E92/95` then branches into four extra RT groups at `0x01BC9383`, `0x01BC93AA`, `0x01BC93D4` and `0x01BC93FC`. Lowering the raster setting reduces its own allocation. The RT flag itself leaves the requested raster size independent. The Pro profile explicitly sets raster local to Low.

On raster allocation failure, `0x041BC63A..0x041BC649` retries with a reduced effective tier. The exhausted path at `0x041BC638` executes `int 0x41`. The RT allocator has a second conditional `int 0x41` path at `0x0642E5B9` following the failed result and allocator mode checks at `0x0642DE4E/53`. These are allocation paths on shared code. Hardware shader selection alone cannot establish Base PS5 allocation success.

The shadow setup sets graph flags at `0x041BC69D/0x041BC6A3/0x041BC6A9` and calls the resource path `0x0642EF70` from `0x041BC6AF`. `0x036A7AFC..0x036A7B13` branches through those flags to `0x063D4560`, which reads the cached `shadowmask` resource at `0x063D461A`. `0x02F2FAE2..0x02F2FB12` also ORs the RT-local and RT-directional inputs into shared flags. The LOD boolean’s individual render consumer remains unverified. [Allocation and retry](_tmp_re/selector_work/shadow-allocation.txt) · [RT failure branch](_tmp_re/selector_work/shadow-rebuild-and-extra-targets.txt) · [Graph path](_tmp_re/selector_work/shadow-boot-and-graph.txt)

## Write footprint and verification

The write footprint consists of three verified, non-overlapping ranges:
1. **Hook site**: `0x03F73560..0x03F73568` (8-byte aligned atomic jump `E9 3B 85 FF 04 90 41 56` → `0x08F6BAA0`).
2. **`.text` cave**: `0x08F6BAA0..0x08F6BBFA` (346 B inside verified `FREE (ALL)` gap `0x08F6BA9E..0x08F6BC00`, 354 B).
3. **`.bss` control/telemetry block**: `0x0E7C5910..0x0E7C5A70` (352 B inside verified `FREE BSS` gap `0x0E7C5908..0x0E7C6000`, 1784 B).
4. **Settings struct writes (in-process via cave)**: at most 45 whitelisted bytes inside the validated `CSettings` object passed in `RSI`.

`scripts/verify_gfx_unlock.py` checks all three ranges for zero overlap against 132 active `coexistence_map.txt` rows (every `MUST_COEXIST`, `VIPATCH_MOD`, `VIPATCH_PR177`, `ZHCN_CHEAT`, and `.bss` entry), 147 VI-Patch XML writes, all 44 Pro/PSSR RIP references, the Trinity BVH8 setter (`0x0851CA79`), and all three Pro allocator sites (`0x03E0FB69`, `0x041C587F`, `0x063EF6AE`). It also disassembles `g_gfx_cave_code` directly from the compiled ELF, verifies zero `ptrace` references, and checks all 12 compiled field descriptors against the ELF reflection schema and `presets.xml`.

Note on RT local shadow memory pairing: `0x0642E640` maps raster `LocalShadowQuality` `Low=384`, `Medium/High=512`, `Ultra=1024`, while `0x0642E5B9` has an unretried `int 0x41` trap on RT shadow allocation failure. Because Base PS5 has 12.5 GiB (minus 1 GiB from `ps5-mvexport-auto` → ~11.5 GiB effective vs PS5 Pro's 13.6875 GiB), `config.txt` ships `LocalShadowQuality=Low` alongside `RayTracedLocalShadows=High` (matching Rockstar's PS5 Pro preset and saving ~44% raster local shadow map area) while keeping the two keys independent.

Use the verification command in [README.md](README.md) to reproduce the comparisons. [Static verification output](_tmp_re/verify_gfx_unlock.log) · [Preset call disassembly](_tmp_re/preset_context.disasm.txt) · [Apply dispatch disassembly](_tmp_re/preset_apply_full.disasm.txt)

LLVM readelf used the `SHT_DYNAMIC` fallback for the SDK’s `PT_DYNAMIC` size, as it did for the existing Mandy companion ELF. The verifier read the program headers and ELF relocation entries directly. Hex-Rays showed unresolved jumps in the partial IDA database, so the address and field assignments above use Capstone disassembly and original ELF relocations.

## Complete shipped preset matrix

Rows use the exact XML field names. `—` denotes an omitted value in that preset.
The table records shipped values and cannot establish the complete enum domain or rendering cost.

| Preset key | `videoCardDescription` |
| --- | --- |
| `0xCAFED00D` | PlayStation5 |
| `0xDEADBEEF` | Xbox Series S |
| `0xBEEFBABE` | Xbox Series X |
| `0xCAFEBABE` | PlayStation5 Pro |
| `0x7C3F7B63` | SafeMode |

### `graphics` (16 fields)

| Field | PlayStation5 | Xbox Series S | Xbox Series X | PlayStation5 Pro | SafeMode | Values in these records |
| --- | --- | --- | --- | --- | --- | --- |
| `ambientLightingQuality` | Medium | Medium | Medium | Medium | Low | Low, Medium |
| `directionalShadowQuality` | High | Medium | High | Low | Low | High, Low, Medium |
| `fsrQuality` | 2 | 0 | 2 | 2 | — | 0, 2 |
| `globalIlluminationQuality` | Medium | Medium | Medium | High | — | High, Medium |
| `hairQuality` | High | Medium | High | High | Low | High, Low, Medium |
| `lightingQuality` | Medium | Medium | Medium | Medium | Low | Low, Medium |
| `localShadowQuality` | High | Low | High | Low | Low | High, Low |
| `mirrorQuality` | High | High | High | High | Low | High, Low |
| `particleQuality` | Medium | Medium | Medium | Medium | Low | Low, Medium |
| `reflectionQuality` | Low | Low | Low | Low | Low | Low |
| `subsurfaceScatterQuality` | Medium | Medium | Medium | Medium | — | Medium |
| `taa` | High | High | High | High | Medium | High, Medium |
| `tessellation` | High | Low | High | High | Low | High, Low |
| `textureQuality` | High | Medium | High | High | Low | High, Low, Medium |
| `volumetricsQuality` | Custom | Custom | Custom | Custom | Custom | Custom |
| `waterQuality` | Custom | Custom | Custom | Custom | Custom | Custom |

### `advancedGraphics` (51 fields)

| Field | PlayStation5 | Xbox Series S | Xbox Series X | PlayStation5 Pro | SafeMode | Values in these records |
| --- | --- | --- | --- | --- | --- | --- |
| `asyncComputeEnabled` | true | true | true | true | false | false, true |
| `bvhQuality` | High | Low | High | Ultra | Low | High, Low, Ultra |
| `damageModelsEnabled` | — | — | — | — | false | false |
| `decalQuality` | — | — | — | — | Low | Low |
| `decorationResolutionShift` | 0 | 1 | 0 | 0 | 1 | 0, 1 |
| `deepsurfaceQuality` | High | High | High | High | Low | High, Low |
| `directionalScreenSpaceShadowQuality` | 0.0 | 0.0 | 0.0 | 0.0 | — | 0.0 |
| `grassLod` | — | 0.8 | — | — | 0.5 | 0.5, 0.8 |
| `hairGpuMemoryBudget` | High | Low | High | High | Low | High, Low |
| `hairSimulationQuality` | High | Low | High | High | Low | High, Low |
| `imposterQuality` | Medium | Low | Medium | Medium | Low | Low, Medium |
| `lodScale` | 1.0 | 1.0 | 1.0 | 1.0 | 0.75 | 0.75, 1.0 |
| `manualMipBias` | — | -1.5 | — | — | — | -1.5 |
| `motionBlur` | — | — | — | — | false | false |
| `motionBlurLimit` | 16.0 | 16.0 | 16.0 | 16.0 | 16.0 | 16.0 |
| `motionBlurScale` | — | — | — | 1.5 | — | 1.5 |
| `particleLightingQuality` | High | Low | High | High | Low | High, Low |
| `POMQuality` | Medium | Medium | Medium | Medium | Low | Low, Medium |
| `rtDirectionalShadows` | — | — | — | High | — | High |
| `rtLocalShadows` | — | — | — | High | — | High |
| `rtLODLightShadows` | — | — | — | true | — | true |
| `scatteringVolumeQuality` | Medium | Medium | Medium | Medium | Low | Low, Medium |
| `shadowAlphaShadowQuality` | Medium | Low | Medium | High | Low | High, Low, Medium |
| `shadowAlphaTintedShadows` | true | false | true | true | false | false, true |
| `shadowGrassShadows` | Medium | Low | Medium | Medium | Low | Low, Medium |
| `shadowParticleShadows` | true | true | true | true | false | false, true |
| `shadowSoftShadows` | High | High | High | High | Low | High, Low |
| `sharpenEnabled` | true | true | true | true | — | true |
| `ssroSampleCount` | 2 | 2 | 2 | 2 | 2 | 2 |
| `terrainQuality` | Medium | Low | Medium | Medium | Low | Low, Medium |
| `terrainShadowQuality` | Medium | Medium | Medium | Medium | Low | Low, Medium |
| `textureStreamingQuality` | Medium | Low | Medium | Medium | Low | Low, Medium |
| `timecycleQuality` | Medium | Low | Medium | Medium | Low | Low, Medium |
| `transferQueuesEnabled` | true | true | true | true | false | false, true |
| `treeQuality` | Medium | Low | Medium | Medium | Low | Low, Medium |
| `treeTessellationEnabled` | false | false | false | false | false | false |
| `vehicleHDCount` | 2 | 0 | 2 | 2 | 0 | 0, 2 |
| `vehicleMaxTextureQuality` | Ultra | Medium | Ultra | Ultra | Medium | Medium, Ultra |
| `volumetricsLightingQuality` | Medium | Low | Medium | Medium | Low | Low, Medium |
| `volumetricsRaymarchQuality` | Medium | Medium | Medium | Medium | Low | Low, Medium |
| `volumetricsRaymarchResolutionUnclamped` | false | false | false | false | false | false |
| `vrsEnabled` | false | false | false | false | — | false |
| `waterLightingQuality` | High | High | High | High | Low | High, Low |
| `waterReflectionResX` | 512 | 512 | 512 | 512 | — | 512 |
| `waterReflectionResY` | 256 | 256 | 256 | 256 | — | 256 |
| `waterReflectionSSR` | true | true | true | true | false | false, true |
| `waterSimulationQuality` | High | Medium | High | High | Low | High, Low, Medium |
| `waterSurfaceWaveSimQuality` | High | Medium | High | High | Medium | High, Medium |
| `waterTessellationQuality` | — | Low | — | — | Low | Low |
| `weaponMaxTextureQuality` | Medium | Low | Medium | Medium | Low | Low, Medium |
| `worldHeightShadowQuality` | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 | 0.0 |

### `common.rpf` graphics definitions

The root `<CGraphicsDefinitionsData>` declares the groups below.

| Group | Rows | Entry attributes |
| --- | ---: | --- |
| `CannedColors` | 44 | `key` (44), `w` (44), `x` (44), `y` (44), `z` (44) |
| `AlphaChannels` | 7 | `key` (7), `value` (20) |
| `DirtDefinitions` | 24 | `key` (24), `value` (912) |
| `VehDirtDefinitions` | 1 | `key` (1), `value` (169) |
| `VehDirtControls` | 5 | `key` (5), `value` (60) |
| `VehSpawnIntensities` | 31 | `key` (31), `value` (961) |
| `PropDirtDefinitions` | 9 | `key` (9) |

## Complete graphics parser schema

Source is the ELF registration relocations and the type and property labels recovered from `eboot-analysis.elf`.
Base and Pro values come from the independently extracted `data/settings/presets` RBF0.
A dash indicates the XML omits the field. The constructor can still set a default.

### `rage__fwGraphicsSettings`

| Member | Hash | Offset within struct | Serialized type | Base | Pro |
| --- | --- | ---: | --- | --- | --- |
| `hdr` | `0xE65683E1` | `+0xC` | `0x0000` | — | — |
| `hdrIntensity` | `0x374DA11D` | `+0x10` | `0x0006` | — | — |
| `hdrPeakBrightnessUIDefaultNits` | `0xA71E6C3F` | `+0x14` | `0x0006` | — | — |
| `hdrPeakBrightnessGameDefaultNits` | `0x742B9024` | `+0x18` | `0x0006` | — | — |
| `hdrPeakBrightnessManuallyChanged` | `0xAA482BDF` | `+0x1C` | `0x0000` | — | — |
| `hdrPeakBrightness` | `0xC6D21CBA` | `+0x20` | `0x0006` | — | — |
| `hdrBlackLevels` | `0x1E69F8C2` | `+0x24` | `0x0006` | — | — |
| `hdrFilmicMode` | `0x781C1BB9` | `+0x28` | `0x0000` | — | — |
| `gamma` | `0x606AE898` | `+0x2C` | `0x0006` | — | — |
| `ambientLightingQuality` | `0x1D63B691` | `+0x30` | `0x010E` | Medium | Medium |
| `anisotropicFiltering` | `0xC46AB757` | `+0x34` | `0x0006` | — | — |
| `desiredFPS` | `0x64C0D88E` | `+0x38` | `0x0006` | — | — |
| `directionalShadowQuality` | `0x2ACED5F9` | `+0x3C` | `0x010E` | High | Low |
| `fsrQuality` | `0x7CEFDA56` | `+0x40` | `0x0006` | 2 | 2 |
| `globalIlluminationQuality` | `0x088B16FA` | `+0x44` | `0x010E` | Medium | High |
| `graphicsQualityPreset` | `0x6FA300DC` | `+0x48` | `0x0007` | — | — |
| `hairQuality` | `0xA00C8E0E` | `+0x4C` | `0x010E` | High | High |
| `lightingQuality` | `0xA783E57D` | `+0x50` | `0x010E` | Medium | Medium |
| `localShadowQuality` | `0x82FBA7F0` | `+0x54` | `0x010E` | High | Low |
| `mirrorQuality` | `0xAEB52773` | `+0x58` | `0x010E` | High | High |
| `particleQuality` | `0x07E09260` | `+0x5C` | `0x010E` | Medium | Medium |
| `reflectionQuality` | `0xE8ED5F16` | `+0x60` | `0x010E` | Low | Low |
| `subsurfaceScatterQuality` | `0x76E4A5A4` | `+0x64` | `0x010E` | Medium | Medium |
| `taa` | `0x186DD95B` | `+0x68` | `0x010E` | High | High |
| `tessellation` | `0x36E524DB` | `+0x6C` | `0x010E` | High | High |
| `textureQuality` | `0x8605863E` | `+0x70` | `0x010E` | High | High |
| `volumetricsQuality` | `0x9FA6FD24` | `+0x74` | `0x010E` | Custom | Custom |
| `waterQuality` | `0xFBBA0E4B` | `+0x78` | `0x010E` | Custom | Custom |

### `rage__fwAdvancedGraphicsSettings`

| Member | Hash | Offset within struct | Serialized type | Base | Pro |
| --- | --- | ---: | --- | --- | --- |
| `asyncComputeEnabled` | `0x2FCE5D4F` | `+0xC` | `0x0000` | true | true |
| `alphaTransmission` | `0xCE1EB1E5` | `+0x10` | `0x010E` | — | — |
| `bvhQuality` | `0x630804F1` | `+0x14` | `0x010E` | High | Ultra |
| `damageModelsEnabled` | `0x05524475` | `+0x18` | `0x0000` | — | — |
| `decalQuality` | `0xA35876D3` | `+0x1C` | `0x010E` | — | — |
| `decorationResolutionShift` | `0xAC8EDF97` | `+0x20` | `0x0005` | 0 | 0 |
| `deepsurfaceQuality` | `0xC2DA44E4` | `+0x24` | `0x010E` | High | High |
| `directionalScreenSpaceShadowQuality` | `0x7AFF09DC` | `+0x28` | `0x0007` | 0.0 | 0.0 |
| `fsrSharpen` | `0x60AA515D` | `+0x2C` | `0x0007` | — | — |
| `furDisplayQuality` | `0x7F0DBEE6` | `+0x30` | `0x010E` | — | — |
| `grassLod` | `0xE19D3DA4` | `+0x34` | `0x0007` | — | — |
| `hairGpuMemoryBudget` | `0x04068FA6` | `+0x38` | `0x010E` | High | High |
| `hairSimulationQuality` | `0x29B7A96C` | `+0x3C` | `0x010E` | High | High |
| `lodScale` | `0x7EACF84B` | `+0x40` | `0x0007` | 1.0 | 1.0 |
| `texLodScale_Global` | `0x0DDBCA1A` | `+0x44` | `0x0007` | — | — |
| `texLodScale_Mat_High` | `0x4704EBE7` | `+0x48` | `0x0007` | — | — |
| `texLodScale_Mat_Med` | `0xC16B86BB` | `+0x4C` | `0x0007` | — | — |
| `texLodScale_Mat_Low` | `0xC5F86125` | `+0x50` | `0x0007` | — | — |
| `texLodScale_Buildings` | `0x88776D5B` | `+0x54` | `0x0007` | — | — |
| `texLodScale_Objects` | `0x9FF52FCB` | `+0x58` | `0x0007` | — | — |
| `texLodScale_HD` | `0xD1EFEAA1` | `+0x5C` | `0x0007` | — | — |
| `texLodScale_OrphanHD` | `0x2F3AE89A` | `+0x60` | `0x0007` | — | — |
| `texLodScale_LOD` | `0x3CDBE783` | `+0x64` | `0x0007` | — | — |
| `texLodScale_SLOD1` | `0xA7299373` | `+0x68` | `0x0007` | — | — |
| `texLodScale_SLOD2` | `0x1C7C7E17` | `+0x6C` | `0x0007` | — | — |
| `texLodScale_SLOD3` | `0x0A3CD998` | `+0x70` | `0x0007` | — | — |
| `texLodScale_SLOD4` | `0x792DB76C` | `+0x74` | `0x0007` | — | — |
| `smallCullThreshold` | `0x9FDE7360` | `+0x78` | `0x0007` | — | — |
| `maxTexUpgradesPerFrame` | `0xF8C7FBF1` | `+0x7C` | `0x0005` | — | — |
| `textureStreamingQuality` | `0xF4E93D4C` | `+0x80` | `0x010E` | Medium | Medium |
| `lensFlaresScreenResDivExponent` | `0x0AF3377D` | `+0x84` | `0x0005` | — | — |
| `motionBlur` | `0x7D932E4B` | `+0x88` | `0x0000` | — | — |
| `motionBlurLimit` | `0x263D396E` | `+0x8C` | `0x0007` | 16.0 | 16.0 |
| `motionBlurScale` | `0x0A51158E` | `+0x90` | `0x0007` | — | 1.5 |
| `particleLightingQuality` | `0xC42D85EF` | `+0x94` | `0x010E` | High | High |
| `pedMaxTextureQuality` | `0xA8D2E681` | `+0x98` | `0x010E` | — | — |
| `pedPropMaxTextureQuality` | `0xB44951E0` | `+0x9C` | `0x010E` | — | — |
| `POMQuality` | `0xAA0A86F2` | `+0xA0` | `0x010E` | Medium | Medium |
| `rtDirectionalShadows` | `0x8705A3E2` | `+0xA4` | `0x010E` | — | High |
| `rtLocalShadows` | `0xDBFCD010` | `+0xA8` | `0x010E` | — | High |
| `rtLODLightShadows` | `0x513D0A6C` | `+0xAC` | `0x0000` | — | true |
| `rtDynamicShadows` | `0xF8D9E6C0` | `+0xAD` | `0x0000` | — | — |
| `scalingMode` | `0x56D25A85` | `+0xB0` | `0x010E` | — | — |
| `scatteringVolumeQuality` | `0x909D3A13` | `+0xB4` | `0x010E` | Medium | Medium |
| `shadowAlphaShadowQuality` | `0x007DB903` | `+0xB8` | `0x010E` | Medium | High |
| `shadowAlphaTintedShadows` | `0xECF5F31E` | `+0xBC` | `0x0000` | true | true |
| `shadowGrassShadows` | `0x6DD58BC1` | `+0xC0` | `0x010E` | Medium | Medium |
| `shadowLongShadows` | `0xE565CABB` | `+0xC4` | `0x0000` | — | — |
| `shadowParticleShadows` | `0x8128BD6F` | `+0xC5` | `0x0000` | true | true |
| `shadowSoftShadows` | `0x335F99CF` | `+0xC8` | `0x010E` | High | High |
| `sharpenEnabled` | `0x9F9065EE` | `+0xCC` | `0x0000` | true | true |
| `sharpenIntensity` | `0xBFA89537` | `+0xD0` | `0x0007` | — | — |
| `ssroSampleCount` | `0x5463499D` | `+0xD4` | `0x0005` | 2 | 2 |
| `terrainQuality` | `0xDCFD7006` | `+0xD8` | `0x010E` | Medium | Medium |
| `terrainShadowQuality` | `0xE807892F` | `+0xDC` | `0x010E` | Medium | Medium |
| `transferQueuesEnabled` | `0x53AE4AF3` | `+0xE0` | `0x0000` | true | true |
| `treeQuality` | `0x765CFFC8` | `+0xE4` | `0x010E` | Medium | Medium |
| `treeTessellationEnabled` | `0x0DB52C49` | `+0xE8` | `0x0000` | false | false |
| `imposterQuality` | `0x6CBA1E7F` | `+0xEC` | `0x010E` | Medium | Medium |
| `vehicleLodBias` | `0x925BAED0` | `+0xF0` | `0x0007` | — | — |
| `vehicleMaxTextureQuality` | `0x9BA9F5BD` | `+0xF4` | `0x010E` | Ultra | Ultra |
| `vehicleHDCount` | `0xEB93B34F` | `+0xF8` | `0x0005` | 2 | 2 |
| `volumetricsLightingQuality` | `0x3D10726F` | `+0xFC` | `0x010E` | Medium | Medium |
| `volumetricsRaymarchQuality` | `0xA7B422A1` | `+0x100` | `0x010E` | Medium | Medium |
| `volumetricsRaymarchResolutionUnclamped` | `0x8AC89895` | `+0x104` | `0x0000` | false | false |
| `waterLightingQuality` | `0x8BCF9DA6` | `+0x108` | `0x010E` | High | High |
| `waterReflectionResX` | `0xE63A6729` | `+0x10C` | `0x0005` | 512 | 512 |
| `waterReflectionResY` | `0xE0715B97` | `+0x110` | `0x0005` | 256 | 256 |
| `waterReflectionSSR` | `0x31409A4F` | `+0x114` | `0x0000` | true | true |
| `waterReflectionQuality` | `0x9F9F7544` | `+0x118` | `0x010E` | — | — |
| `waterRefractionQuality` | `0x0726D16D` | `+0x11C` | `0x010E` | — | — |
| `waterSimulationQuality` | `0x1006514A` | `+0x120` | `0x010E` | High | High |
| `waterSurfaceWaveSimQuality` | `0x830EE97F` | `+0x124` | `0x010E` | High | High |
| `waterTessellationQuality` | `0x3F4D345E` | `+0x128` | `0x010E` | — | — |
| `weaponMaxTextureQuality` | `0xFDA664E0` | `+0x12C` | `0x010E` | Medium | Medium |
| `worldHeightShadowQuality` | `0xF41AA961` | `+0x130` | `0x0007` | 0.0 | 0.0 |
| `mapMSAA` | `0xE7782A0F` | `+0x134` | `0x0000` | — | — |
| `vrsEnabled` | `0xF9700874` | `+0x135` | `0x0000` | false | false |
| `timecycleQuality` | `0x3B0AA836` | `+0x138` | `0x010E` | Medium | Medium |
| `manualMipBias` | `0xC0173716` | `+0x13C` | `0x0007` | — | — |

### Shared graphics quality enum

The wrapper at RVA `0x0AB74CD0` references the value table at `0x09EA0260` and label pointers at `0x09ED9300`.

| Label | Value | Hash | Encoded label RVA |
| --- | ---: | --- | --- |
| `Low` | 0 | `0x0AD868C9` | `0x09EA1CFC` |
| `Medium` | 1 | `0x07389E6D` | `0x09EA1D01` |
| `High` | 2 | `0xFC314AF3` | `0x09EA1D09` |
| `Ultra` | 3 | `0xC1A99B04` | `0x09EA1D0F` |
| `Custom` | 4 | `0x3A2EED8B` | `0x09EA1D16` |
| `Special` | 5 | `0xC2E5D217` | `0x09EA1D1E` |
