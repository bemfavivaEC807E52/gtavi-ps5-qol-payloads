#!/usr/bin/env python3
"""Offline verification against the supplied PPSA38500 01.002.001 analysis dump."""

from __future__ import annotations

import argparse
from hashlib import sha256
import json
from pathlib import Path
import re
from struct import iter_unpack, pack, unpack_from
import sys
from xml.etree import ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
EBOOT_SHA256 = "3bda2e2c441e2a2e4415d0a7bc5b1a40b43d4f18d4b79d87cc1b8883f4dcb71f"
FIELD_PATTERN = re.compile(
    r"^FIELD\((\w+),\s*(0x[\da-f]+),\s*(0x[\da-f]+),\s*(0x[\da-f]+),\s*"
    r"([14]),\s*([012]),\s*(QUALITY|RT_QUALITY|BOOLEAN)\)$", re.M
)
XML_NAMES = {
    "AlphaShadowQuality": "shadowAlphaShadowQuality",
    "GrassShadows": "shadowGrassShadows",
    "RayTracedDirectionalShadows": "rtDirectionalShadows",
    "RayTracedLocalShadows": "rtLocalShadows",
    "RayTracedLODLightShadows": "rtLODLightShadows",
}
VARIANTS = (
    ("sr_tracing", 0x063254C4, 0x0632550C, 0x063254FE, 0x06325547, 0x0632554D),
    ("indirect_diffuse_lighting", 0x062FE5FB, 0x062FE640, 0x062FE632, 0x062FE67B, 0x062FE681),
    ("indirect_light_probes", 0x0299833D, 0x0299834B, 0x02998352, 0x02998359, 0x02998362),
    ("shadowmask", 0x03949B91, 0x03949B8A, 0x03949B7C, 0x03949B98, 0x03949B9E),
    ("rtdirectionalshadows", 0x0299DE87, 0x0299DE80, 0x0299DE76, 0x0299DE8E, 0x0299DE94),
)


class VerificationError(ValueError):
    pass


def require(condition: bool, message: str) -> None:
    if not condition:
        raise VerificationError(message)


def ranges_overlap(a_start: int, a_end: int, b_start: int, b_end: int) -> bool:
    return a_start < b_end and b_start < a_end


