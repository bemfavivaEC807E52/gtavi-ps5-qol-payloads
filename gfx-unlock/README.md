# GTA VI Base PS5 graphics preset overrides

`gfx-unlock` targets the Base PS5 build of GTA VI **PPSA38500 v01.002.001**. The companion ELF waits for a new game process and edits the parsed Base preset on the game thread’s stack immediately before the engine applies it. The engine then updates its settings and render state in the stock order.

This build is ready for offline cross-audit. The supplied config uses `enabled=0` pending Base PS5 testing. Its staged choices are Medium reflections, High GI, High alpha shadows and High RT local shadows. The last setting needs particular attention because the engine allocates additional shadow targets alongside the existing raster targets. [Reverse-engineering evidence](REVERSE_ENGINEERING.md)

## Build and verify

From this directory, run the PowerShell build. Set `MSYS_BASH` and `PS5_PAYLOAD_SDK` for a different installation. The wrapper can also find the SDK and MSYS2 in the sibling `ps5-veyra-study` workspace.

```powershell
.\build.ps1
```

The build produces `build/gfx-unlock.elf`. A shell environment with the SDK and LLVM can run `bash ./build.sh` directly. The build script prints the ELF size and SHA-256.

```powershell
$facts = 'C:\Users\AIR\Documents\Codex\2026-12-04\ps5-chatgpt-conversation-6b0ebd2d-5314-83ea\work\mandy-head-mod\device-facts'
$ref = 'K:\ACC\mandy-face-ps5'
python .\scripts\verify_gfx_unlock.py --eboot "$facts\eboot-analysis.elf" `
  --coexistence-map "$ref\tmp_nitrous\coexistence_map.txt" `
  --vi-patch-xml "$ref\third_party\VI-Patch\src\PPSA38500.xml" `
  --capstone-path "$ref\tmp_outfit\outfit_py" --preset-xml .\_tmp_re\archive_work\presets.xml
```

`--preset-xml` adds a comparison against the extracted stock profile. The byte signatures, schema, compiled field table, shader selectors and overlap checks run independently of that file. The static verifier accepts a Python environment with Capstone installed in place of `--capstone-path`.

```powershell
python .\scripts\deploy_gfx_unlock.py --host 192.168.137.220 --dry-run
python .\scripts\rollback_gfx_unlock.py --host 192.168.137.220 --dry-run
```

The dry-runs validate local inputs and print the planned actions with zero network connections.

## Install and configure

The console-side test requires an existing `elfldr` environment authorized for the standard debugger operations `PT_ATTACH`, `PT_IO` and `PT_DETACH`. The ELF uses the resident companion lifecycle of the other game payloads. It uses a temporary debugger breakpoint so the preset edit occurs before the engine consumes it. The matching daemon `READY` event confirms config acceptance and singleton ownership. Gameplay application has separate telemetry.

For an authorized console session, run the deploy command without `--dry-run`. The script checks the ShadowMountPlus path and the daemon marker through web-file-mgr on port 8888, keeps a byte-exact config backup and SHA-256 manifest under `backups/`, verifies the new config and sends the ELF once to port 9021.

Edit a local copy of [config.txt](config.txt) and pass it as `--config` when deploying. With a resident daemon, edit `/data/gfx-unlock/config.txt` and launch the game again. A running title at daemon startup, a missed breakpoint window, or a change to enabled settings after apply requires a new game process. The initial apply window lasts up to 12 seconds after the breakpoint is armed.

| Setting | Shipped request | Base value |
| --- | --- | --- |
| `ReflectionQuality` | Medium | Low |
| `GlobalIlluminationQuality` | High | Medium |
| `AlphaShadowQuality` | High | Medium |
| `POMQuality`, `LightingQuality`, `AmbientLightingQuality`, `GrassShadows` | Stock | Medium |
| `RayTracedLocalShadows` | High | Off |
| `RayTracedDirectionalShadows`, `RayTracedLODLightShadows` | Off | Off |
| `DirectionalShadowQuality`, `LocalShadowQuality` | Stock | High |

Quality keys accept `Stock`, `Low`, `Medium`, `High` or the corresponding integers `0`, `1`, `2`. For RT local and directional shadows, engine value `0` disables the pass. The independent LOD key accepts `Stock` or `0` and `1`. BVH quality stays at the Base preset of High. Low-overhead candidates stay at Stock pending GPU measurements.

The engine treats RT local and raster local quality independently. The Pro profile authors raster local at Low while enabling RT local. A console comparison can isolate that allocation choice with `LocalShadowQuality=Low` and `RayTracedLocalShadows=High`. The supplied config preserves Base raster High when RT local is requested.

## Logs and rollback

`/data/gfx-unlock/payload.log` records the breakpoint address, exact field widths, stage addresses and before/after values. `APPLIED` means the daemon read the same field value from the engine owner through MDBG after the apply began. A missing owner readback is logged separately. GPU output and memory stability require console measurement.

Set `enabled=0` to keep the daemon resident and prevent future application. The rollback command can do this with `--disable-only`. If an override already reached a game process, close GTA VI so the process releases its applied preset and renderer resources. The daemon acknowledges disable fully after that process ends.

For a full rollback, close GTA VI and run the rollback command without `--dry-run`. It snapshots the existing config, sends `enabled=0` and `unhook_and_exit=1`, waits for the matching `EXIT COMPLETE` token and PID marker removal, and removes the config. Use `--restore-backup <path-to-manifest.json>` to restore the exact backed-up bytes instead. The payload log remains available. An acknowledgement timeout leaves the disabled config and backup in place for a retry.

## Open console validation

- Confirm debugger access, kickoff timing and a clean detach on the actual loader and firmware. Test both a new title launch and a daemon started during gameplay.
- Confirm owner values, shader selection and game stability on Base PS5. Measure the RT local allocation cost and check both allocation-failure paths in the logs.
- Measure POM, lighting, ambient lighting and grass independently before changing their defaults. Check the disabled and full rollback acknowledgements after an applied session.
- During the same gameplay validation, preserve the existing `1984x1116`, 40 FPS, 120 Hz and motion blur settings. Check Veyra DLSS super-resolution input and output sizes, actual 3× frame-generation output and the neural rendering contribution with all three active.

## Tools used

Built with MSYS2 Clang 23.1.6 and the local PS5 Payload SDK. Inspected ELF headers and symbols with LLVM readelf. Used Capstone 5.0.7 and headless IDA Pro 9.1 for instruction inspection, ViceViewerVI for RPF9 extraction and OpenRage 0.2.0 for the RBF0 conversion and round trip. Ran the Python 3.14.8 static verifier, a local staging transaction harness compiled by Clang, and a Python loopback HTTP and TCP mock for deployment and rollback.

Two builds with the SDK’s content-derived build ID produced the same 154,112-byte ELF. Its SHA-256 is `dff418ba458315e24330a3d05cee754dd46447e4abdb711e178f1c513a2fda71`. The config’s SHA-256 is `181200b3abad16f33f37820f3198fc5a16448c6dedeaa1a34918c88a2a671ecd`.

The static verifier checked 12 compiled descriptors, 44 Pro/PSSR reference instructions, five shader selectors and the full coexistence map. The staging harness exercised the delivered config, byte-width writes, rejection of divergent stock values and recovery from a simulated partial write. Seven loopback and offline transport cases covered overlay refusal, config version conflicts, fresh acknowledgements and byte-exact backup restoration. [Static verification output](_tmp_re/verify_gfx_unlock.log) · [Staging test output](_tmp_re/check_staging.log)
