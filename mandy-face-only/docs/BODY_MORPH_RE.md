# Lucia 体型编辑器逆向记录

**LeonidaLoader v0.7 · GTA VI PS5 PPSA38500 01.002.001 · Mandy Face-Only 1.1.0 · Phase 1**

## 结论与交付边界

| 问题 | 离线结论 | 证据位置 |
|---|---|---|
| 封装与执行 | 外层载入一份内嵌 ELF。游戏内脚本回调位于 `PLAYER_PED_ID` 的调用路径。 | 第 1 节 |
| 完整菜单 | Classic 有 44 个候选控件，包括 39 个衣橱类别、1 个身体比例和 4 个细调参数。Fine sliders 有 39 个数值控件。两页复用 5 项。 | 第 2 节、附录 A |
| 引擎写入 | Classic 的 39 类通过 outfit collection 和 PersChar 接口。36 个局部细调调用 `eboot+0x009CDC90`。身体比例直接写 `ped+0x5C/+0x6C`。 | 第 3 节 |
| 仅作用于 Lucia | 原菜单支持两位主角。Mandy 应同时核实实例归属、代际、模型及剧情角色，切换期间停用。 | 第 4 节 |
| 兼容性 | 已有的 Mandy ITEM 查询钩子没有 ped 身份。外部访问可以复现部分数值写入，无法完整替代引擎调用或保证切换时的原子性。 | 第 5 节 |
| 推荐集成 | 第一版只提供基于当前实例的细调和身体比例，默认关闭。需要完整 Classic 时另走游戏线程和服装系统。 | 第 6 节 |

**验证范围**　本文的“观察”指原始文件、机器码或仓库源文件。“推导”指按这些数据重建的行为。“建议”仅描述后续实现。没有执行任一 PS5 ELF、连接主机、修改游戏进程或存档。未获得实机画面、读档复现、并发稳定性或磁盘落盘证据。菜单所示保存语义和实际存档持久性分开处理。

### 证据索引及地址换算

令 `D` 为本地 `device-facts` 目录（含 `PPSA38500 v01.002.001` 的 `param.json` 与 `eboot-analysis.elf`）。下文相对路径均以仓库根工作区为基准，地址默认十六进制，表中索引、个数、百分比和步长为十进制，区间采用左闭右开。

| 前缀 | 来源 | 文件字节数与 SHA-256 |
|---|---|---|
| L | `K:\PS5\LeonidaLoader_v0.7.elf`，外层链接 VA | 26,195,720 · `8a7cc4e7c699fc5e37c3a34ff84a8e329d000f04d2433672d8604b1e12a035b9` |
| I | L 文件 `[0x943AE0,0xAC1B00)`，内层链接 VA | 1,564,704 · `25a10ac25e0da102a5dabb75e4cc10f84db4b9fea51515f01c38c3a915804608` |
| G | `D\eboot-analysis.elf`，游戏 RVA | 195,233,998 · `3bda2e2c441e2a2e4415d0a7bc5b1a40b43d4f18d4b79d87cc1b8883f4dcb71f` |
| P | `D\packs.rpf`，直接文件偏移 | 60,898,224 · `be419053a316386a582545bceedcf00a57fb1a5ee42261f831b5dcc97fae790b` |
| K | `D\player_story000_00.raw`，对应 `packs_concat.rpf` 的 `0x1EA96CE0` | 1,048,592 · `9051c980711b105cc83fb11251ad6ea4466d8e6ee7bbab5ca54e4c10dbc56df3` |
| M | `mandy-face-ps5\build\mandy-face-only.elf`，与 `gtavi-ps5-qol-payloads\release-assets\SHA256SUMS.txt:1` 相同 | `75f33393d5c59f9141f35a9207ea62aa22e11ff29c32d768ba7f016b04eb1e2f` |

- L 的文件偏移为 L VA 加 `0x4000`。I 的文件偏移为 I VA 加 `0x1000`，在外层文件中为 I VA 加 `0x944AE0`。仅适用于文件支持的段。I 的 `.bss` 自 `0x17CC00` 起，无对应初始化文件字节。示例为 I:`2D66D` → 内层 FO `2E66D` → 外层 FO `97214D`。
- 游戏基址按本版 `B=0x400000`。运行 VA 为 `B+G`。游戏可执行段 `G:[0,08F692DC)` 文件偏移为 `G+0x4000`，例如 G:`009CDC90` → FO `009D1C90`。未初始化全局量只能按 RVA 标记。动态重定位区 `G:0E7C54F0` 从文件 `0ABE54F0` 开始，不能沿用代码段换算。
- `D\param.json:114,185` 给出版本和标题。参考了 `mandy-face-ps5\docs\RE_EVIDENCE.md` 的资源来源和衣橱布局。涉及身份的修订见第 4 节。`mandy-face-ps5\tmp_outfit\natives.tsv` 仅用于名称和行号，处理器散列另在 G 中逐项核对。
- REA `inspect_elf_notes` 证据 `ev_6c7bea9af3e013ec20f09804efc2f49d2c065926724f6bc0debe7f7343e2169c`。L 的 GNU build-id 为 `f13fe1d9f541d34929e31b5c296a23f27c934693`，描述符位于 FO `18BA878`。I:`17A9E0` 也含这个值。两份 ELF 的 SHA-256 和段边界可独立区分它们。

## 1. 封装、版本与调度

### 1.1 三处魔数，两个有效头

L 是 ELF64 小端 x86-64 ET_DYN，OSABI 9，入口 0。全文件 `7F 45 4C 46` 命中 FO `0`、`15F6B`、`943AE0`。第二个命中恰落在以下比较指令的立即数中。

```asm
L:11F62  lea rsi, [rip+...]               ; -> L:93FAE0 = FO 943AE0
L:11F69  cmp dword ptr [rsi], 464C457Fh  ; 81 3E 7F 45 4C 46
L:11F6F  jne 12043h
L:11F75  cmp byte ptr [rsi+4], 2
L:11F7F  cmp word ptr [rsi+36h], 38h
L:11F89  cmp word ptr [rsi+3Ah], 40h
```

FO `15F6F` 是条件跳转的 `0F`，作为 ELF class 无效。FO `943AE0` 的头则为 `7F 45 4C 46 02 01 01 09`，`e_type=3`，`e_machine=0x3E`，`e_entry=0x7FAFB`，`e_phoff=0x40`，4 个程序头，`e_shoff=0x17DC60`，15 个 `0x40` 字节节头。由此算出长度 `0x17E020`，与 L:`1212B..12162` 的尾界 `ABDB00−93FAE0` 一致。I 的 3 个 PT_LOAD 如下，另有 PT_DYNAMIC。没有证据将 FO `15F6B` 当作第二份 PRX。

| I 内文件偏移 | I VA | 文件长度 | 内存长度 | 标志 |
|---:|---:|---:|---:|---|
| 1000 | 0 | F9D92 | F9D92 | RWX |
| FADA0 | F9DA0 | 80C54 | 80C54 | RW |
| 17C000 | 17B000 | 1BD8 | 32194 | RW |

### 1.2 体型代码在哪执行

L:`10D55` 引用 `eboot.bin`。I:`7FAFB` 是头部声明入口，读入参 `+0x10` 的游戏基址，替换 `G:0A3EA780` 的 pad 回调并保存旧指针，停用路径恢复。外层 L:`F05D..F08C`、`F30D..F336` 也有直接初始化与接入路径。单看 ELF 入口不能判定哪条路径在某次启动执行。I:`68BAE` 处理输入，`6A8E1..6A8F1` 校验脚本回调。体型计算发生在游戏进程中。

- L:`DBAC..DC1D` 读取 VA `0707C1FB`，检查 `call` 目标 VA `00401050`。G:`06C7C1FB`（FO `06C801FB`）原字节 `E8 50 4E 38 F9`，相对目标 G:`1050`。它位于 `PLAYER_PED_ID` 处理器 G:`06C7C1D0` 内，前面是 `lea rdi,[G:E6B6F10]`，后方 `06C7C200` 读当前 ped。L:`F5E7..F5FD` 将回调指向 I:`35F`，`F68C..F6D2` 记录和处理该调用点。另有已占用与链式分支，不能给这次未运行的样本指定唯一运行时跳板地址。
- I:`381..3D2` 检查线程局部状态，`423..449` 对照 `I:17CC68/17CC6C` 并用 `xchg/cmpxchg` 抑制重入及同计数重复处理，`479` 引用脚本回调日志。`17DD` 调 `8090F` 处理衣橱，`ED5B` 与 `2B26D..2D7BE` 处理细调。此链成立于脚本 native 回调上下文，未证实它等同于每帧唯一的 OS 主线程。下文时间单位均指该菜单计数，不换算为毫秒。
- 调用点在游戏内部，细调也在该上下文执行。没有观察到体型模块独立创建 fiber，或将每次滑动交回外层逐项写入。Mandy 原有的 G:`0042DF66` 接收衣橱查询上下文，与这个回调不同。

### 1.3 版本校验

L:`D2AF..D2D2` 用两段重叠立即数比较 `01.002.001`，L:`D4BA..D4D8` 比较 `PPSA38500`。L:`8DB8F5/8C6DE7` 的分支文本表明构建字节吻合时可警告并继续。I:`6A572..6A5AB` 检查两处已重定位指针，决定显示 `01.002.001 ok` 或 `UNKNOWN`。

| 运行 VA | G 槽位 | G 文件中的 RELA 记录 FO | 类型 / addend | 加 B 后与内层比较值 |
|---|---|---|---|---|
| 0A6CAFE8 | 0A2CAFE8 | 0B61C2E0 | 8 / 00EC4030 | 012C4030 |
| 0A6CAFF8 | 0A2CAFF8 | 0B61C310 | 8 / 01753790 | 01B53790 |

这两个原始槽位为零，实际指针需由重定位记录还原。固定的脚本调用点、处理器散列、衣橱查询、组件查找、细调 setter 均与本地 G 对上。体型路径使用版本固定的地址和运行时表查找，未见按 AOB 自动迁移体型函数的过程。以上不推断其他功能的版本策略。

### 1.4 用户提供的 OpenLeonidaLoader 对照