class Elf:
    def __init__(self, path: Path):
        self.data = path.read_bytes()
        require(self.data[:7] == b"\x7fELF\x02\x01\x01", f"{path} is not a little-endian ELF64")
        self.kind, machine, version, self.entry, phoff, self.shoff = unpack_from("<HHIQQQ", self.data, 16)
        require(machine == 62 and version == 1, f"{path} has the wrong CPU or ELF version")
        phsize, phnum, self.shsize, self.shnum = unpack_from("<HHHH", self.data, 54)
        require(phsize == 56 and phnum > 0, f"{path} has an unexpected program header format")
        self.programs = [unpack_from("<IIQQQQQQ", self.data, phoff + i * phsize) for i in range(phnum)]
        self.loads = [entry for entry in self.programs if entry[0] == 1]
        require(all(offset + size <= len(self.data) and size <= mem
                    for _, _, offset, _, _, size, mem, _ in self.loads), f"{path} has a truncated LOAD")

    def read(self, va: int, size: int) -> bytes:
        for _, _, offset, start, _, filesz, _, _ in self.loads:
            if start <= va and va + size <= start + filesz:
                begin = offset + va - start
                return self.data[begin:begin + size]
        raise VerificationError(f"RVA 0x{va:x} has no file-backed range of {size} bytes")

    def number(self, fmt: str, va: int) -> int:
        sizes = {"B": 1, "H": 2, "I": 4, "Q": 8}
        return unpack_from("<" + fmt, self.read(va, sizes[fmt]))[0]

    def string(self, va: int, maximum: int = 128) -> str:
        return self.read(va, maximum).split(b"\0", 1)[0].decode("ascii")

    def relative_relocations(self) -> dict[int, int]:
        dynamic = next(entry for entry in self.programs if entry[0] == 2)
        raw = self.data[dynamic[2]:dynamic[2] + dynamic[5]]
        tags = {}
        for tag, value in iter_unpack("<QQ", raw[:len(raw) // 16 * 16]):
            if tag == 0:
                break
            tags[tag] = value
        require(tags.get(9) == 24 and 7 in tags and 8 in tags, "Missing ELF64 RELA tags")
        return {dest: src for dest, kind, src in iter_unpack("<QQq", self.read(tags[7], tags[8])) if kind == 8}

    def symbol(self, name: str) -> tuple[int, int]:
        require(self.shsize == 64 and self.shoff + self.shnum * self.shsize <= len(self.data),
                "ELF has invalid section headers")
        sections = [unpack_from("<IIQQQQIIQQ", self.data, self.shoff + i * self.shsize)
                    for i in range(self.shnum)]
        table = next(section for section in sections if section[1] == 2)
        strings = sections[table[6]]
        names = self.data[strings[4]:strings[4] + strings[5]]
        for index, _, _, _, va, nbytes in iter_unpack("<IBBHQQ", self.data[table[4]:table[4] + table[5]]):
            if names[index:].split(b"\0", 1)[0] == name.encode("ascii"):
                return va, nbytes
        raise VerificationError(f"ELF symbol {name} missing")


def disassemble(dis, image: Elf, address: int, count: int = 1):
    result = list(dis.disasm(image.read(address, 15 * count), address, count=count))
    require(len(result) == count, f"Cannot decode {count} instruction(s) at 0x{address:08x}")
    return result


def show(insn) -> None:
    print(f"  {insn.address:08x}  {insn.bytes.hex():<28} {insn.mnemonic:<8} {insn.op_str}")


def verify_code(eboot: Elf, payload: Elf, dis, x86, layout: str, patches_xml: Path,
                occupied_map: Path, cave_bin: Path | None,
                cheats_json: Path | None = None) -> dict[str, int]:
    c = {name: int(raw, 0) for name, raw in re.findall(r"^#define\s+(\w+)\s+(0x[\da-f]+|\d+)u?$", layout, re.M)}
    signatures = {}
    for address, binary in re.findall(r"SIGNATURE\((0x[\da-f]+),\s*([0-9a-fx,]+)\)", layout):
        signatures[int(address, 16)] = bytes(int(b, 16) for b in binary.split(","))
    require(len(signatures) == 7, f"Expected seven raw code signatures, got {len(signatures)}")
    for rva, raw in signatures.items():
        require(eboot.read(rva, len(raw)) == raw, f"Code signature at 0x{rva:08x} differs")
        decoded = list(dis.disasm(raw, rva))
        require(sum(insn.size for insn in decoded) == len(raw), f"Partial instruction at 0x{rva:08x}")

    hook = c["APPLY_HOOK_RVA"]
    reentry = c["APPLY_REENTRY_RVA"]
    cave = c["CAVE_RVA"]
    cave_max = c["CAVE_MAX_SIZE"]
    bss = c["BSS_RVA"]
    bss_size = c["BSS_SIZE"]
    require(hook % 8 == 0, "APPLY_HOOK_RVA must be 8-byte aligned for atomic qword write")
    require(cave % 16 == 0 and bss % 16 == 0, "CAVE_RVA and BSS_RVA must be 16-byte aligned")

    orig_prologue = disassemble(dis, eboot, hook, 4)
    require([f"{i.mnemonic} {i.op_str}".strip() for i in orig_prologue] == [
        "push rbp", "mov rbp, rsp", "push r15", "push r14"
    ], "Unexpected prologue at APPLY_HOOK_RVA")
    require(orig_prologue[2].address + orig_prologue[2].size == reentry, "APPLY_REENTRY_RVA mismatch")

    rel = cave - (hook + 5)
    require(-0x80000000 <= rel <= 0x7FFFFFFF, "Hook jump out of rel32 range")
    patch8 = b"\xE9" + pack("<i", rel) + b"\x90\x41\x56"
    patch_insns = list(dis.disasm(patch8, hook))
    require(len(patch_insns) == 3 and patch_insns[0].mnemonic == "jmp" and
            patch_insns[0].operands[0].imm == cave and patch_insns[1].mnemonic == "nop" and
            patch_insns[2].mnemonic == "push" and patch_insns[2].op_str == "r14",
            "Hook patch bytes do not decode cleanly")
    print(f"Hook site RVA 0x{hook:08x} (8-byte aligned atomic write -> cave 0x{cave:08x}):")
    for insn in patch_insns:
        show(insn)

    # Verify compiled cave blob inside gfx-unlock.elf symbol table
    cave_va, cave_len = payload.symbol("g_gfx_cave_code")
    cave_bytes = payload.read(cave_va, cave_len)
    require(0 < cave_len <= cave_max, f"Cave length {cave_len} exceeds max {cave_max}")
    if cave_bin is not None and cave_bin.is_file():
        require(cave_bin.read_bytes() == cave_bytes, "build/cave_apply.bin differs from ELF g_gfx_cave_code")
    cave_insns = list(dis.disasm(cave_bytes, cave))
    require(sum(i.size for i in cave_insns) == cave_len, "Cave contains trailing undecodable bytes")
    require(len(cave_insns) >= 10, "Cave unexpectedly short")
    tail = [f"{i.mnemonic} {i.op_str}".strip() for i in cave_insns[-4:]]
    require(tail[:3] == ["push rbp", "mov rbp, rsp", "push r15"] and
            cave_insns[-1].mnemonic == "jmp" and cave_insns[-1].operands[0].imm == reentry,
            f"Unexpected cave tail: {tail}")

    def rip_targets(insn) -> set[int]:
        return {insn.address + insn.size + op.mem.disp for op in insn.operands
                if op.type == x86.X86_OP_MEM and op.mem.base == x86.X86_REG_RIP}

    cave_rips = set()
    for insn in cave_insns:
        cave_rips.update(rip_targets(insn))
    expected_rips = {bss, c["PRO_FLAG_RVA"], c["BVH8_FLAG_RVA"], c["PRESET_VT_RVA"]}
    require(cave_rips == expected_rips,
            f"Cave RIP targets {[hex(x) for x in sorted(cave_rips)]} != expected {[hex(x) for x in sorted(expected_rips)]}")
    print(f"PASS cave_apply ({cave_len}/{cave_max} B) @ 0x{cave:08x}..0x{cave + cave_len:08x}; "
          f"RIP targets verified, reentry -> 0x{reentry:08x}")

    # Verify zero ptrace imports/strings in built ELF
    require(b"PT_ATTACH" not in payload.data and b"ptrace" not in payload.data,
            "Unexpected ptrace reference remained in built ELF")
    print("PASS zero ptrace dependency in compiled ELF")

    require(max(v + mem for _, _, _, v, _, _, mem, _ in eboot.loads) == c["IMAGE_LAST_RVA"],
            "IMAGE_LAST_RVA does not match eboot load end")

    patches = {"PSSR": set(), "TAA": set()}
    all_patches = []
    for metadata in ET.parse(patches_xml).iter("Metadata"):
        if metadata.get("AppVer") != "01.002.001":
            continue
        label = metadata.get("Name", "").lower()
        for patch in metadata.iter("Line"):
            if not patch.get("Address"):
                continue
            start = int(patch.attrib["Address"], 16)
            if start < c["IMAGE_BASE"]:
                continue
            start -= c["IMAGE_BASE"]
            patch_type = patch.get("Type", "").lower()
            width = len(bytes.fromhex(patch.get("Value", ""))) if patch_type == "bytes" else 8
            all_patches.append((start, start + max(1, width), label))
            for variant in patches:
                if label.endswith(f"with {variant.lower()}"):
                    patches[variant].add(start)
    require(len(patches["PSSR"]) == 22 and len(patches["TAA"]) == 44 and patches["PSSR"] <= patches["TAA"],
            "Unexpected reference PSSR and TAA patch lists")
    pro_rvas = []
    for address in sorted(patches["TAA"]):
        matching = []
        for end in range(1, 6):
            candidate = next(dis.disasm(eboot.read(address - end, 15), address - end, count=1), None)
            if (candidate and candidate.disp_size == 4 and candidate.address + candidate.disp_offset == address and
                    c["PRO_FLAG_RVA"] in rip_targets(candidate)):
                matching.append(candidate)
        require(bool(matching), f"No Pro probe instruction found at displacement 0x{address:08x}")
        insn = max(matching, key=lambda candidate: candidate.size)
        pro_rvas.append((insn.address, insn.address + insn.size, "Pro/PSSR probe"))
    require(len({rva for rva, _, _ in pro_rvas}) == 44, "Pro test instructions are not unique")

    # Exclude external mega-claims (GTA VI TR / CheatRunner / ViceTuner / vice-mod-menu / rawaim / LPZ)
    # only for the cave check as documented in coexistence_map.txt, while enforcing strict zero overlap
    # against EVERY MUST_COEXIST, VIPATCH_MOD, VIPATCH_PR177, ZHCN_CHEAT, and BSS row — with one
    # documented exact-match exception for default-OFF VI-Patch:Gyro aim (0x08F6BC00..0x08F6BDD0),
    # which already overlaps active mod[28] (无限专注).
    GYRO_EXCEPTION = (0x08F6BC00, 0x08F6BDD0, "[VIPATCH_MOD] VI-Patch:Gyro aim")
    occupied = []
    gyro_matches = 0
    for a, b, tag, label in re.findall(
        r"^\s*(0x[\da-fA-F]+)\.\.(0x[\da-fA-F]+)\s+\([^)\n]+\)\s+\[([^\]]+)\]\s+([^\n]+)$",
        occupied_map.read_text(encoding="utf-8-sig"), re.M
    ):
        tag_s = tag.strip()
        if tag_s == "EXT_REF" and int(a, 16) < 0x0E000000:
            continue
        row = (int(a, 16), int(b, 16), f"[{tag_s}] {label.strip()}")
        if row == GYRO_EXCEPTION:
            gyro_matches += 1
        occupied.append(row)
    require(len(occupied) >= 90, f"Coexistence map parsed too few rows ({len(occupied)})")
    require(gyro_matches == 1, f"Expected exactly 1 VI-Patch:Gyro aim row in coexistence map, got {gyro_matches}")

    cheat_writes = []
    if cheats_json is not None:
        manifest = json.loads(cheats_json.read_text(encoding="utf-8-sig"))
        for idx, mod in enumerate(manifest.get("mods", [])):
            name = mod.get("name", f"mod[{idx}]")
            for entry in mod.get("memory", []):
                start = int(entry["offset"], 16)
                width = len(entry["on"]) // 2
                cheat_writes.append((start, start + width, f"cheat mod[{idx}] {name}"))
        require(len(cheat_writes) >= 150, f"Cheats manifest parsed too few writes ({len(cheat_writes)})")

    our_writes = [
        (hook, hook + 8, "gfx-unlock hook 0x03F73560"),
        (cave, cave + cave_len, "gfx-unlock .text cave"),
        (bss, bss + bss_size, "gfx-unlock .bss control block"),
    ]
    protected_sigs = [
        (rva, rva + len(raw), f"protected signature 0x{rva:08x}")
        for rva, raw in signatures.items() if rva != hook
    ]
    for w_start, w_end, w_name in our_writes:
        for start, end, label in occupied + cheat_writes + pro_rvas + all_patches + protected_sigs:
            if w_name == "gfx-unlock .text cave" and (
                (start, end, label) == GYRO_EXCEPTION
                or (label == "gyro aim" and 0x08F6BC00 <= start and end <= 0x08F6BDD0)
            ):
                continue
            require(not ranges_overlap(w_start, w_end, start, end),
                    f"{w_name} (0x{w_start:08x}..0x{w_end:08x}) overlaps {label} (0x{start:08x}..0x{end:08x})")
    print(f"PASS zero overlap for hook/cave/BSS against {len(occupied)} active coexistence rows (1 documented default-OFF Gyro aim exclusion), "
          f"{len(cheat_writes)} live cheat writes, and {len(all_patches)} VI-Patch writes")
    print("PASS all 44 Pro/PSSR RIP references, Trinity BVH8 setter, and 3 Pro allocator sites are untouched")

    pro_cmp, skip, setter = disassemble(dis, eboot, 0x0851CA79, 3)
    require(rip_targets(pro_cmp) == {c["PRO_FLAG_RVA"]} and pro_cmp.operands[1].imm == 1 and
            skip.mnemonic == "jne" and skip.operands[0].imm == setter.address + setter.size and
            rip_targets(setter) == {c["BVH8_FLAG_RVA"]} and setter.operands[1].imm == 1,
            "Wrong Pro-only BVH8 setter")
    for name, base_lea, bvh_lea, cmp, cmov, call in VARIANTS:
        for addr, reg, string in ((base_lea, "rdi", name), (bvh_lea, "rax", name + "_bvh8")):
            insn = disassemble(dis, eboot, addr)[0]
            targets = rip_targets(insn)
            require(insn.mnemonic == "lea" and insn.reg_name(insn.operands[0].reg) == reg and
                    len(targets) == 1 and eboot.string(next(iter(targets))) == string, f"Invalid {string} load")
        compare = disassemble(dis, eboot, cmp)[0]
        middle = list(dis.disasm(eboot.read(cmp + compare.size, cmov - cmp - compare.size), cmp + compare.size))
        select = disassemble(dis, eboot, cmov)[0]
        resolve = disassemble(dis, eboot, call)[0]
        require(compare.mnemonic == "cmp" and rip_targets(compare) == {c["BVH8_FLAG_RVA"]} and
                compare.operands[1].imm == 0 and not any(insn.eflags for insn in middle) and
                select.mnemonic == "cmovne" and select.op_str == "rdi, rax" and
                resolve.mnemonic == "call" and resolve.operands[0].imm == 0x03948FC0, f"Invalid {name} selection")
        print(f"PASS {name}: BVH8 zero keeps unsuffixed shader, cmp/cmov/call 0x{cmp:08x}/0x{cmov:08x}/0x{call:08x}")
    return c


def verify_fields(eboot: Elf, payload: Elf, constants: dict[str, int],
                  config_path: Path, preset_xml: Path | None, require_disabled: bool) -> None:
    rel = eboot.relative_relocations()

    def schema(registry: int) -> dict[int, tuple[int, int, int]]:
        array = rel[registry + 8]
        result = {}
        for index in range(eboot.number("H", array + 1)):
            desc = array + eboot.number("H", array + 3 + index * 2)
            key = eboot.number("I", desc + 0x18)
            kind = eboot.number("H", desc + 0x1C)
            offset = eboot.number("I", registry + 0x1A + index * 4)
            result[key] = offset, kind, rel.get(desc + 0x2C, 0)
        return result

    root = schema(0x0AB77AB0)
    system = schema(0x0AB77E30)
    system_off = root[0x8C463422][0]
    graphics_off = system_off + system[0xBC098ED9][0]
    advanced_off = system_off + system[0xD662DADD][0]
    graphics = schema(0x0AB75BD8)
    advanced = schema(0x0AB77148)
    require(len(graphics) == 28 and len(advanced) == 80, "Settings schema counts changed")
    require(advanced[0x630804F1][0] + advanced_off == constants["BVH_QUALITY_OFF"], "Incorrect BVH guard")
    protected_offset = advanced[0xF8D9E6C0][0] + advanced_off
    require(advanced[0xF8D9E6C0][1] == 0, "RT dynamic shadows must be a separate byte")

    expected_levels = {"Low": 0, "Medium": 1, "High": 2, "Ultra": 3, "Custom": 4, "Special": 5}
    enum_table = rel[0x0AB74CD0]
    labels = rel[0x0AB74CD8]
    levels = {}
    for index in range(len(expected_levels)):
        _, value, _ = unpack_from("<IiI", eboot.read(enum_table + index * 12, 12))
        label = rel[labels + index * 8]
        length = eboot.number("B", label)
        raw = eboot.read(label + 1, length)
        name = bytes(byte ^ ((0x9E * (i + 1)) & 0xFF) for i, byte in enumerate(raw)).decode("ascii")
        levels[name.removesuffix("\0")] = value
    require(levels == expected_levels, "Render quality enum changed")
    print("PASS parser enum " + ", ".join(f"{name}={value}" for name, value in levels.items()))

    rows = FIELD_PATTERN.findall((ROOT / "src/preset_fields.def").read_text(encoding="utf-8"))
    require(len(rows) == 12, "Expected the twelve scoped preset writes")
    config = {}
    for line in config_path.read_text(encoding="utf-8-sig").splitlines():
        kv = re.split(r"[#;]", line, maxsplit=1)[0].strip()
        if kv:
            key, value = kv.split("=", 1)
            key, value = key.strip(), value.strip()
            require(key not in config, f"Duplicate config key {key}")
            config[key] = value
    enabled_val = config.pop("enabled", None)
    unhook_val = config.pop("unhook_and_exit", None)
    config.pop("control_token", None)
    require(enabled_val in {"0", "1"} and unhook_val in {"0", "1"},
            f"Invalid control flags enabled={enabled_val!r} unhook_and_exit={unhook_val!r}")
    if require_disabled:
        require(enabled_val == "0" and unhook_val == "0",
                "Offline template must stage cleanly in the disabled state (--require-disabled)")

    preset = None
    if preset_xml:
        presets = ET.parse(preset_xml)
        require(len(presets.findall("./presets/Item")) == 5, "Unexpected number of archive presets")
        preset = presets.find("./presets/Item[@key='0xCAFED00D']/system")
        require(preset is not None and preset.findtext("videoCardDescription") == "PlayStation5",
                "Base PS5 preset missing")

    va, size = payload.symbol("fields")
    require(size == 24 * len(rows), "Compiled field table size differs")
    blob = payload.read(va, size)
    elf_relocs = payload.relative_relocations()
    offsets = set()
    for index, (key, hash_hex, member_hex, offset_hex, width_raw, stock_raw, kind) in enumerate(rows):
        field_hash, member, offset = (int(value, 16) for value in (hash_hex, member_hex, offset_hex))
        width, stock = int(width_raw), int(stock_raw)
        enum_kind = {"QUALITY": 0, "RT_QUALITY": 1, "BOOLEAN": 2}[kind]
        _, *compiled = unpack_from("<QIIII", blob, index * 24)
        ptr = elf_relocs.get(va + index * 24, unpack_from("<Q", blob, index * 24)[0])
        require(compiled == [offset, width, stock, enum_kind] and payload.string(ptr, len(key) + 1) == key,
                f"Compiled descriptor differs for {key}")
        block, start, desc = (
            ("graphics", graphics_off, graphics[field_hash]) if field_hash in graphics else
            ("advancedGraphics", advanced_off, advanced[field_hash])
        )
        require(desc[0] == member and start + member == offset and (
            (width == 1 and desc[1] == 0 and kind == "BOOLEAN") or
            (width == 4 and desc[1] == 0x010E and desc[2] == 0x0AB74CD0 and kind != "BOOLEAN")
        ), f"Schema layout mismatch for {key}")
        span = set(range(offset, offset + width))
        require(offset % width == 0 and max(span) < constants["PRESET_KEY_OFF"] and
                not span.intersection(offsets | {protected_offset} |
                                      set(range(constants["BVH_QUALITY_OFF"], constants["BVH_QUALITY_OFF"] + 4))),
                f"Field overlaps another or protected staged setting: {key}")
        offsets.update(span)
        value = config.pop(key)
        supported = {"Stock", "Low", "Medium", "High", "0", "1", "2"} if width == 4 else {"Stock", "0", "1", "On", "Off"}
        require(value in supported, f"Unsupported config setting for {key}: {value!r}")
        if preset is not None:
            xml_name = XML_NAMES.get(key, key if key == "POMQuality" else key[0].lower() + key[1:])
            node = preset.find(f"{block}/{xml_name}")
            expected = expected_levels[(node.text or "").strip()] if node is not None else 0
            require(stock == expected, f"Archive default mismatch for {key}")
        print(f"PASS {key:<26} stage +0x{offset:03x} owner +0x{constants['PRESET_OWNER_OFF'] + offset:03x} "
              f"width {width} Base {stock} config {value}")
    require(not config, f"Unrecognized config keys: {list(config)}")
    print(f"PASS {len(offsets)} writable settings bytes (enabled={enabled_val}), cave & BSS coexistence verified")


def main() -> int:
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--eboot", type=Path, required=True)
    cli.add_argument("--coexistence-map", type=Path, required=True)
    cli.add_argument("--vi-patch-xml", type=Path, required=True)
    cli.add_argument("--cheats-json", type=Path, help="Optional live zhCN cheats manifest JSON to verify against all mods")
    cli.add_argument("--preset-xml", type=Path)
    cli.add_argument("--capstone-path", type=Path, help="Directory containing the installed capstone Python package")
    cli.add_argument("--elf", type=Path, default=ROOT / "build/gfx-unlock.elf")
    cli.add_argument("--cave-bin", type=Path, default=ROOT / "build/cave_apply.bin")
    cli.add_argument("--config", type=Path, default=ROOT / "config.txt")
    cli.add_argument("--require-disabled", action="store_true",
                     help="Require enabled=0 and unhook_and_exit=0 in the validated config")
    args = cli.parse_args()
    if args.capstone_path:
        sys.path.insert(0, str(args.capstone_path))
    try:
        import capstone
        from capstone import x86_const

        eboot = Elf(args.eboot)
        payload = Elf(args.elf)
        require(sha256(eboot.data).hexdigest() == EBOOT_SHA256, "Wrong analysis ELF SHA-256")
        require(payload.kind == 3 and payload.data[7] == 9 and any(
            flags & 1 and start <= payload.entry < start + size
            for _, flags, _, start, _, size, _, _ in payload.loads
        ), "Built payload does not have a FreeBSD x64 executable entry")
        print(f"Eboot SHA-256 {EBOOT_SHA256}")
        print(f"Payload SHA-256 {sha256(payload.data).hexdigest()} ({len(payload.data)} bytes)")
        dis = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
        dis.detail = True
        layout = (ROOT / "src/preset_layout.h").read_text(encoding="utf-8")
        constants = verify_code(eboot, payload, dis, x86_const, layout,
                                args.vi_patch_xml, args.coexistence_map, args.cave_bin, args.cheats_json)
        verify_fields(eboot, payload, constants, args.config, args.preset_xml, args.require_disabled)
    except (ImportError, KeyError, OSError, StopIteration, ValueError) as error:
        print(f"FAIL {error}", file=sys.stderr)
        return 1
    print("PASS offline static verification")
    return 0


if __name__ == "__main__":
    sys.exit(main())
