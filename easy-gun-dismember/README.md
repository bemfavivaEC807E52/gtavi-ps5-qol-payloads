# Easy Gun Dismemberment & Headshot (`PPSA38500` `v01.002.001`)

> **中文** | **[English](#english)**

## 中文说明

适用于 **GTA VI PS5 (`PPSA38500` `v01.002.001`)** 的轻量级金手指补丁（PS5Upload / GoldHEN / etaHEN JSON 格式，共 6 处内存写入、235 字节），让玩家使用**常规致命实弹枪械**（手枪、冲锋枪、步枪、霰弹枪、狙击枪等）击杀或补枪时，可以稳定、直观地触发**对应部位断肢与爆头效果**。

### 为什么原版撞车随便断肢，用枪却很难触发？
在原版核心断肢判定函数 `sub_50F1F10` 中，车辆撞击走的是高概率直通路径，而常规枪械被叠加了多层限制：
1. **距离/概率白名单与掷骰（`0x050F36D2`）**：大多数普通手枪、冲锋枪、步枪未配置宽松的距离概率表，或超出数米后概率归零，且即便达标仍需再次通过概率掷骰。
2. **武器肢体位掩码二次剥离（`0x050F3ACA..0x050F3BBC`）**：即便前面的断肢判定通过，非重武器/非特定弹药也会在后续路径被位掩码强制清掉四肢（大臂/小臂/大腿/小腿）的断肢标志位。

### 本补丁的工作方式与安全边界
- **精准放行两处卡点**：
  - `0x050F36D2`（8 B）：仅对符合条件的玩家致命实弹命中跳过距离/概率随机拒判，**完整保留原版打头 vs 打四肢的部位识别**（不会出现打腿误爆头）。
  - `0x050F3ACA`（7 B）：仅对符合条件的玩家致命实弹命中跳过后续四肢掩码剥离，让打中手臂/腿部时真正断开对应部位。
- **严格安全门控（`helper_qualify` @ `0x08F6AE70`）**：
  - 仅在 `attacker == g_LocalPlayerPed` 且 `victim != g_LocalPlayerPed` 时放行（绝不误伤主角，不影响 NPC 互射）。
  - 复用原版弹药分类函数 `0x01072FF0`，仅放行致命实弹类型（`type 4` / `type 6`）；**空手拳击、枪托敲击、电击枪、橡皮弹、载具撞击与爆炸全部保持原版逻辑**。
  - 复用原版受保护角色检查 `0x00011560`，自动跳过剧情/受保护 NPC。
  - 保留原版 `0x050F2873` 致死/高伤与骨架安全门槛，避免对无断肢骨架或活人异常触发导致崩溃。
- **100% XOM 安全 & 零 `.bss` 占用**：代码洞内零 `.text` 数据读/写，所有调用严格满足 SysV x86-64 16 字节栈对齐；经 **Unicorn 严格 XOM 40/40 场景仿真（60/60 代码洞指令 100% 覆盖）** 与 PS5 实机验证。

### 内存布局与兼容性
| 区域 | `eboot.bin` 偏移 | 长度 | 说明 |
| --- | --- | ---: | --- |
| 代码洞（`helper` + `tramp_prob` + `tramp_mask`） | `0x08F6AE70..0x08F6AF6B` | 220 B | 零 `.bss` 占用；与 `mandy-face-only.elf`（`0x08F6A980`）、`anywhere-outfit.elf`（零 eboot 写入）及全部默认开启的 `VI-Patch` 补丁零冲突 |
| Hook 1（距离/概率判定） | `0x050F36D2..0x050F36DA` | 8 B | `jmp 0x08F6AF10` + 3B NOP |
| Hook 2（四肢掩码剥离） | `0x050F3ACA..0x050F3AD1` | 7 B | `jmp 0x08F6AF50` + 2B NOP |

> **兼容提示**：代码洞位于默认关闭的 `VI-Patch` `Custom radio` 槽位。请保持 `/data/vi-patch/vipatch.txt` 中 `Custom radio=0`；如日后需开启 `Custom radio=1`，请先关闭本金手指开关。

### 安装与使用
- **方式 A（独立清单直装）**：将 [`cheats/PPSA38500_01.002.001_easy-gun-dismember.json`](cheats/PPSA38500_01.002.001_easy-gun-dismember.json) 复制到 PS5 的 `/data/ps5upload/cheats/json/`（或直接运行上传脚本），在金手指菜单勾选 **Easy Gun Dismemberment & Headshot (枪械轻松断肢/爆头)** 即可实时生效与关闭：
  ```powershell
  python .\scripts\merge_cheat_json.py push-standalone --host <PS5_IP>
  ```
- **方式 B（合并到你现有的 `PPSA38500` 金手指清单）**：自动检查地址冲突并保存 `.bak` 备份：
  ```powershell
  # 追加到现有本地 JSON
  python .\scripts\merge_cheat_json.py merge-local path\to\PPSA38500_01.002.001_custom.json

  # 从本地 JSON 干净移除
  python .\scripts\merge_cheat_json.py merge-local path\to\PPSA38500_01.002.001_custom.json --remove
  ```

### 从源码构建与离线校验
```powershell
# 重新汇编 src/easy_gun_dismember.S 并逐字节校验 cheats/*.json
pwsh -NoProfile -File .\build.ps1

# 可选：提供自备的 PPSA38500 v01.002.001 解密 eboot ELF，运行完整 40 场景 Unicorn XOM 仿真
python .\scripts\verify_xom.py --elf path\to\eboot-analysis.elf
```

---

<a id="english"></a>

## English

Lightweight runtime cheat patch for **GTA VI PS5 (`PPSA38500` `v01.002.001`)** (6 memory writes, 235 bytes total, PS5Upload / GoldHEN / etaHEN JSON format) that lets regular lethal firearms (pistols, SMGs, rifles, shotguns, snipers) reliably trigger **limb dismemberment and headshot explosions** on killing blows and follow-up shots.

### Why Stock Firearms Rarely Dismember
Inside the stock dismemberment evaluator `sub_50F1F10`, vehicle impacts take a permissive high-probability fast path, whereas standard firearms hit two strict gates:
1. **Distance-probability lookup & RNG roll (`0x050F36D2`)**: Most common pistols, SMGs, and rifles lack permissive distance tables or drop to `0.0` probability within a few meters, and still require passing an RNG roll.
2. **Weapon limb-mask stripping (`0x050F3ACA..0x050F3BBC`)**: Even when dismemberment passes, regular firearms have upper/lower arm and leg bits stripped out by a post-filter mask unless the weapon belongs to a narrow heavy-weapon subset.

### Design & Safety Guarantees
- **Two surgical hooks (`0x050F36D2` & `0x050F3ACA`)**: Bypass only the firearm probability rejection and limb-mask stripping while preserving exact stock hit-region targeting (headshots burst heads; limb shots sever the matching limb without causing false headshots).
- **Strict qualification helper (`helper_qualify` @ `0x08F6AE70`)**:
  - Requires `attacker == g_LocalPlayerPed` and `victim != g_LocalPlayerPed`.
  - Calls stock `fn_GetAmmoDamageType` (`0x01072FF0`) and accepts only lethal bullet damage classes (`4` and `6`), leaving **melee, pistol-whips, stun guns, rubber/non-lethal ammo, vehicle impacts, and explosions 100% stock**.
  - Calls stock `fn_GetProtectedPedInfo` (`0x00011560`) to skip story/protected NPCs.
  - Preserves the upstream `0x050F2873` lethal/damage/skeleton guard to prevent crashes on non-dismemberable skeletons.
- **Strictly XOM-Safe & Zero `.bss`**: Zero `.text` data loads/stores, 16-byte SysV x86-64 stack alignment at every call site, verified with **40/40 Unicorn strict-XOM emulation scenarios (60/60 cave instructions covered)** and real PS5 hardware testing.

### Coexistence Note
- Uses `.text` tail cave `0x08F6AE70..0x08F6AF6B` (zero conflict with `mandy-face-only.elf`, `anywhere-outfit.elf`, common `PPSA38500` cheat packs, and all default-ON `VI-Patch` patches).
- Shares the default-OFF `VI-Patch` `Custom radio` slot — keep `Custom radio=0` in `/data/vi-patch/vipatch.txt` (disable this cheat before enabling `Custom radio=1`).

### Quick Install
```powershell
# Option A: Upload standalone cheat JSON via PS5Upload
python .\scripts\merge_cheat_json.py push-standalone --host <PS5_IP>

# Option B: Merge into (or remove from) an existing local PPSA38500 cheat JSON with overlap checks & backup
python .\scripts\merge_cheat_json.py merge-local path\to\PPSA38500_01.002.001_custom.json
python .\scripts\merge_cheat_json.py merge-local path\to\PPSA38500_01.002.001_custom.json --remove
```
