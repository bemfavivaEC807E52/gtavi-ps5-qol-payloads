# GTA VI Base PS5 graphics preset overrides (`gfx-unlock`)

`gfx-unlock` targets the Base PS5 build of GTA VI **PPSA38500 v01.002.001**. The resident companion ELF installs a zero-`ptrace` `.text` cave trampoline on `ApplyGraphicsSettings` (`0x03F73560`) using direct-map `phys_rw` (matching `vi-patch` and `mandy-face-only`), editing the validated Base preset right before the engine applies it and keeping overrides intact across in-game re-apply calls.

This build uses `enabled=0` in the repository template pending Base PS5 validation. Its staged choices are **Medium reflections**, **High GI**, **High alpha shadows**, **High RT local shadows**, and **Low raster local shadows** (matching PS5 Pro's memory-saving pairing alongside `ps5-mvexport-auto`'s `-1 GiB` GPU pool). [Reverse-engineering evidence](REVERSE_ENGINEERING.md)

## Build and verify

From this directory, run the PowerShell build (`MSYS_BASH` and `PS5_PAYLOAD_SDK` default to the local MSYS2 and `ps5-veyra-study` SDK):

```powershell
.\build.ps1
```

The build assembles `src/cave_apply.S` (`0x08F6BAA0`, max 352 B), links `build/cave_apply.bin` + `build/cave_apply.h`, and compiles `build/gfx-unlock.elf` with `-std=gnu11 -O2 -Wall -Wextra -Werror -Wl,--build-id=sha1`.

```powershell
$facts = 'C:\Users\AIR\Documents\Codex\2026-12-04\ps5-chatgpt-conversation-6b0ebd2d-5314-83ea\work\mandy-head-mod\device-facts'
$ref = 'K:\ACC\mandy-face-ps5'
python .\scripts\verify_gfx_unlock.py --eboot "$facts\eboot-analysis.elf" `
  --coexistence-map "$ref\tmp_nitrous\coexistence_map.txt" `
  --vi-patch-xml "$ref\third_party\VI-Patch\src\PPSA38500.xml" `
  --capstone-path "$ref\tmp_outfit\outfit_py" --preset-xml .\_tmp_re\archive_work\presets.xml --require-disabled
```

Use `--config <path>` (without `--require-disabled`) to verify any custom or `enabled=1` deployment config.

```powershell
python .\scripts\deploy_gfx_unlock.py --host 192.168.137.220 --dry-run
python .\scripts\rollback_gfx_unlock.py --host 192.168.137.220 --dry-run
```

## Install and configure

1. Ensure `elfldr` (`:9021`) and `web-file-mgr` (`:8888`) are running on PS5. No `ptrace` debugger attachment or `SIGSTOP` is used, so it coexists cleanly with `vi-patch` (`120 Hz=1`, `40 FPS=1`), `ps5-mvexport` (`VGA3`), `mandy-face-only`, and `anywhere-outfit`.
2. Edit a local copy of [config.txt](config.txt) (set `enabled=1` when ready for live testing) and run `deploy_gfx_unlock.py --host 192.168.137.220 --config <path>`.
3. Launch (or restart) GTA VI. The daemon detects `PPSA38500` startup within ~20 ms, verifies all 7 signatures and `isPs5Pro==0 && BVH8==0`, writes the `.bss` table (`0x0E7C5910`) and `.text` cave (`0x08F6BAA0`), and atomically patches `0x03F73560` (8-byte aligned).

| Setting | Shipped request | Base stock |
| --- | --- | --- |
| `ReflectionQuality` | Medium | Low |
| `GlobalIlluminationQuality` | High | Medium |
| `AlphaShadowQuality` | High | Medium |
| `POMQuality`, `LightingQuality`, `AmbientLightingQuality`, `GrassShadows` | Stock | Medium |
| `RayTracedLocalShadows` | High | Off |
| `RayTracedDirectionalShadows`, `RayTracedLODLightShadows` | Off | Off |
| `DirectionalShadowQuality` | Stock | High |
| `LocalShadowQuality` | Low | High |

Quality keys accept `Stock`, `Low`, `Medium`, `High`, or `0`, `1`, `2`. For RT local/directional shadows, `0`/`Off` disables the pass. `RayTracedLODLightShadows` accepts `Stock`, `0`/`Off`, or `1`/`On`. `bvhQuality` stays at Base `High` and is read-guarded at runtime. `LocalShadowQuality` and `RayTracedLocalShadows` remain independently configurable.

## Logs, rollback, and stale-PID recovery

`/data/gfx-unlock/payload.log` records `ARMED_CAVE`, every staged before/after field from `.bss`, `APPLIED` owner readback values, periodic drift checks (every 5 s), and `HARDWARE isPs5Pro=0 BVH8=0`.

- **Disable while resident**: `python .\scripts\rollback_gfx_unlock.py --host 192.168.137.220 --disable-only`. Immediately sets `bss.enabled=0` and atomically restores the original 8-byte prologue at `0x03F73560`. Close GTA VI to release any boot-allocated render targets.
- **Full rollback**: Close GTA VI, then run `python .\scripts\rollback_gfx_unlock.py --host 192.168.137.220` (or `--restore-backup <manifest.json>`).
- **Stale `daemon.pid` recovery (after `SIGKILL` or PS5 reboot)**: Pass `--force-stale-pid` to `deploy_gfx_unlock.py` or `rollback_gfx_unlock.py` to remove an orphaned `/data/gfx-unlock/daemon.pid` cleanly.

## Open console validation

- Verify live `ARMED_CAVE`, `STAGED`, `APPLIED`, and `HARDWARE isPs5Pro=0 BVH8=0` in `/data/gfx-unlock/payload.log` on Base PS5 alongside `vi-patch` (`40 FPS=1`, `120 Hz=1`, `No Motion Blur=1`) and `ps5-mvexport` (`VGA3`).
- Confirm Base PS5 RT local shadow allocation stability (`LocalShadowQuality=Low` + `RayTracedLocalShadows=High`) with no `int 0x41` trap and no regression in `ps5-mvexport` (`desc_miss=0`, `corrupt` stable, `render=1984x1116`).
- Confirm Veyra 2.2.5 DLSS SR + NR + DLSS-G 3× output and frame pacing during gameplay.

## Tools used

- Build: MSYS2 Clang 23.1.6 (`clang`, `lld`, `llvm-objcopy`, `llvm-objdump`) + local PS5 Payload SDK (`prospero-clang`).
- Analysis & verification: Capstone 5.0.7, headless IDA Pro 9.1, ViceViewerVI, OpenRage 0.2.0, Python 3.14.8 static verifier (`scripts/verify_gfx_unlock.py`), host x86-64 cave execution harness, and Python loopback HTTP/TCP deploy+rollback test suite.
