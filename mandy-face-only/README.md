# Mandy Face-Only Companion Daemon (`mandy-face-only.elf`)

> **中文** | **[English](#english)**

## 中文说明

仅替换 **GTA VI PS5 (`PPSA38500` `v01.002.001`)** 主角 Lucia（`player_story000_00`）的脸模、眼部模型及对应脸/眼贴图为 Mandy（`cs_mandy`），100% 保留 Lucia 原版服装、发型与存档完整性。

![Mandy Face-Only In-Game Preview](../docs/images/mandy-face-only-preview.jpg)
*实机效果预览 / In-game preview*

### 核心特性
- **双路径覆盖**：同时处理全局衣柜 PSO（`Slot 0`）与流式 `#kit` 槽位（`KitMetaDataStore`）。
- **内置 39 通道实时体型调节 Web 面板（v1.2.0，默认端口 `47999`）**：
  1. 启动 GTA VI 并加载 `mandy-face-only.elf` 后，在同局域网的电脑或手机浏览器访问 **`http://<PS5_IP>:47999/`**；
  2. 在页面中开启 **体型调节总开关**，实时拖动整体体型（`body_size` 100–200%）、体脂（`body_fat` -100–120%）、肌肉（`body_muscle` -40–120%）及 36 项局部精细通道，游戏画面立即响应；
  3. 点击 **保存** 会将参数持久化写入 `/data/mandy-face/config.txt`，下次进游戏自动恢复；关闭开关或点击 **重置** 立即还原原版基准值，切换主角再切回不会叠加变形；
  4. 可在 `/data/mandy-face/config.txt` 中通过 `body_port=<1024-65535>` 自定义端口，或设置 `body_lan=0` 关闭局域网 Web 服务。
- **轻量外科手术代码洞**：`src/cave_42deb0.S` 编译为 500 B 紧凑汇编写入 `0x08F6A980`，Hook 点 `0x0042DF66`（`sub_42DEB0`），独立 `.bss` 位于 `0x0E7C5600`；不触碰任何 RPF/NSFS 游戏文件。
- **热开关与一键卸载**：常驻守护进程使用回环 UDP `127.0.0.1:47997` 单实例互斥；随时通过 `/data/mandy-face/config.txt` 切换：
  - `enabled=0` / `enabled=1`：实时关闭或重新启用脸模替换
  - `body_enabled=0` / `body_enabled=1`：实时关闭或启用体型调节（关闭时自动还原原始体型）
  - `body_lan=1` / `body_port=47999`：控制局域网 Web 面板开关与监听端口
  - `unhook_and_exit=1`：实时还原全部 Hook 与体型内存并退出守护进程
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

### Technical Summary & Web UI Usage (v1.2.0)
- **Hook & Cave**: Hooks `sub_42DEB0` at `0x0042DF66` into a 500-byte x86-64 cave at `0x08F6A980` with dedicated `.bss` at `0x0E7C5600`.
- **39-Channel Body Sculptor Web UI (`http://<PS5_IP>:47999/`)**:
  1. Launch GTA VI and inject/start `mandy-face-only.elf`.
  2. Open **`http://<PS5_IP>:47999/`** in any desktop or mobile browser on the same LAN.
  3. Enable the Body Sculptor master toggle and drag sliders (overall size `100..200`, fat `-100..120`, muscle `-40..120`, plus 36 fine morph channels) for live in-game updates.
  4. Click **Save** to persist to `/data/mandy-face/config.txt`, or toggle OFF / Reset to restore stock baselines cleanly (preserves original baselines across character switches).
  5. Optional config keys in `/data/mandy-face/config.txt`: `body_enabled=0/1`, `body_lan=0/1`, `body_port=47999` (`1024..65535`).
- **Single-Instance Resident Daemon**: Uses loopback UDP `127.0.0.1:47997` for clean takeover/shutdown and watches `/data/mandy-face/config.txt` for live toggling (`enabled=0/1`, `body_enabled=0/1`, `unhook_and_exit=1`).
- **Coexistence**: Zero RPF/NSFS overlays; disable full-ped swaps (`Mandy replaces Lucia` / `Vicky replaces Lucia`) before launching.

### Deploy & Rollback
```powershell
python .\scripts\deploy_mandy_face.py --dry-run
python .\scripts\deploy_mandy_face.py --host <PS5_IP>
python .\scripts\rollback_mandy_face.py --host <PS5_IP>
```
