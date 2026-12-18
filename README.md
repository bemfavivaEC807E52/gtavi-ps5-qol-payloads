# GTA VI PS5 QoL Companion Payloads (`PPSA38500` `v01.002.001`)

[![Release](https://img.shields.io/github/v/release/bemfavivaEC807E52/gtavi-ps5-qol-payloads)](https://github.com/bemfavivaEC807E52/gtavi-ps5-qol-payloads/releases/latest)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)

> **中文** | **[English](#english)**

适用于 PS5 版 **Grand Theft Auto VI（`PPSA38500` `v01.002.001`）** 的独立常驻伴随插件（`.elf` Payload）与轻量运行时金手指补丁（JSON），**不修改游戏本体文件、不破坏存档、支持实时还原**：

1. **`mandy-face-only.elf` — 替换脸模 + 实时体型捏脸 v1.2.0（仅将 Lucia 脸模/眼部替换为 Mandy，保留完整衣柜与发型，并内置 `http://<PS5_IP>:47999/` 39 通道实时体型调节 Web 面板）**
2. **`anywhere-outfit.elf` — 自由切换 v3.0.0（徒步离车随时随地切换后备箱套装与武器）**
3. **`PPSA38500_01.002.001_easy-gun-dismember.json` — 枪械轻松断肢/爆头（常规实弹枪械稳定触发对应部位断肢与爆头）**
4. **`gfx-unlock.elf` — Base PS5 画质预设解锁（独立发行版 `gfx-unlock-v1.0.1`：按项解锁反射中、RTGI 高、透明阴影高、光追局部阴影高等软锁项，零 `ptrace`）**

---

## 直接下载 / Direct Downloads

前往 **[GitHub Releases](https://github.com/bemfavivaEC807E52/gtavi-ps5-qol-payloads/releases)** 下载对应独立发行版的 `.elf` 文件，或直接下载仓库内独立金手指 JSON：

| 文件 | 类型 | 功能（中文 / English） | 大小 | SHA-256 | 直接下载 |
| --- | --- | --- | ---: | --- | --- |
| `mandy-face-only.elf` | ELF Payload | 仅替换脸模 + 39 通道体型调节（Mandy Face-Only & Body Sculptor v1.2.0） | `218,912 B` | `a4c3cd5c1f8e3d71fc2597037b60d610f58210635c84ee7c9c2a3b675d4e714d` | [Download (mandy-face-only-v1.2.0)](https://github.com/bemfavivaEC807E52/gtavi-ps5-qol-payloads/releases/download/mandy-face-only-v1.2.0/mandy-face-only.elf) |
| `anywhere-outfit.elf` | ELF Payload | 自由切换 v3.0.0：随时随地换装 + 换枪（Anywhere Outfits & Weapons） | `138,488 B` | `a600bcdd3ec935c50c81acb9345018c742b1e9dca68cdb40ee63fbf41d584f98` | [Download (v1.0.0)](https://github.com/bemfavivaEC807E52/gtavi-ps5-qol-payloads/releases/download/v1.0.0/anywhere-outfit.elf) |
| `PPSA38500_01.002.001_easy-gun-dismember.json` | Cheat JSON | 枪械轻松断肢/爆头（Easy Gun Dismemberment & Headshot） | `2,109 B` | `444a96dc6a32402213051f49f91f801b628caf8e305f698fa3caa401c672eead` | [Download](https://raw.githubusercontent.com/bemfavivaEC807E52/gtavi-ps5-qol-payloads/main/easy-gun-dismember/cheats/PPSA38500_01.002.001_easy-gun-dismember.json) |
| `gfx-unlock.elf` | ELF Payload | Base PS5 画质预设解锁（Base PS5 Graphics Preset Overrides） | `129,584 B` | `e2cd18b56eb135a5cbe142c91dfb047b405b976c685e0b96804906a17c98179b` | [Download (gfx-unlock-v1.0.1)](https://github.com/bemfavivaEC807E52/gtavi-ps5-qol-payloads/releases/download/gfx-unlock-v1.0.1/gfx-unlock.elf) |

---

## 中文说明

### 1. 替换脸模 + 实时体型捏脸：`mandy-face-only.elf`（v1.2.0）

详见 [mandy-face-only/README.md](mandy-face-only/README.md)。

![Mandy Face-Only In-Game Preview](docs/images/mandy-face-only-preview.jpg)
*实机效果预览：仅将 Lucia 脸模与眼部替换为 Mandy，完整保留 Lucia 原版服装与发型 / In-game preview: Mandy's face & eyes on Lucia while keeping Lucia's stock outfit and hairstyle.*

- **精准局部替换**：仅将主角 Lucia（`player_story000_00`）的头部/脸部模型（`0x66306975` / `0xBE9E02F9B14A6A52`）、眼部模型（`0x7C7874C4C84D6015`）及对应的脸部/眼部贴图替换为 Mandy（`cs_mandy`）。
- **内置 39 通道实时体型调节 Web 面板（端口 `47999`）**：
  - 启动 `mandy-face-only.elf` 后，在同一局域网内的电脑或手机浏览器打开 **`http://<PS5_IP>:47999/`**（例如 `http://192.168.1.100:47999/`）；
  - 打开面板顶部的**体型调节开关**后，拖动滑块即可在游戏中**实时生效**（含整体体型缩放 `body_size`、体脂 `body_fat`、肌肉 `body_muscle` 及 36 项部位精细通道），点击保存会自动写入 `/data/mandy-face/config.txt`，下次启动自动加载；
  - 关闭开关或点击重置可立刻恢复原版体型，切换角色再切回 Lucia 不会叠乘变形；默认监听局域网 `body_lan=1`、`body_port=47999`（可在配置中修改端口或设为 `body_lan=0` 关闭局域网服务）。
- **保留完整服装与发型**：主角仍是原版 Lucia，完整保留 100% 原版衣柜、服装搭配与发型，换装、换发型、过场动画与读档后脸模持续保持。
- **存档安全 & 零本体改动**：不修改任何 RPF/NSFS 覆盖文件，不污染手动/自动存档；支持通过 `/data/mandy-face/config.txt` 实时开关或彻底卸载还原。
- **兼容性**：使用独立代码洞 `0x08F6A980`（500 B）与独立 `.bss` `0x0E7C5600`，与 `VI-Patch`（`40 FPS` / `120 Hz`）、`ps5-mvexport`、`gfx-unlock.elf`、`gtavi-subs` 和 `anywhere-outfit.elf` 零冲突共存。
  - **注意**：启用本插件前，请先关闭其他“整人替换”（如 `Mandy replaces Lucia` / `Vicky replaces Lucia`），避免冲突。

### 2. 自由切换（换装 + 换枪）：`anywhere-outfit.elf`（v3.0.0）

详见 [anywhere-loadout/README.md](anywhere-loadout/README.md)。

- **徒步离车自由换装**：远离个人载具时，按住 **`L1` → 物品 → 套装**，即可直接左右切换并穿上个人载具后备箱里已保存的全部套装。
- **徒步离车自由换枪**：远离个人载具时，按住 **`L1`** 打开武器轮盘，选中手枪或长枪槽位按 **`L2` / `R2`**，即可直接调出并装备后备箱中存放的全部武器（同时保留原版 0.1× 慢动作、快捷物品栏、投掷物与普通车辆车内射击轮盘）。
- **零 eboot 代码洞占用**：纯运行时脚本字节码修补（5 处经 OpenRage 0.2.0 校验的 `GameModes` VM 定点，共 24 字节），对 `eboot.bin` 零写入，与所有 eboot 金手指 / `VI-Patch` / `mandy-face-only.elf` 100% 无冲突。
- **后台自动守护重载**：内置常驻守护线程（每 0.5 秒轻扫 `scrProgram` 注册表），当游戏读档、重生、切换主角或任务切换导致 `GameModes` 重新加载时，自动在 1 秒内补回。
  - **首次生效提示**：如果游戏运行中途注入前你已经开过一次 `L1 → 物品` 轮盘，旧轮盘对象会被缓存，在暂停菜单中**随便读一次档**即可刷新生效（换枪功能无需读档立即生效）。

### 3. 枪械轻松断肢/爆头：`PPSA38500_01.002.001_easy-gun-dismember.json`

详见 [easy-gun-dismember/README.md](easy-gun-dismember/README.md)。

- **常规枪械稳定断肢与爆头**：在核心断肢函数 `sub_50F1F10` 中精准放行距离/概率拒判（`0x050F36D2`）与四肢掩码剥离（`0x050F3ACA`），让手枪、冲锋枪、步枪、霰弹枪、狙击枪在击杀或补枪时都能稳定触发对应部位断肢与爆头（严格保留打哪断哪，不打腿误爆头）。
- **严格安全隔离**：通过 `helper_qualify`（`0x08F6AE70`）仅放行本地玩家使用致命实弹（`0x01072FF0` 分类 `4 / 6`）攻击非受保护 NPC；空手拳击、枪托敲击、电击枪、橡皮弹、载具撞击、主角与剧情受保护角色（`0x00011560`）以及上游致死/骨架安全门槛全部保持原版逻辑。
- **零 `.bss` 占用 & 严格 XOM 安全**：共 6 处写入（235 B），经 **Unicorn 严格 XOM 40/40 场景仿真（60/60 指令全覆盖）**与 PS5 实机验证；与 `mandy-face-only.elf`、`anywhere-outfit.elf` 及全部默认开启的 `VI-Patch` 补丁零冲突（代码洞位于默认关闭的 `VI-Patch` `Custom radio` 槽位，需保持 `Custom radio=0`）。

### 4. Base PS5 画质预设解锁：`gfx-unlock.elf`（独立发行版 `gfx-unlock-v1.0.1`）

详见 [gfx-unlock/README.md](gfx-unlock/README.md) 与 [gfx-unlock/REVERSE_ENGINEERING.md](gfx-unlock/REVERSE_ENGINEERING.md)。

- **逐项解锁 Base PS5 软锁画质**：通过独立 `.text` 代码洞跳板（`0x08F6BC70`，346 B）拦截 `ApplyGraphicsSettings`（`0x03F73560`），默认开启 **ReflectionQuality=Medium、GlobalIlluminationQuality=High、AlphaShadowQuality=High、RayTracedLocalShadows=High** 并配套 **LocalShadowQuality=Low**（与 PS5 Pro 显存策略一致），其余 7 项可在 `/data/gfx-unlock/config.txt` 独立调节。
- **硬件红线保护**：全程保持 `isPs5Pro=0`、`BVH8=0`、`bvhQuality=High (2)`，绝不触碰 PSSR、PS5 Pro 硬件 BVH8 或 Pro 内存池。
- **零 `ptrace` 全兼容**：基于 `phys_rw` 原子安装与还原，已实机验证与 `VI-Patch`（`40 FPS` / `120 Hz`）、`ps5-mvexport`（`VGA5` / `VGA3`）、`mandy-face-only.elf` 与 `anywhere-outfit.elf` 零冲突共存。

#### 关联项目：想要更好的画质和更高帧率？

欢迎了解我的另一个项目 **[PS5-PC-MVFG](https://github.com/bemfavivaEC807E52/ps5-pc-mvfg)**。

使用你的 NVIDIA RTX 电脑，结合 PS5 游戏引擎原生运动矢量与深度数据，实时增强真机 PS5 上运行的 GTA VI：
- PS5 游戏引擎原生运动矢量与深度数据
- NVIDIA DLSS 帧生成（Frame Generation）
- DLSS 神经渲染（Neural Rendering）
- 无水印纯净 HDMI 采集
- PC 端实时处理输出

需要兼容的 PS5、RTX 电脑、采集卡及有线网络连接。

### 快速安装与使用

1. **`.elf` 伴随插件（`mandy-face-only.elf` / `anywhere-outfit.elf`）**：
   - **方式 A**：启动 GTA VI（`PPSA38500` `v01.002.001`）后，使用 `elfldr`（`<PS5_IP>:9021`）发送 `.elf`，屏幕右上角弹出通知即生效。
   - **方式 B**：复制到 `/data/pldmgr/payloads/local/<目录>/` 并从 Payload Manager 手动启动。
2. **金手指 JSON（`PPSA38500_01.002.001_easy-gun-dismember.json`）**：
   - 直接放入 `/data/ps5upload/cheats/json/`（或运行 `python easy-gun-dismember/scripts/merge_cheat_json.py push-standalone --host <PS5_IP>`），也可使用 `merge-local` 命令无冲突追加到你现有的 `PPSA38500` 金手指清单，在游戏内金手指菜单实时勾选/取消。
3. **日志与一键还原**
   - 替换脸模配置/日志：`/data/mandy-face/config.txt`、`/data/mandy-face/payload.log`（将 `enabled=0` 或 `unhook_and_exit=1` 写入配置，或运行 `mandy-face-only/scripts/rollback_mandy_face.py`）。
   - 自由切换配置/日志：`/data/anywhere-outfit/config.txt`、`/data/anywhere-outfit/payload.log`（将 `revert=1` 写入配置，或运行 `anywhere-loadout/scripts/rollback_anywhere_outfit.py`）。
   - 枪械轻松断肢/爆头：在金手指菜单取消勾选即可立即恢复原版字节；合并到本地清单时可使用 `merge_cheat_json.py merge-local <file> --remove` 干净移除。

---

<a id="english"></a>

## English

Standalone resident companion `.elf` payloads and lightweight runtime cheat patches for **Grand Theft Auto VI (`PPSA38500`, `v01.002.001`)** on PS5 — **zero game-file modifications, save-safe, and cleanly reversible at runtime**:

1. **`mandy-face-only.elf` — Mandy Face-Only & 39-Channel Body Sculptor v1.2.0** ([mandy-face-only/README.md](mandy-face-only/README.md))
   - Replaces **only** Lucia's (`player_story000_00`) head/face mesh (`0x66306975` / `0xBE9E02F9B14A6A52`), eye mesh (`0x7C7874C4C84D6015`), and corresponding face/eye textures with Mandy's (`cs_mandy`) across both the global wardrobe PSO (`Slot 0`) and streamed `#kit` slots (`KitMetaDataStore`).
   - **Embedded 39-Channel Body Sculptor Web UI (`http://<PS5_IP>:47999/`)**: Once running, open `http://<PS5_IP>:47999/` from any PC/phone browser on the same LAN, toggle Body Sculptor ON, adjust overall size/fat/muscle and 36 fine morph channels in real time, and click Save to persist to `/data/mandy-face/config.txt` (`body_lan=1`, `body_port=47999` by default; toggle OFF or reset anytime to restore exact stock baselines, safe across character switches).
   - Preserves **100% of Lucia's stock wardrobe and hairstyles**, persists across outfit/hairstyle changes, cutscenes, and save reloads, and leaves saves completely uncorrupted.
   - Uses dedicated code cave `0x08F6A980` (`500 B`) and `.bss` `0x0E7C5600`; disable full-character swaps (e.g., `Mandy replaces Lucia` / `Vicky replaces Lucia`) before enabling.

2. **`anywhere-outfit.elf` — Anywhere Outfit & Weapon Swap v3.0.0** ([anywhere-loadout/README.md](anywhere-loadout/README.md))
   - **On-foot Trunk Outfits**: Away from your personal vehicle, open **`L1` → Items → Outfits** to cycle and equip all stored trunk outfits.
   - **On-foot Trunk Weapons**: Away from your personal vehicle, open **`L1`** Weapon Wheel and press **`L2` / `R2`** on sidearm/longarm slots to cycle and equip any weapon stored in your personal vehicle trunk (retains 0.1× slow-mo, quick-select items, throwables, and stock drive-by wheel in normal/stolen vehicles).
   - **Zero `eboot.bin` cave footprint**: Pure runtime RageVM bytecode patch (5 OpenRage-verified sites in `GameModes`, 24 bytes total), 100% conflict-free with eboot patches, `VI-Patch`, and `mandy-face-only.elf`.
   - **Resident reload watcher**: Polls the `scrProgram` registry every 500 ms and automatically re-applies all 5 sites within ~1 second whenever `GameModes` reloads (save load, respawn, character switch, mission transition).
   - *First-use note*: If you already opened `L1 → Items` before injecting mid-session, load any save once so the cached on-foot wheel instance is recreated (weapon swapping works immediately without reloading).

3. **`PPSA38500_01.002.001_easy-gun-dismember.json` — Easy Gun Dismemberment & Headshot** ([easy-gun-dismember/README.md](easy-gun-dismember/README.md))
   - Hooks `sub_50F1F10` at `0x050F36D2` (distance/probability rejection) and `0x050F3ACA` (weapon limb-mask stripping) via a 220-byte XOM-safe `.text` cave (`0x08F6AE70..0x08F6AF6B`, zero `.bss`), allowing regular lethal firearms (pistols, SMGs, rifles, shotguns, snipers) to reliably dismember matching limbs and burst heads.
   - Strictly scoped to local-player lethal bullet hits (`fn_GetAmmoDamageType` classes `4` & `6`) against non-protected NPCs (`fn_GetProtectedPedInfo`), keeping melee, pistol-whips, stun guns, non-lethal ammo, vehicle impacts, the local player, and story-protected NPCs 100% stock.
   - Verified with 40/40 Unicorn strict-XOM emulation scenarios (60/60 cave instructions covered) and PS5 hardware testing; keep `VI-Patch` `Custom radio=0`.

4. **`gfx-unlock.elf` — Base PS5 Graphics Preset Overrides (`gfx-unlock-v1.0.1`)** ([gfx-unlock/README.md](gfx-unlock/README.md))
   - Zero-`ptrace` `.text` cave trampoline (`0x08F6BC70`, 346 B; `.bss` `0x0E7C5910`, 352 B) on `ApplyGraphicsSettings` (`0x03F73560`), unlocking Base PS5 software-locked graphics preset fields (`ReflectionQuality=Medium`, `GlobalIlluminationQuality=High`, `AlphaShadowQuality=High`, `RayTracedLocalShadows=High`, paired with `LocalShadowQuality=Low`) while hard-guarding `isPs5Pro==0`, `BVH8==0`, and `bvhQuality==High (2)`.
   - All 12 fields are individually configurable in `/data/gfx-unlock/config.txt`; hardware-verified on Base PS5 alongside `VI-Patch` (`40 FPS`/`120 Hz`), `ps5-mvexport` (`VGA5`/`VGA3`), `mandy-face-only.elf`, and `anywhere-outfit.elf`.

#### Related Project — Want better graphics and higher frame rates?

Check out my other project **[PS5-PC-MVFG](https://github.com/bemfavivaEC807E52/ps5-pc-mvfg)**.

Use your NVIDIA RTX PC to enhance GTA VI running on a real PS5 with native game-engine motion vectors and depth data.
- Native PS5 motion vectors and depth
- NVIDIA DLSS Frame Generation
- DLSS neural rendering
- Clean HDMI capture
- Real-time processing on PC

Requires a compatible PS5, RTX PC, capture card and wired network.

### Quick Usage

1. Launch **GTA VI (`PPSA38500` `v01.002.001`)** on PS5.
2. For `.elf` payloads, send `mandy-face-only.elf` and/or `anywhere-outfit.elf` to `<PS5_IP>:9021` (`elfldr`), or launch them manually from Payload Manager.
3. For Easy Gun Dismemberment & Headshot, drop `easy-gun-dismember/cheats/PPSA38500_01.002.001_easy-gun-dismember.json` into `/data/ps5upload/cheats/json/` (or run `python easy-gun-dismember/scripts/merge_cheat_json.py push-standalone --host <PS5_IP>`) and toggle it in your cheat menu.
4. **Live Disable / Revert**:
   - Mandy Face-Only: edit `/data/mandy-face/config.txt` (`enabled=0` or `unhook_and_exit=1`), or run `python mandy-face-only/scripts/rollback_mandy_face.py --host <PS5_IP>`.
   - Anywhere Outfits & Weapons: edit `/data/anywhere-outfit/config.txt` (`revert=1`), or run `python anywhere-loadout/scripts/rollback_anywhere_outfit.py --host <PS5_IP>`.
   - Easy Gun Dismemberment & Headshot: uncheck the toggle in the cheat menu to restore all 235 bytes to stock immediately.

---

## Building from Source / 从源码编译

### Toolchain & Test Tools / 开发与测试工具

- **Compilers & Linkers**: MSYS2 `clang64` (`clang`, `lld`, `llvm-objcopy`, `llvm-objdump`) + [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) (`prospero-clang`, `prospero-lld`).
- **Offline Verification Tools**: Python 3 verification scripts, Unicorn 2.x + Capstone (strict XOM emulation & 100% instruction coverage for `easy_gun_dismember.S`), Clang native x86-64 harness (for `cave_42deb0.S`), and OpenRage 0.2.0 (`openrage-cli script check` & `script compiled --disasm-function` for RageVM bytecode integrity).

```powershell
# Set toolchain environment variables (adjust to your local paths)
$env:MSYS_BASH = "C:\msys64\usr\bin\bash.exe"
$env:PS5_PAYLOAD_SDK = "/c/path/to/ps5-payload-sdk"

# Build Mandy Face-Only
pwsh -NoProfile -File .\mandy-face-only\build.ps1

# Build Anywhere Outfits & Weapons (v3.0.0)
pwsh -NoProfile -File .\anywhere-loadout\build.ps1

# Assemble & verify Easy Gun Dismemberment & Headshot cheat JSON
pwsh -NoProfile -File .\easy-gun-dismember\build.ps1

# Build Base PS5 Graphics Preset Overrides (gfx-unlock)
pwsh -NoProfile -File .\gfx-unlock\build.ps1
```

## License

Released under the [MIT License](LICENSE). This repository contains only original C/assembly patcher source code, build scripts, and documentation; no proprietary game files or assets are included.
