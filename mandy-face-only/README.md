# Mandy Face-Only Companion Daemon (`mandy-face-only.elf`)

> **中文** | **[English](#english)**

## 中文说明

仅替换 **GTA VI PS5 (`PPSA38500` `v01.002.001`)** 主角 Lucia（`player_story000_00`）的脸模、眼部模型及对应脸/眼贴图为 Mandy（`cs_mandy`），100% 保留 Lucia 原版服装、发型与存档完整性。

![Mandy Face-Only In-Game Preview](../docs/images/mandy-face-only-preview.jpg)
*实机效果预览 / In-game preview*

### 核心特性
- **双路径覆盖**：同时处理全局衣柜 PSO（`Slot 0`）与流式 `#kit` 槽位（`KitMetaDataStore`）。
- **轻量外科手术代码洞**：`src/cave_42deb0.S` 编译为 500 B 紧凑汇编写入 `0x08F6A980`，Hook 点 `0x0042DF66`（`sub_42DEB0`），独立 `.bss` 位于 `0x0E7C5600`；不触碰任何 RPF/NSFS 游戏文件。
- **热开关与一键卸载**：常驻守护进程使用回环 UDP `127.0.0.1:47997` 单实例互斥；随时通过 `/data/mandy-face/config.txt` 切换：
  - `enabled=0`：实时关闭脸模替换（保留守护进程）
  - `enabled=1`：实时重新启用
  - `unhook_and_exit=1`：实时还原全部 Hook 与内存并退出守护进程
- **兼容说明**：运行前请确保关闭其他完整角色替换补丁（如 `Mandy replaces Lucia` / `Vicky replaces Lucia`）。

### 脚本部署与回滚
```powershell
# 预览检查（零网络连接）
python .\scripts\deploy_mandy_face.py --dry-run

# 部署并注入到 PS5（替换 <PS5_IP> 为你的主机局域网 IP）
python .\scripts\deploy_mandy_face.py --host <PS5_IP>

# 仅实时禁用 / 彻底还原卸载
python .\scripts\rollback_mandy_face.py --host <PS5_IP> --disable-only
python .\scripts\rollback_mandy_face.py --host <PS5_IP>
```

---

<a id="english"></a>

## English

Standalone resident companion payload for **GTA VI PS5 (`PPSA38500` `v01.002.001`)** that swaps **only** Lucia's (`player_story000_00`) head/face mesh (`0x66306975` / `0xBE9E02F9B14A6A52`), eye mesh (`0x7C7874C4C84D6015`), and face/eye textures with Mandy's (`cs_mandy`), preserving 100% of Lucia's stock outfits, hairstyles, and save integrity.

### Technical Summary
- **Hook & Cave**: Hooks `sub_42DEB0` at `0x0042DF66` into a 500-byte x86-64 cave at `0x08F6A980` with dedicated `.bss` at `0x0E7C5600`.
- **Single-Instance Resident Daemon**: Uses loopback UDP `127.0.0.1:47997` for clean takeover/shutdown and watches `/data/mandy-face/config.txt` for live toggling (`enabled=0/1`, `unhook_and_exit=1`).
- **Coexistence**: Zero RPF/NSFS overlays; disable full-ped swaps (`Mandy replaces Lucia` / `Vicky replaces Lucia`) before launching.

### Deploy & Rollback
```powershell
python .\scripts\deploy_mandy_face.py --dry-run
python .\scripts\deploy_mandy_face.py --host <PS5_IP>
python .\scripts\rollback_mandy_face.py --host <PS5_IP>
```
