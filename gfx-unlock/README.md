# GTA VI Base PS5 Graphics Preset Overrides (`gfx-unlock`)

> **中文** | **[English](#english)**

适用于标准版 PS5（Base PS5）**Grand Theft Auto VI（`PPSA38500` `v01.002.001`）** 的独立常驻画质解锁伴随插件（`.elf`）。

本插件采用**零 `ptrace` / 零 `INT3` 的 `.text` 代码洞跳板**（与 `vi-patch`、`mandy-face-only` 一致，通过 `phys_rw` 写入），在引擎调用 `ApplyGraphicsSettings`（`0x03F73560`）前对经过校验的 Base PS5 预设（`0xCAFED00D`）执行逐项覆盖，并保持在游戏后续重应用设置调用中不回漂；**严禁触碰 PSSR、PS5 Pro 硬件 BVH8 标记、Pro 内存池或 BVH Ultra**，对游戏本体文件零修改、不污染存档、支持随时禁用与一键还原。

- 详细逆向与内存布局证据见 [REVERSE_ENGINEERING.md](REVERSE_ENGINEERING.md)。

---

## 默认预设（Base PS5 实机已验证）

默认 [config.txt](config.txt) 开启以下经 Base PS5 实机验证稳定运行的画质升级（搭配 `1984×1116` 40 FPS 渲染模式实测中位 `39.94 fps`）：

| 设置项 | 默认发布预设 | Base PS5 原版 | 说明 |
| --- | :---: | :---: | --- |
| `ReflectionQuality` | **Medium** | Low | 提升反射质量（第一梯队） |
| `GlobalIlluminationQuality` | **High** | Medium | 提升 RTGI 全局光照（第一梯队） |
| `AlphaShadowQuality` | **High** | Medium | 提升植被/透明材质阴影（第一梯队） |
| `RayTracedLocalShadows` | **High** | Off | 开启高档光追局部阴影（硬锁 `BVH8=0` 标准管线） |
| `LocalShadowQuality` | **Low** | High | 参考 PS5 Pro 配对将传统光栅局部阴影降至 Low（384），为光追局部阴影缓冲留出显存余量（与上一项独立可调） |
| `POMQuality` / `LightingQuality` / `AmbientLightingQuality` / `GrassShadows` | Stock | Medium | 保持原版，可按需在 `config.txt` 单独改 `High` |
| `DirectionalShadowQuality` | Stock | High | 保持原版 |
| `RayTracedDirectionalShadows` / `RayTracedLODLightShadows` | Off (`0`) | Off (`0`) | 默认关闭，可按需在 `config.txt` 单独开启测试 |

- 画质档位支持：`Stock`、`Low`/`0`、`Medium`/`1`、`High`/`2`（光追局部/方向阴影 `0`/`Off` 为关闭；`RayTracedLODLightShadows` 支持 `Stock`、`0`/`Off`、`1`/`On`）。
- `bvhQuality` 运行时受只读保护，始终维持 Base `High`（`2`），防止触及 BVH Ultra。

## 快速安装与使用

### 方式 A：直接下载发行版（推荐）
1. 从本仓库独立发行版 **[`gfx-unlock-v1.0.1`](https://github.com/bemfavivaEC807E52/gtavi-ps5-qol-payloads/releases/tag/gfx-unlock-v1.0.1)** 下载 `gfx-unlock.elf` 和 `config.txt`。
2. 将 `config.txt` 复制到 PS5 的 `/data/gfx-unlock/config.txt`（可按需修改各画质项）。
3. 将 `gfx-unlock.elf` 通过 `elfldr`（`<PS5_IP>:9021`）发送到 PS5（或放入 `/data/pldmgr/payloads/local/gfx-unlock/` 启动）。
4. **启动（或重启）GTA VI**。守护进程会在启动后自动检测 `PPSA38500`、校验 7 处签名与 `isPs5Pro==0 && BVH8==0`，安装代码洞并在游戏启动加载预设时生效（`ApplyGraphicsSettings` 仅在启动与重应用设置时生效，若游戏已在运行中，重启游戏即可生效）。

### 方式 B：使用配套部署与回滚脚本（需 PS5 开启 `elfldr :9021` 与 `web-file-mgr :8888`）
```powershell
# 预演检查（不写 PS5）
python .\scripts\deploy_gfx_unlock.py --host <PS5_IP> --dry-run

# 部署并自动备份远端已有配置
python .\scripts\deploy_gfx_unlock.py --host <PS5_IP> --config .\config.txt
```

### 日志、禁用与一键还原
- **运行日志**：`/data/gfx-unlock/payload.log` 记录 `ARMED_CAVE`、全部 12 项 `STAGE` 前后值、`APPLIED` 写回回读值、每 5 秒漂移巡检以及 `HARDWARE isPs5Pro=0 BVH8=0`。
- **在线禁用**：编辑 `/data/gfx-unlock/config.txt` 改 `enabled=0`（或运行 `python .\scripts\rollback_gfx_unlock.py --host <PS5_IP> --disable-only`），会立即清除 `bss.enabled` 并原子还原 `0x03F73560` 原始 8 字节；关闭 GTA VI 即可彻底释放启动期已分配的渲染目标。
- **完整卸载/回滚**：关闭 GTA VI 后执行 `python .\scripts\rollback_gfx_unlock.py --host <PS5_IP>`（或 `--restore-backup <manifest.json>`）。
- **异常断电/重启后清理残留 PID**：如遇到旧 `daemon.pid` 锁残留，给部署或回滚脚本加 `--force-stale-pid` 即可安全探测并清理。

## 共存兼容性
- `.text` 代码洞位于 `0x08F6BC70`（`346 / 352 B`，与全部 37 项中文金手指、`ps5-mvexport`、`ps5-mvfg` 及已启用 VI-Patch 补丁零冲突；仅与默认关闭且已被 `mod[28]` 占用的 `VI-Patch:Gyro aim` 互斥），`.bss` 位于 `0x0E7C5910`（`352 B`），全程不使用 `ptrace` / `SIGSTOP`。
- 实机已验证与 **`VI-Patch`（`40 FPS=1`、`120 Hz=1`、`No Motion Blur=1`）**、**`ps5-mvexport`（`VGA3` 原生运动矢量与深度导出）**、**`mandy-face-only.elf`**、**`anywhere-outfit.elf`** 零冲突共存。

---

<a id="english"></a>

## English

`gfx-unlock` is a standalone resident companion ELF for **Grand Theft Auto VI (`PPSA38500` `v01.002.001`)** on **Base PS5**.

It installs a zero-`ptrace`, zero-`INT3` `.text` cave trampoline on `ApplyGraphicsSettings` (`0x03F73560`) using direct-map `phys_rw` (matching `vi-patch` and `mandy-face-only`), patching the validated Base PS5 preset (`0xCAFED00D`) right before the engine applies it and keeping overrides intact across in-game re-apply calls. Hardware-gated PS5 Pro paths (**PSSR**, **Trinity BVH8**, **PS5 Pro memory pools**, and **BVH Ultra**) are strictly never touched.

See [REVERSE_ENGINEERING.md](REVERSE_ENGINEERING.md) for full binary, archive, and offset evidence.

### Verified Defaults (`config.txt`)

| Setting | Shipped Default | Base Stock |
| --- | --- | --- |
| `ReflectionQuality` | `Medium` | `Low` |
| `GlobalIlluminationQuality` | `High` | `Medium` |
| `AlphaShadowQuality` | `High` | `Medium` |
| `POMQuality`, `LightingQuality`, `AmbientLightingQuality`, `GrassShadows` | `Stock` | `Medium` |
| `RayTracedLocalShadows` | `High` | `Off` |
| `RayTracedDirectionalShadows`, `RayTracedLODLightShadows` | `Off` (`0`) | `Off` (`0`) |
| `DirectionalShadowQuality` | `Stock` | `High` |
| `LocalShadowQuality` | `Low` | `High` |

Quality keys accept `Stock`, `Low`, `Medium`, `High`, or `0`, `1`, `2`. For RT local/directional shadows, `0`/`Off` disables the pass. `RayTracedLODLightShadows` accepts `Stock`, `0`/`Off`, or `1`/`On`. `bvhQuality` is read-guarded at Base `High` (`2`). `LocalShadowQuality` and `RayTracedLocalShadows` remain independently configurable.

### Quick Install & Rollback

1. Download `gfx-unlock.elf` and `config.txt` from the standalone release **[`gfx-unlock-v1.0.1`](https://github.com/bemfavivaEC807E52/gtavi-ps5-qol-payloads/releases/tag/gfx-unlock-v1.0.1)**.
2. Copy `config.txt` to `/data/gfx-unlock/config.txt` on PS5, then send `gfx-unlock.elf` via `elfldr` (`<PS5_IP>:9021`) or Payload Manager (or run `python .\scripts\deploy_gfx_unlock.py --host <PS5_IP> --config .\config.txt` when `web-file-mgr :8888` is running).
3. Launch (or restart) GTA VI. Check `/data/gfx-unlock/payload.log` for `ARMED_CAVE`, `STAGED`, `APPLIED`, and `HARDWARE isPs5Pro=0 BVH8=0`.
4. **Disable / Rollback**:
   - Disable while resident: set `enabled=0` in `/data/gfx-unlock/config.txt` or run `python .\scripts\rollback_gfx_unlock.py --host <PS5_IP> --disable-only` (atomically restores the original 8-byte prologue at `0x03F73560`; close GTA VI to release boot-allocated render targets).
   - Full rollback: close GTA VI, then run `python .\scripts\rollback_gfx_unlock.py --host <PS5_IP>` (pass `--force-stale-pid` to clean an orphaned `/data/gfx-unlock/daemon.pid` after reboot/`SIGKILL`).

### Base PS5 Hardware Verification Summary

- Verified live on Base PS5 (`PPSA38500 v01.002.001`): `ARMED_CAVE`, all 3 `ApplyGraphicsSettings` calls (`calls=1..3`), 12/12 `APPLIED` readbacks matching expected values, and `HARDWARE isPs5Pro=0 BVH8=0` with zero drift or crash.
- Verified zero-conflict coexistence with `vi-patch` (`40 FPS=1`, `120 Hz=1`, `No Motion Blur=1`), `ps5-mvexport` (`VGA3`, `render=1984x1116`, `desc_miss=0`, `udp_err=0`), `mandy-face-only.elf`, and `anywhere-outfit.elf`.

### Build & Verification Toolchain

From this directory, set `MSYS_BASH` and `PS5_PAYLOAD_SDK` (if not in default paths) and run:

```powershell
.\build.ps1
```

The build assembles `src/cave_apply.S` (`0x08F6BC70`, `346 / 352 B`), links `build/cave_apply.bin` + `build/cave_apply.h`, and compiles `build/gfx-unlock.elf` with `-std=gnu11 -O2 -Wall -Wextra -Werror -Wl,--build-id=sha1`.

Offline static verification (supply local paths to your `eboot.bin` dump, `coexistence_map.txt`, `PPSA38500.xml`, Capstone, and extracted `presets.xml`):

```powershell
python .\scripts\verify_gfx_unlock.py --eboot "<EBOOT_ELF>" `
  --coexistence-map "<COEXISTENCE_MAP>" `
  --vi-patch-xml "<VIPATCH_PPSA38500_XML>" `
  --capstone-path "<CAPSTONE_DIR>" --preset-xml "<PRESETS_XML>"
```

- **Build tools**: MSYS2 Clang 23.1.6 (`clang`, `lld`, `llvm-objcopy`, `llvm-objdump`) + [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) (`prospero-clang`, `prospero-lld`).
- **Analysis & test tools**: Capstone 5.0.7, headless IDA Pro 9.1, ViceViewerVI, OpenRage 0.2.0, Python 3 static verifier (`scripts/verify_gfx_unlock.py`), host x86-64 live cave execution harness (`6/6 PASS`), and Python loopback HTTP/TCP deploy+rollback test suite (`10/10 PASS`).
