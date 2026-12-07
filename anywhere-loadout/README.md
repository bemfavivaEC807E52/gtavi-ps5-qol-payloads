# Anywhere Outfits & Weapons v3.0.0 (`anywhere-outfit.elf`)

> **中文** | **[English](#english)**

## 中文说明

适用于 **GTA VI PS5 (`PPSA38500` `v01.002.001`)** 的常驻运行时脚本补丁守护进程，让你在**徒步远离个人载具**时也能自由切换后备箱里已保存的**全部套装**与**全部武器**。

### 核心特性
- **随时随地换装**：远离个人载具时，按住 **`L1` → 物品 → 套装**，即可左右切换并直接穿上后备箱内保存的全部套装。
- **随时随地换枪**：远离个人载具时，按住 **`L1`** 打开武器轮盘，在手枪或长枪槽位按 **`L2` / `R2`** 即可直接切换并装备后备箱内的全部武器；同时保留 0.1× 慢动作、快捷物品栏与普通车辆的车内射击轮盘。
- **零 `eboot.bin` 代码洞占用**：纯 RageVM 运行时脚本字节码修补，对 `eboot.bin` 零写入，与各类 eboot 补丁、`VI-Patch` 及 `mandy-face-only.elf` 100% 无冲突。
- **自动重载守护**：每 0.5 秒通过 `scrProgram` 注册表（`eboot+0x0AB70CD0`）定位 `GameModes`（`0x17CA1D94`），读档、重生、切人或任务切换导致脚本重载时自动重打全部 5 处补丁（每处均执行 48 字节上下文签名校验与回读校验）。

### 5 处脚本补丁点位（均经 OpenRage 0.2.0 校验）
| 点位 | `GameModes` 代码偏移 | 长度 | 作用说明 |
| --- | --- | ---: | --- |
| Site A | `0x24C245` (`func_24C117`) | 14 B | 将普通/车内物品轮盘工厂由单套装类切到多套装同接口类 |
| Site B | `0x2D67E5` (`func_2D668E`) | 3 B | 将槽位 #3 的后备箱模式检查改为对库存指针 `service->f48 != NULL` 的空安全判断 |
| Site C | `0x0081FD` (`func_00819C`) | 2 B | 徒步状态（`veh == 0`）下按 `L1` 进入完整储物轮盘（武器+套装+装备） |
| Site D | `0x0D927A` (`func_0D9219`) | 2 B | 徒步状态下屏蔽精简轮盘入口，保持与 Site C 互斥；普通/抢来车辆仍走原版车内射击轮盘 |
| Site E | `0x19CC92` (`func_19CC38`) | 3 B | 始终放行后备箱武器容器（`0xB0D77466`），底层原生 `rva_06D4F280` 对 `vehiclePtr == NULL` 全程空安全 |

### 脚本部署与一键还原
```powershell
# 部署到 Payload Manager 手动列表并立即实时注入
python .\scripts\deploy_anywhere_outfit.py --host <PS5_IP>

# 实时还原内存为原版并停止守护进程
python .\scripts\rollback_anywhere_outfit.py --host <PS5_IP>
```

> **使用提示**：若注入前当前对局已经打开过一次 `L1 → 物品` 轮盘，旧的单套装轮盘对象可能已被缓存，在暂停菜单中**随便读一次档**后即可立即刷出全部套装（换枪无需读档直接可用）。

---

<a id="english"></a>

## English

Standalone resident RageVM runtime script patcher for **GTA VI PS5 (`PPSA38500` `v01.002.001`)** that unlocks both **trunk outfits** (`L1 → Items → Outfits`) and **trunk weapons** (`L1` Weapon Wheel `L2/R2` cycling) anywhere on foot away from your personal vehicle.

### Key Highlights
- **Zero `eboot.bin` cave usage**: Patches 5 OpenRage-verified RageVM bytecode sites (24 bytes total) in live `GameModes` (`0x17CA1D94`) RAM only — 100% conflict-free with eboot cheats, `VI-Patch`, and `mandy-face-only.elf`.
- **Preserves stock drive-by wheel**: Normal/stolen vehicles keep the stock drive-by weapon wheel (`0xF3F50CF3`) while still gaining on-the-fly outfit swapping.
- **Resident Reload Watcher**: Uses loopback UDP `127.0.0.1:47998` for single-instance takeover and checks `scrProgram` (`eboot+0x0AB70CD0`) every 500 ms to automatically re-apply all 5 signature-verified sites after save loads, respawns, or character switches.
- **100% Reversible**: Set `revert=1` in `/data/anywhere-outfit/config.txt` or run `scripts/rollback_anywhere_outfit.py --host <PS5_IP>` to restore all 5 sites to stock bytes and stop the daemon cleanly.

### Verified Patch Sites (`GameModes`, `0x17CA1D94`)
| Site | Code Offset | Size | Purpose |
| --- | --- | ---: | --- |
| Site A | `0x24C245` (`func_24C117`) | 14 B | Swaps single-outfit wheel class (`0x0CF6`) to interface-identical multi-outfit wheel class (`0x1101`) |
| Site B | `0x2D67E5` (`func_2D668E`) | 3 B | Replaces trunk-mode bool check (`service->f70`) with null-safe `service->f48 != NULL` |
| Site C | `0x0081FD` (`func_00819C`) | 2 B | Routes on-foot (`veh == 0`) `L1` hold to the full trunk/storage wheel (`type_EFB24A6EE537A091`) |
| Site D | `0x0D927A` (`func_0D9219`) | 2 B | Suppresses basic on-foot wheel (`type_21D6A4A96BCEECB4`) when `veh == 0` while preserving non-personal vehicle drive-by wheel |
| Site E | `0x19CC92` (`func_19CC38`) | 3 B | Always includes trunk weapon storage container (`0xB0D77466`); native `rva_06D4F280` null-checks `vehiclePtr` everywhere |

### Deploy & Revert
```powershell
python .\scripts\deploy_anywhere_outfit.py --host <PS5_IP>
python .\scripts\rollback_anywhere_outfit.py --host <PS5_IP>
```