核查的是 [bizkut/OpenLeonidaLoader 提交 b546503](https://github.com/bizkut/OpenLeonidaLoader/tree/b546503a7e4e0354bcf2e8ef01a396cc14e036a3)。[仓库说明](https://github.com/bizkut/OpenLeonidaLoader/blob/b546503a7e4e0354bcf2e8ef01a396cc14e036a3/README.md) 将其定位为 AlexZero 原作的社区重建，目标游戏版本相同。该提交的递归文件树未列出 LICENSE 或 COPYING，GitHub license 字段为空。本报告仅用作独立比对，没有移植仓库实现。

- 仓库 `raw/LeonidaLoader.elf` 979,416 B，`raw/LeonidaMenu.elf` 866,792 B。后者 Git blob `e60e38e98a4a6869b2177c197f985bb46fd37e65`、SHA-256 `05b79ac7e1a53910fca5c20b3080cab965a2d96afaa0ff132783ba8347da8832`。该菜单 VA `8D0E0` 对应 FO `910E0`，与 v0.7 的 I:`141F70` 起 156 字节完全一致，区段 SHA-256 `d15d45bedebbc077ca3e7d6b2d2122b172d76b9868d9a4ec7921f4212a82e8c2`。同一份仓库菜单中没有搜索到本地 51 字节编排表、36×12 字节细调表、`Fine sliders`、`Until game restart` 或体型提交日志前缀。
- [bs_scan 第 10–118 行](https://github.com/bizkut/OpenLeonidaLoader/blob/b546503a7e4e0354bcf2e8ef01a396cc14e036a3/LeonidaMenu/src/teleport_bs.inc#L10-L118) 可交叉解释 Build、每类 32 项上限、64 位排序键和当前装备回读。[offsets.h](https://github.com/bizkut/OpenLeonidaLoader/blob/b546503a7e4e0354bcf2e8ef01a396cc14e036a3/LeonidaMenu/src/offsets.h#L86-L98) 所列是运行 VA。仓库排序后直接取低 32 位，缺省 Build 为 1、第 1 类为 0、其余为整数除二。v0.7 的排序后变换及回退逻辑见下文。
- [items.c 第 555–569 行](https://github.com/bizkut/OpenLeonidaLoader/blob/b546503a7e4e0354bcf2e8ef01a396cc14e036a3/LeonidaMenu/src/items.c#L555-L569) 直接按 39 类绘制，第 1 类显示 Muscle。v0.7 有独立的 Muscle look（C01）和 Muscle（C04），并按身体区域重排。不能据仓库数据推算 v0.7 的档位、重置或保存语义。

## 2. 滑块与档位

### 2.1 菜单构造与图例

I:`FF700/1136E0` 的记录以 `01 1B` 开头，文本指向 I:`11EC2F` 的 Body shape。I:`CDD64` 的 `0x1B` 分支将第 0 行 Controls 绑定到 `I:19D274`，名称表 `I:114E70` 为 Classic、Fine sliders。该变量位于 BSS，零值对应 Classic。第 1 行为 Reset body。第 2、3 行是**图例**，可调行从 4 开始。I:`D2BD6..D2C2C` 对两个图例都写类型 5、空值指针和零范围。条目类型 3 才有数值指针。此处没有切换全页面保存模式的开关。

| 文本与地址 | 条目标记 +0x38 | 对应数据 |
|---|---|---|
| Kept in your save · I:131209 | `8AA8D617` | I:`D571B..D5744` 将 I:`119120` 的四个 u32 零扩展到条目尾部，步长 1，尾值与图例匹配。下表 C00–C38。 |
| Until game restart · I:123B27 | `EC2090B1` | I:`D393C` 和 `D5858..D585C`。身体比例、4 个共享细调，以及 Fine sliders 数值行。 |

全 L 对“体型”“重置体型”“肌肉”“胸部”“已写入存档”“生效至下次重启游戏”分别以 UTF-8、UTF-16LE、GB18030 搜索均未命中。以下中文为译注，英文保留样本拼写。C、F、S、W 为本文的定位符。未发现源码级字段名时采用确证的索引与散列。

### 2.2 Classic 的 44 个候选控件

I:`1515F0`（L 文件 `A960D0`）为 51 个有符号字节。位置 `p` 从 0 开始，7 个负值在 `0,6,15,22,30,36,46`，分别通过 `I:1539CC` 的相对偏移取分组名。其余 44 个包含所有 C 类各一次及 5 个共享项。`I:CCFEC..CD20C` 隐藏不可用项和空组。C 类需 `n≥2`，S 需 `I:191BBC` 有效，编码大于 63 时按位号模 64 测 `I:191BC0`。实际显示行号随可用性变化。

```text
-1  0 63 11 4 1   -2 27 35 32 9 23 33 34 70   -3 21 25 22 12 28 38
-4 19 6 79 37 20 5 31   -5 17 26 8 29 13   -6 30 14 18 24 92 93 7 2 10
-7 16 36 15 3
```

C 类 `i` 的类别键为 `u32(I:141F70+4i)`，名称地址为 `I:1539E8+s32(I:1539E8+4i)`，外层对应表首 `A86A50/A984C8`。另一套英文目录名取自 `I:13D770` 的 515 个 20 B 记录，对照首字段的类别键，再读 `I:13FFD0+u32(record+8)`。C 类设置值、上次值、数量分别为 `i32[I:186730+4i]`、`i32[I:1867D0+4i]`、`i32[I:186870+4i]`。共享项显示同一数值，确切通道键见 2.4。

以下范围按这份 P 中的 Slot 0 重建，含上下限。初值优先取已装备条目，表列的是未匹配时的回退值。Build 前一组为女性筛选，后一组为男性筛选。名称列括号外为菜单原文，目录名称单列。S、F 在两种界面共用相同内存。

| p | 分组 | 代码 | 菜单原文 | 中文译注 | 目录名称或绑定 | 类别键或编码 | 范围 | 回退 | 步长 |
|---:|---|---|---|---|---|---|---|---:|---:|
| 1 | Whole body | C00 | Build | 体格 | Build | `1E047664` | 1…12 / 1…10 | 1 | 1 |
| 2 | Whole body | S | Body size (%) | 身体比例 | I:17C16C | 63 | 100…200 | 100 | 5 |
| 3 | Whole body | C11 | Body fat | 体脂 | Weight | `2F4A4518` | 0…20 | 10 | 1 |
| 4 | Whole body | C04 | Muscle | 全身肌肉 | Muscle | `0FB7213C` | 0…10 | 0 | 1 |
| 5 | Whole body | C01 | Muscle look | 肌肉线条 | Full Body Muscle Look | `17602C9C` | 0…20 | 10 | 1 |
| 7 | Chest | C27 | Chest fat | 胸部脂肪 | Weight: Breast / Chest | `A0247E2D` | 0…20 | 10 | 1 |
| 8 | Chest | C35 | Chest muscle | 胸肌 | Muscle: Breast / Chest | `F40F8855` | 0…5 | 0 | 1 |
| 9 | Chest | C32 | Breast size | 胸部大小 | Breast / Chest Volume | `E52A2D00` | 0…20 | 10 | 1 |
| 10 | Chest | C09 | Breast cosmetic volume | 胸部视觉容积 | Breast Cosmetic Volume | `1F4B44FB` | 0…10 | 0 | 1 |
| 11 | Chest | C23 | Breast lift | 胸部提拉 | Breast Lift | `7BEA1930` | 0…20 | 10 | 1 |
| 12 | Chest | C33 | Breast spacing | 胸部间距 | Breast Spacing | `E6DDD8D7` | 0…20 | 10 | 1 |
| 13 | Chest | C34 | Chest height | 胸廓高度 | Breast / Chest Height | `E740422F` | 0…10 | 0 | 1 |
| 14 | Chest | F06 | Cleavage | 乳沟 | I:191BF8 | 70 | -100…150 | 0 | 5 |
| 16 | Belly & waist | C21 | Belly fat | 腹部脂肪 | Weight: Belly | `79E3B7FC` | 0…20 | 10 | 1 |
| 17 | Belly & waist | C25 | Belly muscle | 腹肌 | Muscle: Belly | `8B6ED8A8` | 0…5 | 0 | 1 |
| 18 | Belly & waist | C22 | Belly roundness | 腹部圆度 | Belly Round Volume | `7ADB761F` | 0…5 | 0 | 1 |
| 19 | Belly & waist | C12 | Belly shape (extra) | 腹形（附加） | Belly ? (3CB669D0) | `3CB669D0` | 0…5 | 0 | 1 |
| 20 | Belly & waist | C28 | Love handles fat | 侧腰脂肪 | Weight: Obliques | `AF401FA6` | 0…20 | 10 | 1 |
| 21 | Belly & waist | C38 | Love handles muscle | 侧腰肌肉 | Muscle: Obliques | `FEC9C3CD` | 0…5 | 0 | 1 |
| 23 | Hips & butt | C19 | Hip fat | 髋部脂肪 | Weight: Hip Width | `6DD0C267` | 0…20 | 10 | 1 |
| 24 | Hips & butt | C06 | Hip muscle | 髋部肌肉 | Muscle: Hip Width | `19E080D1` | 0…5 | 0 | 1 |
| 25 | Hips & butt | F15 | Hip width | 髋宽 | I:191C1C | 79 | -50…150 | 0 | 5 |
| 26 | Hips & butt | C37 | Hip height | 髋部高度 | Hip Height | `FC5DB08D` | 0…10 | 0 | 1 |
| 27 | Hips & butt | C20 | Butt fat | 臀部脂肪 | Weight: Butt | `767601EE` | 0…20 | 10 | 1 |
| 28 | Hips & butt | C05 | Butt muscle | 臀肌 | Muscle: Butt | `127BFC6A` | 0…5 | 0 | 1 |
| 29 | Hips & butt | C31 | Butt volume | 臀部容积 | Butt Additive Volume | `C3F0FF7D` | 0…10 | 0 | 1 |
| 31 | Legs | C17 | Thigh fat | 大腿脂肪 | Weight: Thigh | `5CD3731A` | 0…20 | 10 | 1 |
| 32 | Legs | C26 | Thigh muscle | 大腿肌肉 | Muscle: Thigh | `90DCC65A` | 0…5 | 0 | 1 |
| 33 | Legs | C08 | Upper thigh width | 大腿上部宽度 | Upper Thigh Width | `1BF7ABF8` | 0…10 | 0 | 1 |
| 34 | Legs | C29 | Calf fat | 小腿脂肪 | Weight: Calf | `B9CB66E9` | 0…20 | 10 | 1 |
| 35 | Legs | C13 | Calf muscle | 小腿肌肉 | Muscle: Calf | `3D021A99` | 0…5 | 0 | 1 |
| 37 | Arms & shoulders | C30 | Shoulder fat | 肩部脂肪 | Weight: Shoulder | `BD8B3095` | 0…20 | 10 | 1 |
| 38 | Arms & shoulders | C14 | Shoulder muscle | 肩部肌肉 | Muscle: Shoulder | `4267DD15` | 0…5 | 0 | 1 |
| 39 | Arms & shoulders | C18 | Upper arm fat | 上臂脂肪 | Weight: Upper Arm | `6A110F78` | 0…20 | 10 | 1 |
| 40 | Arms & shoulders | C24 | Upper arm muscle | 上臂肌肉 | Muscle: Upper Arm | `89082BAE` | 0…5 | 0 | 1 |
| 41 | Arms & shoulders | F28 | Biceps | 肱二头肌 | I:191C50 | 92 | -50…150 | 0 | 5 |
| 42 | Arms & shoulders | F29 | Triceps | 肱三头肌 | I:191C54 | 93 | -50…150 | 0 | 5 |
| 43 | Arms & shoulders | C07 | Arm muscle (extra) | 手臂肌肉（附加） | Muscle ? (1A1D2A69) | `1A1D2A69` | 0…5 | 0 | 1 |
| 44 | Arms & shoulders | C02 | Forearm fat | 前臂脂肪 | Weight: Forearm | `06ACE83B` | 0…20 | 10 | 1 |
| 45 | Arms & shoulders | C10 | Forearm muscle | 前臂肌肉 | Muscle: Forearm | `209F6D73` | 0…5 | 0 | 1 |
| 47 | Back & neck | C16 | Back fat | 背部脂肪 | Weight: Back | `472D14AF` | 0…20 | 10 | 1 |
| 48 | Back & neck | C36 | Back muscle | 背肌 | Muscle: Back | `FABD7980` | 0…5 | 0 | 1 |
| 49 | Back & neck | C15 | Neck fat | 颈部脂肪 | Weight: Neck | `455C2057` | 0…20 | 10 | 1 |
| 50 | Back & neck | C03 | Neck muscle | 颈部肌肉 | Muscle: Neck | `0D1E1E17` | 0…5 | 0 | 1 |

### 2.3 C 类档位到引擎值

**目录来源。** I:`84461..846A1` 读取 `G:0E55FB08` 内联 Slot 0。其 `+10` 为 ITEM 数组，`+18` 为哈希组数，`+20` 为分组指针，组数超过 `0x10000` 则跳过。每组 `0xD0` 字节，前 16 个有符号控制字节中非负者对应 `group+0x10+12*j`。从该条目的前 8 字节读取 `key = (uint64_t(index) << 32) | item_id`。ITEM 为 `items+0x58*index`，`+18` 为类别。G:`005CE3F5/3FC,005CE67D..69F,005CE743,005CE77C..79B` 的建表过程与 G:`0042DF66..77` 的取索引方式吻合。

Build 先按 `*(u8*)(model+0x294) & 4` 选择 `0x1C2B2213`（置位，male）或 `0x6D155A1B`（清零，female）。I:`845A8..845C8,84662..846A1,8A20E..8A28A` 在 ITEM 的 `+30` 标签表中查 `FA177698`，`+38` 为 u16 数量。标签步长 `18`，非空时取 `+10` 指针所指首个 u32，缺项沿 `ITEM+4` 的 parent 最多查 8 层含自身。各类最多保留 32 条。这个筛选仅限定体格候选，不能证明 ped 身份。

**重排。** I:`84648` 读 qword，`8472C..8473F` 以无符号 `jbe` 做插入排序。`84757..8479A` 再选取下标并只取低 32 位。令 `A` 为升序键，`u` 为界面值。重建公式如下。

```text
C00                          j = u - 1
C01…C38 且 n=21              j = (u<10 ? 19-u : u==10 ? 20 : u-11)
C01…C38 且 n≠21              j = (u==0 ? n-1 : u-1)
selected                      = low32(A[j])
table[i][u-(i==0)]            = selected
item/state                    = selected | (uint64_t(0x44E21C90) << 32)
```

代码会提交离散 ITEM。没有通用的 `u/10` 或 `u/100` 浮点换算。例 C32 的 `u=0,10,20` 依次选 `F952674D,65FE1695,452EA98B`。C11 同三档为 `810AE21C,00CC9F4B,5FA94A74`。这只确定选择哪项，未证明引擎的几何响应线性。

**初值。** I:`847F9..84908` 请求临时 collection，将当前 ped 装备复制进去。`h&0xFFFF` 为 `FFFF` 时无效。每槽地址 `B+0x0B106570+0x80*(h&0xFFFF)`，`+4C` 数量最多 255，`+50` 指向 8 字节的 ITEM / state 对。逐项匹配后写入当前档位，后一次匹配覆盖前一次。`8492A..84960` 只对未匹配项使用 Build=1、21 档=10、其余=0。`I:186910` 指向每类 `0x80` 字节的最终 ID 表。`844C8..8453F,84BEC..84C20` 在页面 `1B` 且队列空时只取首个有效变化，提交 ID 并更新计数。静态 PSO 与某次运行时实际可见档数仍可能因资源修改而不同。

### 2.4 Fine sliders 的 39 项

I:`FC2A0`（外层 FO `A40D80`）起 47 条，间距 `0x40`。7 个标题、行 4 的 Reset fine sliders 和 39 个类型 3 的控件。`I:D3909..D3943` 复制行。`I:14E320`（外层 FO `A92E00`）的 12 B 描述符将 `F00…F35` 绑定到实际通道。下表 r 是未过滤的物理行号，I 值址指向 int32 UI 状态，A、B 是 32 位通道键。B 缺失时按单通道有符号增量处理。初值为新会话中未修改时的 UI 偏移或百分比。

| r | 分组 | 代码 | 菜单原文 | 中文译注 | I 值址 | A 或目标 | B | 范围 | 初值 | 步长 | 组 |
|---:|---|---|---|---|---|---|---|---|---:|---:|---|
| 1 | Whole body | W0 | Body fat (%) | 全身体脂 | `191C78` | F00…F34 中 12 项 | — | -100…120 | 0 | 5 | 脂肪组 |
| 2 | Whole body | W1 | Body muscle (%) | 全身肌肉 | `191C7C` | F01…F35 中 14 项 | — | -40…120 | 0 | 5 | 肌肉组 |
| 3 | Whole body | S | Body size (%) | 身体比例 | `17C16C` | ped+5C / +6C | — | 100…200 | 100 | 5 | 比例 |
| 6 | Chest | F00 | Chest Fat (%) | 胸部脂肪 | `191BE0` | `FBC18785` | `47164EB7` | -100…150 | 0 | 5 | W0 |
| 7 | Chest | F01 | Chest Muscle (%) | 胸肌 | `191BE4` | `F8CA1901` | — | -50…150 | 0 | 5 | W1 |
| 8 | Chest | F02 | Breast Size (%) | 胸部大小 | `191BE8` | `377B0101` | `48F90678` | -100…150 | 0 | 5 | 独立 |
| 9 | Chest | F03 | Breast Height (%) | 乳房高度 | `191BEC` | `F9BC636E` | `12B6DD5F` | -100…150 | 0 | 5 | 独立 |
| 10 | Chest | F04 | Breast Spacing (%) | 胸部间距 | `191BF0` | `B3E7142F` | `36C800C8` | -100…150 | 0 | 5 | 独立 |
| 11 | Chest | F05 | Breast Roundness (%) | 胸部圆度 | `191BF4` | `8A7D0C78` | `B2EFCB7F` | -100…150 | 0 | 5 | 独立 |
| 12 | Chest | F06 | Cleavage (%) | 乳沟 | `191BF8` | `F9DC7B4C` | `C7717EDF` | -100…150 | 0 | 5 | 独立 |
| 13 | Chest | F07 | Chest Height (%) | 胸廓高度 | `191BFC` | `A064C82B` | `9B89A2B0` | -100…150 | 0 | 5 | 独立 |
| 15 | Belly & Waist | F08 | Belly Fat (%) | 腹部脂肪 | `191C00` | `EFC858C0` | `74A5940E` | -100…150 | 0 | 5 | W0 |
| 16 | Belly & Waist | F09 | Belly Muscle (%) | 腹肌 | `191C04` | `860A629A` | — | -50…150 | 0 | 5 | W1 |
| 17 | Belly & Waist | F10 | Belly Roundness (%) | 腹部圆度 | `191C08` | `A1AEDE2A` | — | -50…150 | 0 | 5 | 独立 |
| 18 | Belly & Waist | F11 | Love Handles (%) | 侧腰脂肪 | `191C0C` | `B0C81E7F` | `9FFEC641` | -100…150 | 0 | 5 | W0 |
| 19 | Belly & Waist | F12 | Love Handles Muscle (%) | 侧腰肌肉 | `191C10` | `3F088CD7` | — | -50…150 | 0 | 5 | W1 |
| 21 | Hips & Butt | F13 | Hip Fat (%) | 髋部脂肪 | `191C14` | `0978BF99` | `596B89F1` | -100…150 | 0 | 5 | W0 |
| 22 | Hips & Butt | F14 | Hip Muscle (%) | 髋部肌肉 | `191C18` | `FC1AAED3` | — | -50…150 | 0 | 5 | W1 |
| 23 | Hips & Butt | F15 | Hip Width (%) | 髋宽 | `191C1C` | `6C83D62B` | — | -50…150 | 0 | 5 | 独立 |
| 24 | Hips & Butt | F16 | Hip Height (%) | 髋部高度 | `191C20` | `A64A2B22` | `EE16A69C` | -100…150 | 0 | 5 | 独立 |
| 25 | Hips & Butt | F17 | Butt Fat (%) | 臀部脂肪 | `191C24` | `B65F7951` | `1D70BFC2` | -100…150 | 0 | 5 | W0 |
| 26 | Hips & Butt | F18 | Butt Muscle (%) | 臀肌 | `191C28` | `2267FEEB` | — | -50…150 | 0 | 5 | W1 |
| 27 | Hips & Butt | F19 | Butt Size (%) | 臀部大小 | `191C2C` | `5A502AE2` | — | -50…150 | 0 | 5 | 独立 |
| 29 | Legs | F20 | Thigh Fat (%) | 大腿脂肪 | `191C30` | `525A6395` | `7636CA63` | -100…150 | 0 | 5 | W0 |
| 30 | Legs | F21 | Thigh Muscle (%) | 大腿肌肉 | `191C34` | `9E37DC2E` | — | -50…150 | 0 | 5 | W1 |
| 31 | Legs | F22 | Calf Fat (%) | 小腿脂肪 | `191C38` | `4C92B04A` | `B3925C52` | -100…150 | 0 | 5 | W0 |
| 32 | Legs | F23 | Calf Muscle (%) | 小腿肌肉 | `191C3C` | `798AA11F` | — | -50…150 | 0 | 5 | W1 |
| 34 | Arms & Shoulders | F24 | Shoulder Fat (%) | 肩部脂肪 | `191C40` | `6D8264CA` | `FB039566` | -100…150 | 0 | 5 | W0 |
| 35 | Arms & Shoulders | F25 | Shoulder Muscle (%) | 肩部肌肉 | `191C44` | `AB82DA7B` | — | -50…150 | 0 | 5 | W1 |
| 36 | Arms & Shoulders | F26 | Upper Arm Fat (%) | 上臂脂肪 | `191C48` | `C8A41369` | `5A7029E5` | -100…150 | 0 | 5 | W0 |
| 37 | Arms & Shoulders | F27 | Upper Arm Muscle (%) | 上臂肌肉 | `191C4C` | `37657A6B` | — | -50…150 | 0 | 5 | W1 |
| 38 | Arms & Shoulders | F28 | Biceps (%) | 肱二头肌 | `191C50` | `C0FD5915` | — | -50…150 | 0 | 5 | W1 |
| 39 | Arms & Shoulders | F29 | Triceps (%) | 肱三头肌 | `191C54` | `A981E727` | — | -50…150 | 0 | 5 | W1 |
| 40 | Arms & Shoulders | F30 | Forearm Fat (%) | 前臂脂肪 | `191C58` | `7E5F130B` | `49C5AC98` | -100…150 | 0 | 5 | W0 |
| 41 | Arms & Shoulders | F31 | Forearm Muscle (%) | 前臂肌肉 | `191C5C` | `33C4E1EA` | — | -50…150 | 0 | 5 | W1 |
| 43 | Back & Neck | F32 | Back Fat (%) | 背部脂肪 | `191C60` | `722B3991` | `E79422CF` | -100…150 | 0 | 5 | W0 |
| 44 | Back & Neck | F33 | Back Muscle (%) | 背肌 | `191C64` | `083E8443` | — | -50…150 | 0 | 5 | W1 |
| 45 | Back & Neck | F34 | Neck Fat (%) | 颈部脂肪 | `191C68` | `334633C1` | `EFC4DBFF` | -100…150 | 0 | 5 | W0 |
| 46 | Back & Neck | F35 | Neck Muscle (%) | 颈部肌肉 | `191C6C` | `97D111CF` | — | -50…150 | 0 | 5 | W1 |

```c
// 以观察到的偏移命名。MenuRow 总长 0x40，FineDesc 总长 12。
struct MenuRow {
    uint8_t type, page;
    uint16_t action;
    int32_t arg;
    uint64_t label, value;
    int32_t min, max, step, aux;
    uint64_t names, text;
    uint32_t marker, tail;
};
struct FineDesc {
    uint32_t keyA, keyB;
    uint8_t group;        // 0 脂肪，1 肌肉，2 独立
    int8_t min;
    uint16_t pad;
};
```

I:`D3BD9..D3C0D` 读 `117B68` 的 `64 C8 05 00`，即 S 的 100、200、5。`D57F3..D585C` 将编码减 64 后用 `FineDesc+9` 的有符号下限、上限 150 和步长 5 构造共享项。I:`2D124..2D164` 为局部项探测通道，`191BC0` 存能力位。`I:14E320` 还有索引 36 和 37，`I:D4755..D47CA` 用于 Head scale、Ear shape，另走头部参数。两项均未计入身体菜单。按实际共用关系，两页合计 `44+39−5=78` 个不同的数值绑定。

## 3. 引擎写入、保存与复位

### 3.1 Fine 数据路径

以下是从 I:`ED5B..EDA2,2B2F8..2B31B,2CECB..2CFF7,B21B5..B21F6` 还原的只读关系。`ptr` 表示读取目标地址中的 64 位指针。`C` 仅表示从 ped 取出的运行时通道组件，未赋予未经证实的 C++ 类型名。

```text
P0    = ptr(B + 0x0DCDBCB0)                 当前玩家 ped
model = ptr(P0 + 0x20)
guid  = u64(model + 0x60)
map   = ptr(P0 + 0xD8)
kind  = u8(B + 0x0E67DAC8)
slot  = u8(map + 0xC0 + kind)                0xFF 表示缺席
C     = ptr(map + 0x10 + 8*slot)
ready = u8(C + 0xF0) == 1
D0    = ptr(C + 0x20)                       12 B 描述符数组
N0    = u32(C + 0x50)                       须 < 0x1000
V     = ptr(C + 0x68)                       float32 数组
D[j]  = {u32 key, u32 domain, u16 aux, u16 valueIndex}
addr  = V + 4*D[j].valueIndex               当 key 非零，匹配且 domain == 0x2DEEFADD
```

`I:80596` 是带运行时掩码的读取包装，`ED5B` 装入运行 VA `0E0DBCB0`。`G:022E4D7D..022E4DAA` 独立给出 `+D8 → kind → +C0 → +10`，`G:03542D15..03542D3F` 对同一组件类型选择后调用 setter。`I:B21B5` 返回用于读取当前值的地址。它不提供 `V` 的分配长度，不能把描述符数量直接当作已证实的浮点数组上界。

```asm
I:2D652  vmovaps xmm0, [rsp+80h]    ; 低 32 位为目标 float
I:2D65B  mov esi, [rsp+r13*4+490h] ; 通道键
I:2D663  mov rdi, [rsp+60h]         ; C
I:2D668  mov eax, 0DCDC90h          ; VA = 400000 + 9CDC90
I:2D66D  call rax
G:9CDCA1 cmp byte ptr [rdi+0F0h], 1
G:9CDCAE cmp byte ptr [rdi+0F1h], 0
G:9CDCB8 movabs rbx, 2DEEFADD00000000h
G:9CDCC8 mov rcx, [r14+70h]
G:9CDD27 mov rdx, [r14+68h]
G:9CDD39 movzx eax, word ptr [rax+rcx*4+0Ah]
G:9CDD3E vmovss [rdx+rax*4], xmm0
```

按 x86-64 SysV 传参，观察到的接口可记作 `void set_channel(void *C, uint32_t key, float value)`，返回值未被调用者使用。**这里有两条引擎路径。**

1. `+F0≠1` 直接返回。`+F1≠0` 时读取 `T=ptr(C+70)`，在 `ptr(T)` 开始的 `u32(T+30)` 条 12 B 有序记录中二分查找 `(0x2DEEFADDULL<<32)|key`。成功则在 `9CDD3E` 单次写入。这个索引表与菜单探测的 `C+20/+50` 有不同入口，必须核实二者最终地址一致。
2. `+F1=0` 或查找未命中，`G:9CDD52/9CDD5B..9CDE83` 进入 `C+C0` 保护的表路径。`+A8/+AC/+B0` 为组数、元素数和表指针，组长 `210`，命中时 `9CDE5A..6F` 广播浮点值并写 16 字节，`9CDEA4` 起另有新增记录分支。单次外部 float 写无法覆盖这条语义。不可从静态代码推断 Lucia 永远命中上一分支。


### 3.2 细调状态、公式和刷新条件

I:`783..794` 在初始化时清零工作区，`969..977` 将工作区 `+2F380` 交给 `I:191BC8`。每位主角各一条 `0x2E4` 字节记录。I:`2CC94..2CEB2` 在角色变化时用 `0/1` 选中记录，`I:17C168` 初始为 −1。下列为根据访问宽度还原的内部布局，不属于游戏的存档结构。

```c
struct BodySession {
    float base[38][2];      // 000，捕获的原值
    float last[38][2];      // 130，最后一次目标
    float scaleBase;        // 260，1 + 原 ped[5C]
    float old6C;            // 264
    float last5C;           // 268
    int16_t pct[38];        // 26C，身体使用前 36 项
    int16_t fat, muscle;    // 2B8, 2BA
    int16_t size;           // 2BC，0 加载为 100
    uint8_t applied[38];    // 2BE，bit0/1 表示 A/B
};                          // 2E4
```

- **全身联动。** I:`2D207..2D30E` 依次比较 W0/W1 与上次记录。只有总值变化时才将对应组改成 `max(分项下限,总值)`。`0x545522901` 对应 F00、08、11、13、17、20、22、24、26、30、32、34。`0xABAA45202` 对应 F01、09、12、14、18、21、23、25、27、28、29、31、33、35。其余 10 项独立。后续单独改某项会保留到下一次总值改变。
- **增量。** I:`2D3EF..2D40B` 将 int16 转成 float32 后除以 `I:117FC4=100.0f`，记 `x=pct/100`。I:`2D48E..2D587` 的 `117CE4` 为符号位掩码，`0x1ABAACD602` 在身体范围内恰好覆盖 B 键为零的项。单通道用 `δA=x`。双通道用 `δA=max(x,0)`、`δB=max(-x,0)`。对每个可解析的通道，当 `δ≠0` 时目标为 `clamp(base+δ,−0.5,1.5)`，否则目标是基线本身。边界常量为 `I:117CB4/117BA4`，见 `2D5FF..2D641`。两通道始终分别从各自基线计算。例 F02 设 −35，A 回基线，B 加 0.35。F01 设 −35，唯一通道减 0.35。
- **所有权。** I:`2D35F..2D3EA` 跳过值为零且无旧标记的项，并按 A 键能力与 A/B 的实际查找结果分别处理。`2D4E2..2D559` 初次生效时抓当前值。重绑标记 `191BB8` 置位且当前值异于上次目标时重新取基线。`2D641..2D6AF` 仅在值不同才调用 setter，之后记录目标和应用位。百分比归零时尝试写回基线并清标记。这个算法无法区分所有外来写入，特别是重绑标记未置位时的变化。
- **调度。** I:`ED91..EE68,2B26D..2B2F8` 在玩家指针无效、角色替换或服装事务忙时跳过，忙路径设置重新取样标记并延后 5 个计数。`2CFC8..2D19D` 在组件变化、请求刷新或 `counter % 30 == 3` 时重新检查通道掩码。`2D30F..2D346` 在变化、强制刷新或距上次处理至少 60 个计数时进入通道循环。菜单关闭并非此循环的唯一开关。
- **比例。** I:`2D6CB..2D7B7` 单独处理 S。令 `b=1+float(ped+0x5C)`，并备份旧 `+0x6C`。激活时使用已保存的 b，重绑且当前 `+5C` 与 last5C 不同时重新捕获。设 `z=clamp(b*S/100,b,2*b)−1`。`2D779` 直接写 `+5C=z`，`2D79B` 在 S≠100 时写 `+6C=z`，S=100 时恢复备份的 `+6C` 并清 scaleBase。若无已应用比例且 S=100，会跳过。不能将两个原值假设为 0 或相同。

### 3.3 Classic 调用约定和实参

`I:7FEEA..7FF71` 封装直接调用，`I:8065D..80689` 返回首槽。按 x86-64 SysV，外层参数为 `RDI=处理器操作数, RSI=args, EDX=槽数, RCX=result`，内层处理器只需 `RDI=&ctx`。`I:7FF48..7FF5C` 先与 `I:17F9D0` 做 XOR，再加 `0x400000` 进入处理器。表中 G 地址由本版处理器指令和散列独立确认，未观测运行时掩码值。调用处装入的是处理器操作数，表中 64 位散列用于识别。没有把两者混用。

```c
struct NativeCtxObserved {
    uint64_t *args;          // +00
    uint64_t *result;        // +08
    int32_t slotCount;       // +10
    uint8_t zeroTail[52];    // +14，包装器清零到 +47
};
// handler(NativeCtxObserved *ctx)，业务结果由 ctx->result 返回。
// ped[2] 占两个连续的 64 位槽。h 为 collection 句柄，story 和 slot 为 32 位键。
```

以下名称沿用本地 TSV 的推定语义。除最后两行建议核验项外均用于上文或下文调用链。每个散列在对应处理器内可按“小端 imm64 起点”回查，例如 G:`06C7C24C` 的 `movabs rcx,6471F11FF69D8A77h`。实参以本地 v0.7 调用点为准。

| TSV 行 | 处理器名称 | native hash | G 入口 | G imm64 起点 | 观察到的槽位或用途 |
|---:|---|---|---|---|---|
| 2687 | `PLAYER_PED_ID` | `6471F11FF69D8A77` | `06C7C1D0` | `06C7C24E` | `() → ped[2]` |
| 1040 | `PLAYER_ID` | `26A8372BB81C7A4F` | `06C7C550` | `06C7C58B` | `() → player` |
| 2869 | `_GET_PLAYER_CHARACTER_HASH` | `6BB683FC651CCE47` | `06C7C8D0` | `06C7C982` | `(player) → 主角键` |
| 2887 | `GET_ENTITY_COORDS` | `6C660BB25792A0F9` | `06B5D2E0` | `06B5D3D7` | `(ped[2],1) → xyz，取样前检查` |
| 6495 | `_REQUEST_OUTFIT_COLLECTION` | `F3C87E2F9F2FF6B1` | `06BAEFA0` | `06BAF017` | `() → h` |
| 4786 | `_COPY_PED_OUTFIT_TO_COLLECTION` | `B50C7619AE6B8700` | `06BB2990` | `06BB2AF1` | `(ped[2],h) → bit0` |
| 28 | `_REMOVE_OUTFIT_COLLECTION_ITEM` | `015459341C6A1F83` | `06BB1940` | `06BB1995` | `(h,item)` |
| 2991 | `_INSERT_OUTFIT_COLLECTION_ITEM` | `702229C7017811F7` | `06BAF1D0` | `06BAF258` | `(h,item + (state << 32))` |
| 6751 | `未命名 · 就绪检查` | `FCB8DFE9665755DB` | `06BADD30` | `06BADDC3` | `(key64,key32) → ready bit0` |
| 1389 | `_APPLY_INVENTORY_ITEM_TO_PED` | `33E80177B03DA5B6` | `06BACBF0` | `06BACE57` | `(ped[2],key64,key32,0) → bit0` |
| 3740 | `_RELEASE_OUTFIT_COLLECTION` | `8D7FC24751107432` | `06BAEEA0` | `06BAEF88` | `(h)` |
| 5241 | `_COPY_APPEARANCE_OF_PED_TO_OUTFIT_COLLECTION` | `C4A66B60B1AB2291` | `06BB3BC0` | `06BB3D1E` | `(ped[2],h) → bit0` |
| 6795 | `_COPY_OUTFIT_COLLECTION_TO_PERSCHAR_OUTFIT` | `FE3B247C095DE5E5` | `06BB3D40` | `06BB3D8A` | `(story,h,slot) → bit0` |
| 385 | `_GET_HANDLE_OF_PERSCHAR_OUTFIT` | `0E21C2761D0FB0EB` | `06BB1360` | `06BB13D6` | `(story,slot) → handle` |
| 5010 | `_SET_HANDLE_OF_PERSCHAR_OUTFIT` | `BCDD1890C94DD6E5` | `06BB19B0` | `06BB1AD9` | `(story,h,slot)` |
| 705 | `_GET_ACTIVE_PERSCHAR_OUTFIT_HASH` | `191BF9A5317725A0` | `06BADB30` | `06BADBE4` | `(story,0) → slot` |
| 33 | `_COPY_PED_BASE_OUTFIT_TO_COLLECTION` | `01905CE10F8F2159` | `06BB4460` | `06BB45C1` | `(ped[2],h) → bit0` |
| 4572 | `IS_PLAYER_SWITCH_IN_PROGRESS` | `AD6886E212DF34E0` | `06CD5770` | `06CD57D5` | `() → 切换标记 · 建议核验` |
| 5839 | `_GET_PARTNER_PED` | `DA47D31E9BE29968` | `06C7C390` | `06C7C4BC` | `() → 伙伴句柄 · 可选核验` |

**一次 Classic 变化的路径。**

1. `I:84BEC..84C1A` 预先更新上次值，把 BASE `44E21C90`、选中 ITEM、`counter+45` 分别写入 `183470/17FE78/17FE90`。排队成功不证明应用成功。
2. `I:8285D,82899,8293B,82995` 执行资格检查、解析目标、申请临时 collection 并复制当前外观。`I:88AA0` 在默认目标下经 `85884` 取玩家，其他目标模式可能解析不同实体。`I:829BA,829E7` 还经过集合整理辅助函数。`I:82A7E` 以运行 VA `0082DEB0`（G:`0042DEB0`）解 ITEM，按 `+18` 找同类。`I:831EA,8324C,832A6` 对旧项执行删除、对新 ITEM/BASE 执行插入。Mandy 的现有钩子恰好位于这个查询函数内部。
3. `I:83391..833AD` 调 VA `06048470`（G:`05C48470`），可见参数为 EDI=h、ESI=6，另有清零的栈参数区。成功后复制槽头和目标句柄供后续回调使用。未从调用点臆定完整 C++ 参数类型。`I:8278E..827F7,82B97..82BD8` 检查资源就绪、重新确认目标句柄、应用并释放。等待分支以 `0x12D` 个计数为界。应用成功再次设置 `counter+45`。已有 `I:88B67` 在特殊多目标模式会向其他匹配实体转发，Lucia 单人实现应排除此行为。
4. `I:83B44..83BAB` 到期且没有待处理条目及相关事务时清提交计时并重新获取**当前**玩家。`83C7E` 前检查替身状态、模型 GUID 和主角键。软替换时有 `I:12DA57` 的跳过日志。`83CC2..83D39` 分配临时集合，以 `06BB3BC0` 复制当前外观。`83D43..83E2D` 还会检查缺失的必要条目并记录 `look commit dropped`。`83E48..83EA0` 将 `(story,h,0x3DB5F65A)` 交 `06BB3D40`，再释放。G:`06BB3D5F..06BB3D79` 读取三个低 32 位槽，调用 `05C77530`，返回布尔结果。`I:83EB2` 的日志带独立 copy、set 状态。仅遇到复制成功、设置失败且目标句柄为 −1 时，`83EF1..83F5E` 申请并登记句柄再重试一次。
5. 设置成功后 `I:83F63..83FEF,8441B..8445C` 检查活动服装键。仅当它是 `0x9D26590D`，才复制 base outfit 并尝试向这个槽提交服装。其他槽有单独的跳过日志。外观记录和服装记录不应混为一项。

**持久化边界。** Kept in your save 表示存在游戏内 PersChar 外观提交路径。未看到该滑块在提交后同步写入某个磁盘存档文件的证明，也没有保存后重载的样本。Until game restart 的 F、W、S 路径保存两个进程内会话快照并按条件重放，未看到这些数值进入上述 ITEM 队列。后续独立的游戏保存行为能否捕获外观副作用仍须实测。提交等待期内会重新取当前角色，不能用最初选中控件时的角色代替提交瞬间的验证。

### 3.4 两种重置的真实差异

- **Reset fine sliders** 在 `I:FC3A0` 为动作 `0x4C`。`I:E3398` 置 `18966C=1`。`2D1A0..2D1E4` 清 W0/W1，S 回 100，循环只清 `0x90` 字节，即 F00–F35 的 36 个 int32。通过已应用位回写各自基线。`2D1E4..2D201` 的另一个标志 `191BD0` 管理两个头部通道，不属于本动作。
- **Reset body** 在 `I:D1F4C..D1F60` 构造 `0x0000000F00340000`，即动作 `34h`、参数 15，`E38D2` 所在分支转入服装请求。`30598..305BD,3072E..3073B` 将 15 映射为 −6 并进入状态 2。`2F42A..2F434` 调 `8B84D`。`8BA2C..8BA43` 走基础服装恢复辅助 `88213`，可取缓存或模型首套请求。`8C2BF..8C32B` 逐一核查原装备的类别是否在 `141F70` 的 39 个键中，命中才调用 `06BB1940` 移除。随后走服装申请和应用流程。`2F589..2F65E` 在 −6 的收尾支路请求重新扫描、写 `counter+45` 并置细调清零标志。该收尾还可由失败路径进入，不能把清标志视作所有操作成功。
- 因此 Reset body 可能改变持久角色外观。它不等价于恢复用户进入编辑器前的每个 ITEM、state 与浮点值。内存模式回滚只能用自行捕获的同实例基线。


## 4. 仅作用于 Lucia

### 4.1 把模型、人物档案和剧情角色分开

P 的 `0x1380000` PSO 内，类型 `EB66D086` 步长 `180`，`+0` 为 64 位模型键，`+8/+C` 为两个同值模型名散列。`+174` 的字段键 `DC3DFE39` 对应 PedProfile。`+18` 虽然在这两行也出现相同值，字段键 `877619B0` 属于 LocoArchetypeGroup。剧情角色键来自另一域。

| 模型 | P 行首 | 模型键 / 运行时 model+60 | 模型名散列 | PedProfile | 剧情键 |
|---|---|---|---|---|---|
| player_story000_00 · Lucia | `143D4C0` | `6B13B6B43F959856` | `E472B687` | `2FE5AF54` | `D058819F` player_lucia |
| player_story000_01 · Jason | `143D640` | `FBF1DAE41545B75D` | `AE2449EF` | `257E5BAC` | `072B3FF4` player_jason |
| cs_mandy · 供体 | `13F24C0` | `95460BFDB3907738` | `D7C0CDFF` | 不作匹配 | 不作匹配 |

原始交叉证据包括 `tmp_outfit\archive_index_entries.tsv:5484,4911` 的两份 #kit、`hashes_d.tsv:2361`、`hashes_0.tsv:48001` 和 G 中的分支。旧 `mandy-face-ps5\docs\RE_EVIDENCE.md:201,227` 的 `0xAF6FA73E` 在本次 P 和 G 全文件按 LE32 各为 0 命中。不能将它用作该版本的玩家模型比较值，也不能用 Mandy 头部标签 `66306975` 判定演员。

```asm
G:01AC5302  mov rdx, [rip+...]           ; -> G:0DCDBCB0
G:01AC5312  mov rdx, [rdx+20h]          ; 两级均有空检
G:01AC531F  mov rdx, [rdx+60h]
G:01AC5323  movabs rsi, 6B13B6B43F959856h
G:01AC532D  cmp rdx, rsi
G:01AC5330  je  01AC5645h               ; mov r12d,2FE5AF54h
G:01AC5336  movabs rsi, FBF1DAE41545B75Dh
G:01AC5340  cmp rdx, rsi
G:01AC5343  jne 01AC6424h
G:01AC5349  mov r12d,257E5BACh
```

原菜单 I:`88F17..88F82` 先执行 PLAYER_ID、主角键读取。返回为两位主角之一时直接接受，其他结果才用上述模型值回退。I:`2CC94..2CEB2` 依 ped 地址和模型变化选择会话。**只照抄这个回退会放过角色与模型暂时不一致的情况。** G:`06C7C8F9..06C7C95D` 从当前 ped 的 `+9C` 经 `0061F250` 和实体记录取剧情键。静态验证可用作正向匹配的独立证据。

### 4.2 推荐的实例门控

1. **仅活动玩家为默认值。** 必须是 `ptr(B+0DCDBCB0)` 当前所指的实体。确认指针有效、世代未变、模型键为 Lucia、剧情角色键为 `D058819F`，且无全身替换。拒绝 Jason、NPC、剧情替身、任一条件缺失或矛盾的实例。原版 `G:0113C28C` 首 5 字节应为 `E8 0F 21 00 00`。Mandy 目前仅发出警告，体型模块建议单独停用。
2. **切换屏障。** G:`06CD578B..06CD57BD` 读 `s=u32(B+0C160120)`。s=3、4、5 分别从 G:`09E58228` 取 `150,1C0,290`，其他取 `10`。`u8(B+0C160120+selected+38)` 非零就暂停并丢弃排队中的目标。G:`05D894F0..F2` 能以空指针调用 `029DC830`，其 `029DC839..843` 将全局地址交给 `00879890`，`00879A0E` 写入引用。重生、切换或重新流入后不能沿用旧指针。
3. **实例与反向归属。** G:`01642400`、`022C7110` 分别以 ped 和角色键查同一张玩家表。`S0=ptr(B+0C31F340)`，`S0+148/+150` 为组数和组指针，每组 `1710`，记录 `group+10+slot*170`。`0164249B..E8` 校验记录 `+8` 的紧凑句柄及实体地址，`022C71A1` 比较记录 `+14` 的角色键。要求两个查找返回同一有效记录。失配或未能确认表覆盖时跳过。另可在 `G:06BAEB1B` 对应的服装路径检查所有者，详见下段。
4. **流入的非活动伙伴。** 只考虑明确的伙伴记录。G:`06C7C3C4..06C7C428` 以 `u32(S0+138)` 从 `T=ptr(B+0DCEC720)` 查表，`T+18/+20` 为桶数组和桶数，链节点为 `key+0, value+8, next+10`。读 `h=u32(ptr(value+38)+1B0)`，排除 `1FFFF`。`06C7C455..4A8` 取 `pool=ptr(B+0DCECE80)`，`i=h&1FFFF`，`m=u32(ptr(pool+20)+4*i)`。要求 `(~m & u32(pool+28))==0` 且 `(m&07FE0000)==(h&FFFE0000)`，实体地址为 `ptr(pool)+i*u32(pool+8)`。还要通过上述同记录与 Lucia 模型核验。该伙伴路径是可选设计，已知菜单的细调入口使用活动玩家。仅按全池搜索相同模型会误中分身。
5. **组件一致性。** G:`06BAEB1B..06BAEB4D` 把 `u32(ped+9C)` 交给 `00585520`。该函数要求 `(h&3E0000)==60000`，由 `n=u16(ptr(B+0DCECE58)+2*((h&1FFFF)*u32(B+0DCECE4C)+7))` 选出组件，排除 `FFFF`。令 `D1=ptr(B+0DCECE68)`，`A=ptr(D1+70)+n*u64(D1+78)`。要求 `u32(A+154)≠0` 及 `(ptr(A+8)&~0xF)==ped`，见 G:`02C356CC..EB`。`O=ptr(ptr(A+158))`，`O+3E0` 的装备键和 `O+184` 的资源槽可作变化信号。A、O、3.1 的 C 是不同对象。缓存键至少绑定进程代际、实体句柄、模型、C、描述符表和 V。写入及恢复前分别重验。

### 4.3 换装、过场与重载

**资源证据。** K 内 `2D497CDB=4C084491` 标记 BodyShapePreset。沿 `VARIATION.includes` 可到以下三个局部预设。P 的 `1040000` PSO 中，Lucia 的 272 套衣装有 257 套只连 A，1 套只连 B，1 套只连 C，3 套连 A+C，10 套未在本 #kit 的递归范围内找到标记。P:`10C235C` 的 Scale 约 0.942，P:`10C39BC` 约 0.913，不能替代运行时 `+5C/+6C` 基线。

| 预设 | K 中 variation @ FO | ITEM @ FO | 标签 36313CC7 的值 @ FO |
|---|---|---|---|
| A | `9A87447A @ BA640` | `9D40F390 @ 89960` | `63C708E9 @ AEC4C` |
| B | `6447F230 @ BA690` | `22A15897 @ 899B8` | `95072AC5 @ AEC80` |
| C | `DC01F3A7 @ BA6E0` | `EDEC524E @ 89A10` | `23F6D1D6 @ AECB0` |

`packs_concat.rpf` 中另一角色 `ag_tss_player02_f_00` 在 FO `0DFB6740/0DFB1A50/0DFB45AC` 也有 A 的三个值。`a_f_m_aa_corporate_formal_mixed_high_00` 在 `0093EC40/00944628` 复用 C 的 ITEM 与标签值。共享资源不能作为 Lucia 独占门控。G:`02C35873..02C3589A` 还可在外观处理过程中重新取得通道组件。以上能证明依赖关系，不能判定每个事件具体改写哪些通道。

| 事件 | 样本可证行为 | 仍待实机检验 |
|---|---|---|
| Lucia ↔ Jason | 选择两份分离的会话记录，实体或模型变化后重新装载。 | 旧实例存活时间、同帧切换、延迟提交跨角色和伙伴可见效果。 |
| 换装 | 等待服装队列、重探能力、按需重捕获。服装可包含不同预设。 | 同一组件地址下哪些基线会改变、细调是否短暂回弹。 |
| 过场 | 模型及组件可能不通过上述检查。未得到覆盖所有过场的单一标志。 | 同模型过场分身及原玩家被隐藏时的归属。 |
| 死亡与重生 | 全局引用可清空或重设，原数值缓存仍属菜单进程。 | 新代际何时可用、自动重放是否符合预期。 |
| 读档与重启 | 进程内记录可跨同进程换人或重绑保留，重新初始化工作区会清零。Classic 有角色记录提交。 | 同进程跨存档是否串值、自动保存和重启后实际外观。 |

静态结果不能保证外部“读到 Lucia → 再写”的时间窗内对象不会被回收。需要绝对排除写到 Jason 时，优先使用有对象生命周期保证的游戏内更新阶段，未取得该保证前只读。


## 5. 共存检查

以当前检出的源文件为准。仓库快照为 `gtavi-ps5-qol-payloads@dd8dbf9`、`gtavi-ps5-native-subs@0592510`、`ps5-pc-mvfg@c825951`、`ps5-veyra-study\ps5-mvfg@ef0ed74`。以下均为 G 相对地址，单点后的斜线表示十进制字节数。

| 模块 | 相关占用或观察到的落点 | 原始来源 |
|---|---|---|
| Mandy 1.1.0 | `0042DF66/8` 实际写宽，跳转 5 B。`[08F6A980,08F6ABC0)`，`[0E7C5600,0E7C5900)` 保留。 | `mandy-face-only/src/mandy_patch_spec.h:6–30,111–131`，`mandy_face_only.c:574–590,624–685,734–744`，`cave_42deb0.S:8–24` |
| gtavi-subs | 临时桩历史落点 `[08F69BC0,08F69FC7)`，`[0E7C5B00,0E7C5C00)` 邮箱，`[0E7C5C00,0E7C5E30)` handoff，`0A3EB6C0/8`。 | `gtavi-ps5-native-subs/src/ps5/gtavi_handoff.h:36–51,75,89–153`，`gtavi_subs_loader.c:781–844,905–982`，该仓库 `README.md:46` |
| ps5-mvexport | 历史桩 `[08F6B000,08F6B814)`，数据 `[0E7C7000,0E7C7258)`，`0A3EB6C0/8`，`0A34C4A8/8` 或 `0A34C548/8`。可选输入节奏处理还会操作 `0A3EA780/8`。 | `ps5-pc-mvfg/ps5-mvexport/mvexport_mod.cpp:74–85,535,553–558`，`antilag_mv.h:10,323–338`，`ps5-veyra-study/scratch-tmp/gtavi-subs-probe/phase2c/export-evidence.txt:31,35–37` |
| mvexport 图形补丁 | `062EADC0/18`，以及各 8 B 的 `00C7A3E1,00C7A627,0148F3B7,064A230E,067A2CF2,08480DE4,084811D7,085443A4,08B032EC,08B03968`。 | `mvexport_loader.c:30–31,190–205,226–255`，`ps5-veyra-study/ps5-mvfg/native/one/game_patches.h:64–75,216` 中 gp_l3 的 VA 已减去 `400000` |
| gfx-unlock | `03F73560/8`，`[08F6BC70,08F6BDD0)`，`[0E7C5910,0E7C5A70)`。 | `gtavi-ps5-qol-payloads/gfx-unlock/src/preset_layout.h:6–24`，`gfx_unlock.c:535–555` |
| VI-Patch 40 FPS | `0ABAB4A0/4,03F73EF3/8,041EC831/8,040D2BE1/7,03F73E51/6,03F73E57/7,040D2BC8/7,0E3BE220/4,0E7BBB08/1`。按当前 g40 取值。 | `mandy-face-ps5/third_party/VI-Patch/src/patches.h:290–298`，`vipatch.c:2821–2824`。Mandy 头文件里的 `0ABBBA60,02DC0583` 是旧标记。 |
| VI-Patch 120 Hz | `[08F6BE00,08F6BEF0)`，`[0E7C7E80,0E7C7EC0)`，`0A3EAA00/8`。保守纳入 `0A3EAA28/8` 与 `0A3EAAB8/8`，该源码的再挂钩循环条件为 `i<0`，不会进入。 | 同上 `patches.h:32–33`，`vipatch.c:768–810`。VideoOut SetFlipRate 与 AGC SetFlip 为不同槽位。 |
| anywhere-outfit | 只读注册表 `0AB70CD0`。GameModes `17CA1D94` 脚本内偏移 `24C245/14,2D67E5/3,0081FD/2,0D927A/2,19CC92/3`，另恢复旧 `26DE72/2`。 | `gtavi-ps5-qol-payloads/anywhere-loadout/src/anywhere_outfit.c:70–79,100–105,125–130,150–155,174–179,467–516,580–585` |

**地址结论。** 用 `max(startA,startB)<min(endA,endB)` 比较上述固定和历史区间。跨模块已有交集是字幕与导出器的 `[0A3EB6C0,0A3EB6C8)`。脚本调用点 `[06C7C1FB,06C7C200)` 与表列范围不相交，setter 是调用目标，无需改写其指令。若把完整 Leonida 的输入钩子也移入，会额外触及 mvexport 可选的 `0A3EA780`。本方案不复用该输入钩子。

- 任务书的 `08F69300` 是动态分配池 `[08F69300,08F6C000)` 的下界。见 `ps5-veyra-study/ps5-mvfg/native/one/cave_layout.h:20–23`。分配池覆盖若干现有代码洞，历史落点不构成未来排他保留。
- 实际 M 中 FO `18440` 与 `mandy-face-ps5/build/cave_42deb0.bin` 的 523 字节逐字节相同。旧 README 的 500 B 和汇编注释的 416 B 已滞后。1.1.0 控制块按 `0x60+17*0x20=0x280`，尾界 `0E7C5880`。整洞按 576 B 填充和清零，BSS 保留仅余 128 B，距 gfx 的下一个保留区只有 16 B 间隙。不要把空尾塞入额外回调或两份状态表。
- 纯实例数据方案新增固定游戏代码、GOT、静态 BSS 占用均为零。若使用游戏内回调，需另有独立的运行时存储和经验证的调用点所有权。本文没有选定新的固定跳板或 BSS。不能从静态不相交推导实际调用顺序、动态分配、换装重建与旧模块全程无冲突。

## 6. 推荐的最小实现

### 6.1 范围与可行性

| 目标 | 单靠外部数据访问 | 选择 |
|---|---|---|
| 读取身份、枚举通道、显示当前值 | 足以读取，需确认对象在两次采样间未变化。 | 先做只读监测。 |
| S 比例 | 地址和公式明确，可写两个 float。两个字段的原子一致性和实体寿命没有自动保证。 | 受同一门控保护，先验证重新绑定和恢复。 |
| F00–F35、W0/W1 | 当 `+F1≠0` 且探测表和有序表均命中同一 V 索引时，数值结果可由外部 float 写模拟。 | 需要完整处理缺键、表更新或严格身份保证时，在有生命周期保证的游戏阶段调用 setter。 |
| Classic 的 C00–C38、Reset body、写入剧情角色 | 现有 `phys_rw/mdbg_copyin` 可以搬运字节，不能独立执行资源请求、回调、锁和提交。 | 忠实复现需要游戏线程调用能力。已有可复用的安全调度器可免增钩子，当前 Mandy 代码未提供这类调度器。 |

`mandy_face_only.c:316–380` 的读写与回读验证可作为读取基础。`510–556,939–998` 的扫描以衣橱槽和开关为中心。`cave_42deb0.S:8–24` 只接收 `ITEM_Slot*`、桶与元素位置。不能在该查询钩子里再进入衣橱 native，也不能依据命中某个 ITEM 判定当前演员。`MANDY_RF_BODY_ALBEDO` 只处理贴图，保持原职责。

### 6.2 配置与工作流建议

在 `/data/mandy-face/config.txt` 保留既有 `enabled` 和 `unhook_and_exit`，增加下列独立键。示例为建议的下一阶段配置，当前版本尚不解析。

```ini
body.enabled=0
body.mode=session
body.target=active_lucia
body.size_percent=100
body.fat_percent=0
body.muscle_percent=0
body.f02=0
body.lan=0
```

- `body.f00` 至 `body.f35` 依表 2.4 解析。缺省分项继承相应全身值或 0，明确配置的分项优先。该配置优先级是设计选择，可避免重读配置时反复覆盖分项。只接受整数和表中范围、步长，拒绝整批非法更新并保留上一个有效版本。所有值按一份快照发布。
- 第一版保留 S、W0/W1、F00–F35。C 类可展示只读当前档位。对 C 类进行预览时，必须先证明临时应用不会写入角色记录或被自动保存。无需复制整个菜单。排除 `PersChar` 写入、全局 ITEM 修改和 `Reset body`，并保留独立的“撤销本次调整”。
- 建议将解析、配置热重载、日志及可选网络输入放在 Mandy 侧。体型执行端只接收版本化数值和目标代际，在已确认的游戏更新阶段消费最新快照。每次重绑重建通道索引，不在帧回调内读文件或分配内存。没有安全回调时先以只读模式运行。部分通道不满足条件时报告缺失键和原因。
- 可选局域网调节默认关闭。启用后只接受配对设备的一组命名字段，限制频率、合并拖动、显示当前角色与“已接收 / 已应用 / 已跳过”状态。禁止提供任意内存地址、文件路径或 native 调用入口。配置落盘和实时预览分开。
- 安装前记录原配置及程序的绝对路径、大小、SHA-256 和备份。改动仅在后续实现中进行。执行时为每个代际保存首次 baseline、last 和拥有位。停用、换人或卸载前，先停收新请求，同一代际且现值仍等于 last 才恢复各通道，S 分别恢复 `+5C/+6C`。遇到外部改动、旧对象失效或槽被复用，放弃旧指针并记录未恢复项。先排空回调，再归还本模块确实拥有的资源。不可用强制写旧地址来承诺 100% 回滚。

### 6.3 待验证问题与验收矩阵

| 项目 | 必须采集的实机证据 | 当前状态 |
|---|---|---|
| 组件与通道 | 两次稳定采样中的模型、实体代际、C、F0/F1、两张表的匹配索引及 A/B 基线。验证每项可见性、端点、中点及回零。 | 结构和公式已取证，实例未采样。 |
| 画面和保存 | 同一姿态、同一衣装对照，观察形体、穿模和动画。使用隔离的可恢复存档验证手动保存、自动保存和重启。 | 无画面或磁盘证据。 |
| 角色隔离 | 连续切换、两人同屏、NPC 同预设、过场、重生、读档，记录每次命中与跳过，检查 Jason 与 NPC 未被写入。 | 静态身份来源已核对。 |
| 并发及回滚 | 与清单内模块同场，记录动态落点、输入与呈现钩子归属、换装期间队列、恢复前后字节和异常日志。 | 仅完成静态区间核验。 |

附加限制包括 v0.7 的完整 C++ 调试类型、细调键的原始开发者符号和剧情保存系统最终写盘时刻。本文只为能从机器码确认的字段和参数命名。新实现前应优先查明实际 Lucia 组件是否稳定落入直接写分支，以及目标阶段能否保证对象在整个更新期间存活。

## 附录 A · Classic 全部 ITEM ID，按界面值递增

P:`3C0000` PSO 根对象 `99E580`，`+8` 为 `cap=19827,count=19827,ref=4`，第 4 块始于 `3DC3E0`，ITEM 步长 `58`，类别位置 `+18`。在 39 类中命中 538 个条目。Build 的 `DD206574/C91CE06D/F8BE3FAF` 缺所需标签而排除。剩余 535 个唯一 ID 分成女性 Build 12、男性 Build 10，以及 17 类各 21、15 类各 6、6 类各 11。女性 Build 第 1 档 `4EEC8703` 在 P:`4D3B30`，`FA177698` 标签在 `B6C650`，值 `6D155A1B` 在 `6100CC`。以下每行按左列所示闭区间排列，跨行连续。每项可按 ID 在上述固定步长数组首字段唯一反查原始位置。

| 代码 | 菜单文本 | UI 值 | 顺序对应的 ITEM ID |
|---|---|---:|---|
| C00 女 | Build | 1…7 | `4EEC8703` `60B2AA8F` `9D40F390` `29A6278B` `0493F95D` `22A15897` `D3DD051D` |
| C00 女 | Build | 8…12 | `4F23A9D1` `E3213548` `595DFCFC` `7A9CF563` `C7AC1E45` |
| C00 男 | Build | 1…7 | `3D95302F` `D88FE72D` `BE8672B5` `AC77002E` `BE097CA3` `01B58F25` `154286CD` |
| C00 男 | Build | 8…10 | `8595C4C1` `D6304F1E` `4515B980` |
| C01 | Muscle look | 0…6 | `760DBFBE` `43C3DB2B` `5DEA1CD9` `736DC7E0` `25A4D131` `0FE625B4` `04200E28` |
| C01 | Muscle look | 7…13 | `6E69E2BA` `B237DD16` `A7FAEB7C` `7AE2E476` `A05D3961` `457B490A` `53386484` |
| C01 | Muscle look | 14…20 | `61270061` `8C7A5707` `9ACBF3AA` `F8C7F7AE` `957C3118` `901ED2BB` `C73AC0F2` |
| C02 | Forearm fat | 0…6 | `5C7C7244` `4E3DCB9D` `C4CD3892` `B0360BC4` `401CACBF` `55D45E0A` `22DF1F5D` |
| C02 | Forearm fat | 7…13 | `E06E1984` `4A8DF156` `AB85B1E4` `73042DB1` `FDC48C88` `304B6DF1` `1F79CDAE` |
| C02 | Forearm fat | 14…20 | `BD7B0612` `88699D38` `097E9BD8` `E056587C` `62FD5F28` `31E5F95A` `EE3791E9` |
| C03 | Neck muscle | 0…5 | `22FA097D` `2D3C0DB5` `7A8A216C` `4C57C780` `CD69FC43` `3B5365DB` |
| C04 | Muscle | 0…6 | `53F4F9B8` `900F9E51` `75D96B01` `D1812C67` `F63C6E35` `B452EB93` `A1264612` |
| C04 | Muscle | 7…10 | `B94A92DF` `B49B8869` `C9E0B64B` `DBAE3055` |
| C05 | Butt muscle | 0…5 | `5FC43DDB` `3C70EF3C` `E180D739` `4AD6AC1F` `E48058F0` `2DE666DB` |
| C06 | Hip muscle | 0…5 | `B4914774` `20D5BEF1` `39EAFC9B` `C9D80C77` `46370FEB` `AB0CE5D8` |
| C07 | Arm muscle (extra) | 0…5 | `5C398B98` `25386D04` `CC6EB932` `24F96806` `951EC607` `A74EBB70` |
| C08 | Upper thigh width | 0…6 | `FE029EE3` `E16C7C32` `E0CA00F5` `830441F3` `10AB62CB` `00FB4013` `E98904DF` |
| C08 | Upper thigh width | 7…10 | `A93712F0` `BC2D2C58` `86E0BE5C` `FF83119D` |
| C09 | Breast cosmetic volume | 0…6 | `43C60459` `9CEA2DD4` `0A4780C5` `8DCF88DF` `1592FCCF` `1CA109C3` `512C7F8D` |
| C09 | Breast cosmetic volume | 7…10 | `7AD9D1D3` `94E6FFFD` `8A0BE93B` `05F22A05` |
| C10 | Forearm muscle | 0…5 | `EDD14C8A` `6EA43D5E` `2D02BC5C` `44C4DC7C` `B74D436F` `0C24C77C` |
| C11 | Body fat | 0…6 | `810AE21C` `1BD112A7` `271CACA6` `16828A7A` `87C37056` `4F4DFE20` `36FAD0FE` |
| C11 | Body fat | 7…13 | `975690C4` `EDEC524E` `2DBD62D3` `00CC9F4B` `029A864C` `C8679107` `6624CB13` |
| C11 | Body fat | 14…20 | `C0177E17` `656A50C6` `DB2F3AF2` `4F4EA24F` `31C1E632` `14E8A1E0` `5FA94A74` |
| C12 | Belly shape (extra) | 0…5 | `DD6B31C0` `2484BC76` `8B938886` `A02925F9` `EFFBD5B5` `0F29664D` |
| C13 | Calf muscle | 0…5 | `BA26C63B` `C411AE2B` `8C15BC00` `28F2D850` `D760C515` `2B7DB278` |
| C14 | Shoulder muscle | 0…5 | `7E784350` `BFF1F698` `D39EA025` `57E6185A` `66A13844` `BEC15F6B` |
| C15 | Neck fat | 0…6 | `23CD389C` `066F791F` `871C7953` `07C1795F` `F40AD0F6` `35305228` `472B74DA` |
| C15 | Neck fat | 7…13 | `2A64BA2D` `63232AAD` `91050550` `CC1BE5C1` `61A642B9` `265A4ABA` `01D67BF7` |
| C15 | Neck fat | 14…20 | `F8D7E922` `AABED009` `96F9A79F` `4B5E0AA5` `02CCF820` `A2713B0E` `08D89AB2` |
| C16 | Back fat | 0…6 | `EFF80FDD` `F7F3B859` `5846EFEA` `04E549D0` `6DD01854` `6B9514FE` `0F0DEA89` |
| C16 | Back fat | 7…13 | `363ABA16` `0300D05B` `00CCCD13` `740776E6` `3DA66CA2` `32175688` `32D95948` |
| C16 | Back fat | 14…20 | `33185B2A` `6C15D080` `95BFA0BF` `6681DA2C` `72566EA5` `0E43AC21` `507502C0` |
| C17 | Thigh fat | 0…6 | `AE5CD45A` `65E96669` `5AF8CFE8` `ED696A27` `8A76A35B` `FB580CC8` `1020B55D` |
| C17 | Thigh fat | 7…13 | `E3A52D1F` `94BA9707` `5D6E2763` `5FCB936C` `111D886E` `E619434A` `EB20CC79` |
| C17 | Thigh fat | 14…20 | `78DBDD55` `778859CE` `534A1046` `AFE7C820` `D0857BC6` `7A003DD1` `59A1F2B7` |
| C18 | Upper arm fat | 0…6 | `550F62C7` `2295229B` `6FBBBDE7` `66592C6A` `B60E8237` `4DBCA9D5` `5200B37D` |
| C18 | Upper arm fat | 7…13 | `6A2764EA` `535C3858` `8D3200DF` `F8CD0EEB` `D72BA480` `969E1DEA` `0B028595` |
| C18 | Upper arm fat | 14…20 | `C4AE7C26` `E6343E11` `A6373898` `402E6B6C` `50278E9A` `43BF74AA` `FB969D19` |
| C19 | Hip fat | 0…6 | `8A20F7EF` `9B2C97B1` `49FAFAF7` `6634B4D2` `8081EE58` `A927382A` `55BC168D` |
| C19 | Hip fat | 7…13 | `537B1373` `7E496ECB` `A2632EDA` `67D1240A` `C568D313` `E50B1137` `EF2513C3` |
| C19 | Hip fat | 14…20 | `F2A89BE2` `59D3F793` `722CA710` `EFC1259F` `9E8401FE` `C22BB2BD` `9329C037` |
| C20 | Butt fat | 0…6 | `ACEA30CD` `D24CFE8D` `327041EA` `D8FF1FFD` `F8F84887` `E136982C` `68AC2A29` |
| C20 | Butt fat | 7…13 | `0959EAA2` `7835C27C` `97E8810D` `3519B9D9` `87704992` `1959E557` `614A7A97` |
| C20 | Butt fat | 14…20 | `01F83D44` `1D936876` `0FF1D707` `4216AF3C` `715E8F1F` `1FC7E8FF` `CCAB89E0` |
| C21 | Belly fat | 0…6 | `D850F1AC` `DC319BF7` `EB86BE41` `27F135A5` `BC186131` `4CCF78C9` `05A96D9A` |
| C21 | Belly fat | 7…13 | `C6C1EF24` `4A2EF8E4` `E661280A` `E602BD89` `507D342C` `84E79DEC` `DA8A2FC7` |
| C21 | Belly fat | 14…20 | `ABDC539C` `9A172612` `609C31B9` `5E42AC26` `E742BD00` `16EA241A` `C5C3AD9C` |
| C22 | Belly roundness | 0…5 | `88EDCBDF` `73064183` `D7680C95` `301A4048` `C7CD71D8` `D1B7EC38` |
| C23 | Breast lift | 0…6 | `51170DBC` `C7AA03BF` `7DA6F09A` `F3F84C6B` `4B63FC1D` `8A498CEB` `53F9A174` |
| C23 | Breast lift | 7…13 | `0C8A13CA` `0246007A` `C4308538` `1CF9908B` `C91BB188` `D495C9CC` `F0C68315` |
| C23 | Breast lift | 14…20 | `178BB5F3` `03AF8D5B` `A1C5CCDD` `EC20E0BA` `530FA87A` `88601232` `599BCFD4` |
| C24 | Upper arm muscle | 0…5 | `579064CE` `A9024134` `1D70A417` `EF4F4A05` `62F1A97C` `128A6180` |
| C25 | Belly muscle | 0…5 | `D4B52569` `C5591E92` `28CADF0C` `A3C60B08` `F10DB4EE` `07168619` |
| C26 | Thigh muscle | 0…5 | `CA9A0CEF` `37BD1CAC` `CEC44CD0` `D19DC1CF` `14D7CB92` `4DB43C13` |
| C27 | Chest fat | 0…6 | `7961F455` `448F47E1` `0FBBDB13` `D0B1DDF4` `079147B6` `50E95BC9` `E0621B4C` |
| C27 | Chest fat | 7…13 | `E1A19F27` `51F8FC3C` `C441E20C` `C1AB5A6F` `11C8CC14` `917F47D3` `B0B8830D` |
| C27 | Chest fat | 14…20 | `1D7862A3` `A968F6C6` `A595FD5C` `45593DC4` `D101D677` `840EBDCE` `3C950C9C` |
| C28 | Love handles fat | 0…6 | `60F230A5` `F08878E9` `D450919A` `5C732539` `EBD5C74C` `7FAB696D` `3845E72B` |
| C28 | Love handles fat | 7…13 | `8F911918` `0A287F71` `BEBC752E` `C275D7B4` `BCBDC322` `B323AEE6` `946DF4DF` |
| C28 | Love handles fat | 14…20 | `BECE486B` `90106548` `822A4874` `4CB3CEFC` `A45CFD31` `D179E3B2` `244D4DDE` |
| C29 | Calf fat | 0…6 | `BE9FF163` `EBD62FC0` `B1D3C7EC` `172D88AE` `FB971E2E` `A3DE6D52` `F4C409AC` |
| C29 | Calf fat | 7…13 | `2D29021D` `72F74860` `EC953A4A` `5F8CBAF6` `D5A26B69` `E2CF81E3` `AD2717EB` |
| C29 | Calf fat | 14…20 | `6F1721D8` `103E6500` `2A819682` `36CDAFFA` `A17D42F0` `6EA95C31` `4FCB2F11` |
| C30 | Shoulder fat | 0…6 | `B9F9B723` `041A18FF` `4929A8D5` `CF2D2CE2` `07E4A424` `A0FC5799` `55B34694` |
| C30 | Shoulder fat | 7…13 | `10BF34E5` `3E6C15D6` `1EB1D72E` `DD4657EB` `749EC04D` `EF691E9F` `69689CCC` |
| C30 | Shoulder fat | 14…20 | `6F1B9BC2` `A3608563` `CB67E3CD` `7CCDBEB2` `2D67258E` `CB306246` `1A9D67F6` |
| C31 | Butt volume | 0…6 | `9B52D743` `E3A5B95A` `76DC7729` `61E84F1D` `F2C26CAF` `E0B949C9` `4F49AC80` |
| C31 | Butt volume | 7…10 | `4FCCAE9A` `DBA1C2EE` `B9EB80AA` `2AA94B1D` |
| C32 | Breast size | 0…6 | `F952674D` `BD2201ED` `54AEAFA4` `0D4DA003` `729FF2A2` `4C982533` `D49F3457` |
| C32 | Breast size | 7…13 | `3A54FE6D` `32A6F6A9` `9ADB4624` `65FE1695` `03266A09` `1045854B` `E8AC2E5D` |
| C32 | Breast size | 14…20 | `A58D2940` `96DC8CFF` `F944E496` `9C73231C` `8418F394` `6B8D4395` `452EA98B` |
| C33 | Breast spacing | 0…6 | `347FC23F` `EF6238A7` `3AAE85BA` `0A53A625` `F8467E9F` `B88B8042` `29DFDF79` |
| C33 | Breast spacing | 7…13 | `FFF90C94` `E11DCB82` `DC3AC2DC` `A7CA9B1F` `AEC9523B` `C16B785B` `27F44263` |
| C33 | Breast spacing | 14…20 | `1283A1AE` `C9548BB9` `3FB179C9` `B959E9AC` `110CD8F4` `7E6AB08A` `74C897E3` |
| C34 | Chest height | 0…6 | `BB2F7204` `0A1E6220` `58157BCD` `2F1C72B8` `420A1643` `DAE385F0` `62EDB869` |
| C34 | Chest height | 7…10 | `9187134F` `03FF7512` `E5E43420` `D5E5C291` |
| C35 | Chest muscle | 0…5 | `54FB4746` `265CFFCD` `5BD25F27` `0B4B4C93` `49683EF3` `AE407E41` |
| C36 | Back muscle | 0…5 | `7EF83EF3` `5D4A9FF1` `52E888ED` `C2516E7D` `E0B6A8D3` `BB53D042` |
| C37 | Hip height | 0…6 | `A26315F1` `F21716C8` `A5AE809C` `A904805C` `60F504CE` `DA044454` `55E755A9` |
| C37 | Hip height | 7…10 | `B5BE17ED` `B98321B7` `9356D783` `5C3BD966` |
| C38 | Love handles muscle | 0…5 | `8CAC8378` `042BBBC9` `CEF84F6F` `E9C38BC1` `4CD94FAB` `41255628` |

## 附录 B · 自检和复核

使用 IDA Pro 9.1 无头模式、Hex-Rays 9.1、REA ELF notes、Python、Capstone 5.0.9、pyelftools 0.33、PowerShell 和本地 PSO 解析器。测试采用本次自编的 Python 断言和字节比较，未运行游戏。没有引入额外的运行时依赖。

| 检查 | 结果及限制 |
|---|---|
| `classic\catalog.py` 与 `tables.py` | 从原始 PSO 目录重建档位，将 535 个唯一 ID、原始文件位置、类别、排序和 Build 标签逐一回读。核对 36 个描述符的下限、单双通道和分组掩码。 |
| `gating\identity.py`、`outfits.py`、`overlap.py` | 核对模型记录、衣装关联及跨 #kit 复用。解析输入使用 `D` 同级 `asset-analysis\inspect_packs_metadata.py` 与 `inspect_kit.py`。 |
| `verify.py` | 从 Markdown 回读 Classic 44 行、Fine 39 行、78 个不同绑定、附录 82 行共 535 个 ID。核对 19 个 native 的入口与立即数、G 的两条 RELA、原脚本 call 和细调 setter、L/I 边界及 SHA。对 41 项已有或可选范围加脚本调用点，共 42 项做两两交集检查，只有第 5 节记录的一个跨模块交集。 |
| 工具诊断 | G 标头中的节表位置 `28D82AB8` 超过当前转储文件长度，pyelftools 遍历到 dynamic 时无法读取 section 0。G 改以原始程序头和界内偏移验证，未依赖该节表。IDA 日志提示将 I 的 `.rodata` 按名称视为只读，而承载段有写权限。表和常量已对照原始字节与使用指令，未假设运行时恒定。IDA 退出码 0，收尾日志含 `[MCO] Server not running`，本次取证走批处理，未使用该服务。 |

只保留原始文件也可按以下最小步骤复核表位置。示例仅从命令行指定的本地样本读取字节，不运行 ELF。

```python
import hashlib, struct, sys
from pathlib import Path

raw = Path(sys.argv[1]).read_bytes()
menu = raw[0x943AE0:0xAC1B00]
assert hashlib.sha256(menu).hexdigest() == "25a10ac25e0da102a5dabb75e4cc10f84db4b9fea51515f01c38c3a915804608"
def read(fmt, va):
    return struct.unpack_from("<" + fmt, menu, va + 0x1000)

order = read("51b", 0x1515F0)
assert sorted(i for i in order if i >= 0) == list(range(39)) + [63,70,79,92,93]
for i, cat in enumerate(read("39I", 0x141F70)):
    name = 0x1539E8 + read("i", 0x1539E8 + 4*i)[0] + 0x1000
    print(i, hex(cat), menu[name:menu.index(b"\0", name)].decode("ascii"))
for r in range(47):
    kind, label, value, lo, hi, step = read("QQQiii", 0xFC2A0 + 64*r)
    if kind != 3:
        continue
    name = label + 0x1000
    print(r, menu[name:menu.index(b"\0", name)].decode("ascii"), hex(value), lo, hi, step)
    if 0x191BE0 <= value < 0x191C70:
        i = (value - 0x191BE0) // 4
        a, b, group, lower = read("IIBb", 0x14E320 + 12*i)
        assert lower == lo
        print(i, hex(a), hex(b), group)
```

### 临时目录

以下文件均留在任务书指定范围供协调方核对。工作区根目录原已存在。报告为唯一新增的正式交付文件。

- `<scratch>/leonida-body-re/`，内层 ELF、IDA 数据库、分析日志、反汇编、表格和自检脚本。
- `<scratch>/leonida-body-re/classic/`，Classic 目录重建及原始偏移映射。
- `<scratch>/leonida-body-re/gating/`，身份、衣装和共享预设复核脚本。
- `<scratch>/leonida-body-re/deps/`，本次隔离安装的分析库及其包子目录。

