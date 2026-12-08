#!/usr/bin/env python3
"""Verify Easy Gun Dismemberment & Headshot cheat JSON, static XOM safety, and optional Unicorn XOM emulation."""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
MOD_ROOT = HERE.parent
ASM_SRC = MOD_ROOT / "src" / "easy_gun_dismember.S"
LD_SCRIPT = MOD_ROOT / "src" / "easy_gun_dismember.ld"
STANDALONE_MANIFEST = MOD_ROOT / "cheats" / "PPSA38500_01.002.001_easy-gun-dismember.json"
ENTRY_JSON = MOD_ROOT / "cheats" / "easy_gun_dismember_entry.json"

TEXT_FILE_OFF = 0x4000
TEXT_MEMSZ = 0x08F692DC
XOM_END = 0x08F6C000
BASE = 0x00400000

STOCK_HOOK_BYTES = {
    0x050F36D2: "C5F057C9C5F82EC1",
    0x050F3ACA: "488B85B0FEFFFF",
}

EXPECTED_SECTIONS = [
    ".text.helper",
    ".text.tramp_prob",
    ".text.tramp_mask",
    ".text.hook_prob",
    ".text.hook_mask",
]


def require(cond: bool, msg: str) -> None:
    if not cond:
        raise AssertionError(msg)


def parse_elf_sections(elf_bytes: bytes) -> dict[str, tuple[int, bytes]]:
    (e_shoff,) = struct.unpack_from("<Q", elf_bytes, 40)
    e_shentsize, e_shnum, e_shstrndx = struct.unpack_from("<HHH", elf_bytes, 58)
    shstr_off, shstr_sz = struct.unpack_from("<QQ", elf_bytes, e_shoff + e_shstrndx * e_shentsize + 24)
    shstr = elf_bytes[shstr_off : shstr_off + shstr_sz]
    out: dict[str, tuple[int, bytes]] = {}
    for i in range(e_shnum):
        hdr = e_shoff + i * e_shentsize
        sh_name, sh_type, _sh_flags, sh_addr, sh_offset, sh_size = struct.unpack_from("<IIQQQQ", elf_bytes, hdr)
        if sh_type != 1 or sh_size == 0:
            continue
        end = shstr.index(b"\0", sh_name)
        name = shstr[sh_name:end].decode("ascii")
        out[name] = (sh_addr, elf_bytes[sh_offset : sh_offset + sh_size])
    return out


def audit_disasm_xom(disasm_text: str) -> None:
    for line in disasm_text.splitlines():
        if "[" not in line or re.search(r"\blea\s", line):
            continue
        if "[rip" in line:
            m = re.search(r"#\s*0x([0-9a-f]+)\b", line)
            require(m is not None, f"Unresolved RIP-relative operand: {line}")
            require(int(m.group(1), 16) >= XOM_END, f"XOM violation in disassembly: {line}")


def build_from_source(toolchain_dir: Path | None) -> tuple[dict[str, tuple[int, bytes]], str]:
    def find_tool(name: str) -> str:
        if toolchain_dir is not None:
            for cand in (toolchain_dir / name, toolchain_dir / f"{name}.exe"):
                if cand.is_file():
                    return str(cand)
        found = shutil.which(name)
        require(found is not None, f"Missing required toolchain binary: {name}")
        return found

    clang = find_tool("clang")
    lld = find_tool("lld")
    objdump = find_tool("llvm-objdump")

    with tempfile.TemporaryDirectory(prefix="easy_gun_dismember_") as td:
        tdir = Path(td)
        obj = tdir / "mod.o"
        linked = tdir / "mod.elf"
        subprocess.run(
            [clang, "-target", "x86_64-pc-linux-gnu", "-c", str(ASM_SRC), "-o", str(obj)],
            check=True,
        )
        subprocess.run(
            [lld, "-flavor", "gnu", "-m", "elf_x86_64", "-T", str(LD_SCRIPT), str(obj), "-o", str(linked)],
            check=True,
        )
        dis = subprocess.run(
            [objdump, "-d", "--x86-asm-syntax=intel", str(linked)],
            check=True,
            capture_output=True,
            text=True,
        )
        return parse_elf_sections(linked.read_bytes()), dis.stdout


def build_expected_memory(sections: dict[str, tuple[int, bytes]]) -> list[dict[str, str]]:
    for name in EXPECTED_SECTIONS:
        require(name in sections, f"Missing linked section: {name}")

    helper_va, helper_b = sections[".text.helper"]
    tprob_va, tprob_b = sections[".text.tramp_prob"]
    tmask_va, tmask_b = sections[".text.tramp_mask"]
    hprob_va, hprob_b = sections[".text.hook_prob"]
    hmask_va, hmask_b = sections[".text.hook_mask"]

    require(helper_va == 0x08F6AE70 and len(helper_b) <= 0xA0, f"helper overflow: {helper_va:#x} ({len(helper_b)} B)")
    require(tprob_va == 0x08F6AF10 and len(tprob_b) <= 0x40, f"tramp_prob overflow: {tprob_va:#x} ({len(tprob_b)} B)")
    require(
        tmask_va == 0x08F6AF50 and len(tmask_b) <= 0x40 and tmask_va + len(tmask_b) <= 0x08F6AFE0,
        f"tramp_mask overflow: {tmask_va:#x} ({len(tmask_b)} B)",
    )
    require(hprob_va == 0x050F36D2 and len(hprob_b) == 8, f"hook_prob mismatch: {hprob_va:#x} ({len(hprob_b)} B)")
    require(hmask_va == 0x050F3ACA and len(hmask_b) == 7, f"hook_mask mismatch: {hmask_va:#x} ({len(hmask_b)} B)")

    entries: list[dict[str, str]] = []
    for name in EXPECTED_SECTIONS:
        va, on_bytes = sections[name]
        off_bytes = bytes(len(on_bytes)) if va >= TEXT_MEMSZ else bytes.fromhex(STOCK_HOOK_BYTES[va])
        require(len(off_bytes) == len(on_bytes), f"Stock byte length mismatch at {va:#x}")
        for pos in range(0, len(on_bytes), 120):
            entries.append(
                {
                    "offset": f"{va + pos:08X}",
                    "on": on_bytes[pos : pos + 120].hex().upper(),
                    "off": off_bytes[pos : pos + 120].hex().upper(),
                }
            )
    return entries


def verify_json_files(expected_memory: list[dict[str, str]] | None) -> dict:
    entry = json.loads(ENTRY_JSON.read_text(encoding="utf-8"))
    manifest = json.loads(STANDALONE_MANIFEST.read_text(encoding="utf-8"))

    require(manifest.get("id") == "PPSA38500", "Manifest id must be PPSA38500")
    require(manifest.get("version") == "01.002.001", "Manifest version must be 01.002.001")
    require(manifest.get("process") == "eboot.bin", "Manifest process must be eboot.bin")
    require(isinstance(manifest.get("mods"), list) and len(manifest["mods"]) == 1, "Standalone manifest must have 1 mod")
    require(manifest["mods"][0] == entry, "Standalone manifest mod entry differs from easy_gun_dismember_entry.json")

    mem = entry["memory"]
    require(isinstance(mem, list) and len(mem) == 6, f"Expected 6 memory entries, got {len(mem)}")

    ranges = []
    total_bytes = 0
    for item in mem:
        va = int(item["offset"], 16)
        on_b = bytes.fromhex(item["on"])
        off_b = bytes.fromhex(item["off"])
        require(len(on_b) == len(off_b) and len(on_b) > 0, f"Byte length mismatch at {va:#x}")
        ranges.append((va, va + len(on_b)))
        total_bytes += len(on_b)
    ranges.sort()
    require(all(a[1] <= b[0] for a, b in zip(ranges, ranges[1:])), "Self-overlap detected in memory entries")

    if expected_memory is not None:
        require(mem == expected_memory, "Checked-in JSON memory bytes do not match freshly assembled ELF sections")

    print(f"[OK] JSON integrity verified ({len(mem)} writes, {total_bytes} B total, zero self-overlap)")
    return entry


def read_elf_text(elf_path: Path, rva: int, size: int) -> bytes:
    with elf_path.open("rb") as f:
        f.seek(TEXT_FILE_OFF + rva)
        data = f.read(size)
    require(len(data) == size, f"Short ELF read at {rva:#x} ({len(data)}/{size})")
    return data


def emulate_xom(elf_path: Path, entry: dict, sections: dict[str, tuple[int, bytes]] | None) -> None:
    from unicorn import (
        UC_ARCH_X86,
        UC_HOOK_CODE,
        UC_HOOK_MEM_READ,
        UC_MODE_64,
        UC_PROT_ALL,
        UC_PROT_EXEC,
        Uc,
        UcError,
    )
    from unicorn import x86_const as reg

    for va, expected_hex in STOCK_HOOK_BYTES.items():
        actual = read_elf_text(elf_path, va, len(expected_hex) // 2).hex().upper()
        require(actual == expected_hex, f"Stock eboot mismatch at {va:#x}: got {actual}, expected {expected_hex}")
    for item in entry["memory"]:
        va = int(item["offset"], 16)
        if va >= TEXT_MEMSZ:
            raw = read_elf_text(elf_path, va, len(item["on"]) // 2)
            require(all(b == 0 for b in raw), f"Cave {va:#x} is not zero-filled in stock eboot")

    u = Uc(UC_ARCH_X86, UC_MODE_64)
    u.mem_map(BASE, XOM_END, UC_PROT_EXEC)

    rodata_page = (BASE + 0x09C7A000) & ~0xFFF
    u.mem_map(rodata_page, 0x2000, UC_PROT_ALL)
    with elf_path.open("rb") as f:
        f.seek(0x8F70000 + (0x09C7A000 - 0x08F6C000))
        u.mem_write(rodata_page, f.read(0x2000))

    for rva in (0x0ABCE000, 0x0D827000, 0x0DCDB000, 0x0DCECE00 & ~0xFFF, 0x0E67D000):
        u.mem_map(BASE + rva, 0x2000, UC_PROT_ALL)

    heap = 0x50000000
    u.mem_map(heap, 0x40000, UC_PROT_ALL)

    for rva, sz in ((0x00011560, 0x60), (0x01072FF0, 0x1A0), (0x050F36C5, 0x510)):
        u.mem_write(BASE + rva, read_elf_text(elf_path, rva, sz))

    for item in entry["memory"]:
        u.mem_write(BASE + int(item["offset"], 16), bytes.fromhex(item["on"]))

    visited: set[int] = set()
    stops: set[int] = set()

    def hook_code(cpu, address, _size, _):
        rva = address - BASE
        if rva in stops:
            cpu.emu_stop()
            return
        visited.add(rva)
        if rva in (0x01072FF0, 0x00011560):
            sp = cpu.reg_read(reg.UC_X86_REG_RSP)
            require(sp % 16 == 8, f"Misaligned stack at {rva:08X}: rsp={sp:#x}")

    def hook_read(cpu, _kind, address, _size, _val, _data):
        require(
            not (BASE <= address < BASE + XOM_END),
            f"XOM violation: {cpu.reg_read(reg.UC_X86_REG_RIP) - BASE:08X} read .text {address - BASE:08X}",
        )

    u.hook_add(UC_HOOK_CODE, hook_code)
    u.hook_add(UC_HOOK_MEM_READ, hook_read)

    player = heap + 0x01000
    npc = heap + 0x02000
    enemy = heap + 0x03000
    hit_ctx = heap + 0x04000
    hit_rec = heap + 0x05000
    event_r13 = heap + 0x06000
    weap_mgr = heap + 0x08000
    weap_idx_arr = heap + 0x09000
    weap_pool = heap + 0x10000
    comp_lut = heap + 0x20000
    comp_pool = heap + 0x22000
    comp_items = heap + 0x24000
    frame_rbp = heap + 0x38000
    stack_rsp = heap + 0x37000

    def wq(addr, val): u.mem_write(addr, struct.pack("<Q", val))
    def wd(addr, val): u.mem_write(addr, struct.pack("<I", val))
    def ww(addr, val): u.mem_write(addr, struct.pack("<H", val))
    def wb(addr, val): u.mem_write(addr, struct.pack("<B", val))
    def rb(addr): return u.mem_read(addr, 1)[0]

    wq(BASE + 0x0D827420, weap_mgr)
    wq(BASE + 0x0E67DAC0, weap_pool)
    wb(weap_mgr + 0x20, 0)
    wd(weap_mgr + 0x14, 3)
    wq(weap_mgr + 0x18, weap_idx_arr)

    def make_weapon(slot_idx, pool_off, weap_hash, ammo_specs):
        wd(weap_idx_arr + slot_idx * 4, pool_off)
        wbase = weap_pool + pool_off
        wd(wbase + 0x1C, weap_hash)
        winfo = wbase + 0x80
        wq(wbase + 0x28, winfo)
        ww(winfo + 0x110, len(ammo_specs))
        arr = wbase + 0x200
        wq(winfo + 0x108, arr)
        for j, (ahash, dtype) in enumerate(ammo_specs):
            aitem = wbase + 0x300 + j * 0x100
            ainfo = aitem + 0x40
            wq(arr + j * 8, aitem)
            wd(aitem + 0x1C, ahash)
            wq(aitem + 0x10, ainfo)
            wd(ainfo + 0x1C, dtype)

    make_weapon(0, 0x1000, 0x11111111, [(0xAAAA0004, 4), (0xAAAA0006, 6), (0xAAAA0005, 5), (0xAAAA000E, 14)])
    make_weapon(1, 0x2000, 0x22222222, [(0xBBBB0002, 2)])
    make_weapon(2, 0x3000, 0x33333333, [(0xCCCC0007, 7)])

    stride = 0x100
    wd(BASE + 0x0DCECE4C, stride)
    wq(BASE + 0x0DCECE58, comp_lut)
    wq(BASE + 0x0DCECE68, comp_pool)
    wq(comp_pool + 0x478, 0x1000)
    wq(comp_pool + 0x470, comp_items)

    ww(comp_lut + (1 * stride + 0x47) * 2, 0xFFFF)
    ww(comp_lut + (2 * stride + 0x47) * 2, 1)
    wb(comp_items + 1 * 0x1000 + 0x10, 0x20)
    wq(comp_items + 1 * 0x1000 + 0x8A8, 0)
    ww(comp_lut + (3 * stride + 0x47) * 2, 2)
    wb(comp_items + 2 * 0x1000 + 0x10, 0x20)
    wq(comp_items + 2 * 0x1000 + 0x8A8, 0xDEADBEEF)
    ww(comp_lut + (4 * stride + 0x47) * 2, 3)
    wb(comp_items + 3 * 0x1000 + 0x10, 0x00)
    wq(comp_items + 3 * 0x1000 + 0x8A8, 0xDEADBEEF)

    def setup_hit(
        *,
        local_player=player,
        attacker=player,
        victim=npc,
        victim_handle=0x00060001,
        hit_ctx_ptr=hit_ctx,
        hit_ctx_flags=0,
        hit_rec_ptr=hit_rec,
        weap_hash=0x11111111,
        ammo_hash=0,
        prob_f32=0.0,
        rng_rax=0x3FFFF000,
        r13_flags=0,
        head_10c=0,
        r14_in=0,
        forced_72=0,
    ):
        wq(BASE + 0x0DCDBCB0, local_player)
        wq(frame_rbp - 0x1A0, attacker)
        wq(frame_rbp - 0x108, victim)
        if victim:
            wd(victim + 0x9C, victim_handle)
        wq(frame_rbp - 0x140, hit_ctx_ptr)
        if hit_ctx_ptr:
            wd(hit_ctx_ptr, hit_ctx_flags)
        wq(frame_rbp - 0x150, hit_rec_ptr)
        if hit_rec_ptr:
            wd(hit_rec_ptr + 0x78, ammo_hash)
            wd(hit_rec_ptr + 0x7C, weap_hash)
        wb(frame_rbp - 0x72, forced_72)
        wb(frame_rbp - 0x10C, head_10c)
        wq(frame_rbp - 0x80, 0)
        wq(event_r13 + 8, r13_flags)

        u.reg_write(reg.UC_X86_REG_RBP, frame_rbp)
        u.reg_write(reg.UC_X86_REG_RSP, stack_rsp)
        u.reg_write(reg.UC_X86_REG_RAX, rng_rax)
        u.reg_write(reg.UC_X86_REG_RBX, 0x1122334455667788)
        u.reg_write(reg.UC_X86_REG_R12, 0x100000000)
        u.reg_write(reg.UC_X86_REG_R13, event_r13)
        u.reg_write(reg.UC_X86_REG_R14, r14_in)
        u.reg_write(reg.UC_X86_REG_R15, 0x55)
        u.reg_write(reg.UC_X86_REG_XMM0, struct.unpack("<I", struct.pack("<f", prob_f32))[0])

    def run_to(start_rva, *stop_rvas):
        stops.clear()
        stops.update(stop_rvas)
        try:
            u.emu_start(BASE + start_rva, BASE + XOM_END, count=1000)
        except UcError as exc:
            where = u.reg_read(reg.UC_X86_REG_RIP) - BASE
            raise AssertionError(f"Unicorn fault at {where:08X} from {start_rva:08X}: {exc}") from exc
        end = u.reg_read(reg.UC_X86_REG_RIP) - BASE
        require(end in stops, f"Unexpected stop {end:08X} from {start_rva:08X}")
        return end

    cases = [
        ("default bullet headshot (r13+9 & 8)", dict(ammo_hash=0, r13_flags=0x800, prob_f32=0.0), 0x050F3724, 1, 0x050F3BBC),
        ("explicit bullet type 4 headshot", dict(ammo_hash=0xAAAA0004, head_10c=1, prob_f32=0.0), 0x050F3724, 1, 0x050F3BBC),
        ("explicit lethal bullet type 6 headshot", dict(ammo_hash=0xAAAA0006, head_10c=1, prob_f32=0.0), 0x050F3724, 1, 0x050F3BBC),
        ("limb shot preserves r14=0", dict(ammo_hash=0, r13_flags=0x10000, head_10c=0, prob_f32=0.0), 0x050F3724, 0, 0x050F3BBC),
        ("non-protected ped slot 1", dict(victim_handle=0x00060002, r13_flags=0x10000, prob_f32=0.0), 0x050F3724, 0, 0x050F3BBC),
        ("non-protected ped slot 3", dict(victim_handle=0x00060004, r13_flags=0x800, prob_f32=0.0), 0x050F3724, 1, 0x050F3BBC),
        ("story-protected ped slot 2 blocked", dict(victim_handle=0x00060003, r13_flags=0x800, prob_f32=0.0), 0x050F385B, None, 0x050F3AD1),
        ("non-lethal ammo type 5 stock", dict(ammo_hash=0xAAAA0005, r13_flags=0x800, prob_f32=0.0), 0x050F385B, None, 0x050F3AD1),
        ("stungun ammo type 14 stock", dict(ammo_hash=0xAAAA000E, r13_flags=0x800, prob_f32=0.0), 0x050F385B, None, 0x050F3AD1),
        ("pistol-whip melee flag stock", dict(ammo_hash=0, hit_ctx_flags=2, r13_flags=0x800, prob_f32=0.0), 0x050F385B, None, 0x050F3AD1),
        ("melee weapon type 2 stock", dict(weap_hash=0x22222222, r13_flags=0x800, prob_f32=0.0), 0x050F385B, None, 0x050F3AD1),
        ("vehicle/explosion type 7 stock", dict(weap_hash=0x33333333, r13_flags=0x800, prob_f32=0.0), 0x050F385B, None, 0x050F3AD1),
        ("enemy NPC attacker stock miss", dict(attacker=enemy, r13_flags=0x800, prob_f32=0.0), 0x050F385B, None, 0x050F3AD1),
        ("enemy NPC attacker stock prob pass", dict(attacker=enemy, r13_flags=0x800, prob_f32=0.75, rng_rax=0x10000000), 0x050F3724, 1, 0x050F3AD1),
        ("enemy NPC attacker stock RNG miss", dict(attacker=enemy, r13_flags=0x800, prob_f32=0.25, rng_rax=0x30000000), 0x050F385B, None, 0x050F3AD1),
        ("victim == local player blocked", dict(victim=player, r13_flags=0x800, prob_f32=0.0), 0x050F385B, None, 0x050F3AD1),
        ("g_LocalPlayerPed == NULL safe", dict(local_player=0, r13_flags=0x800, prob_f32=0.0), 0x050F385B, None, 0x050F3AD1),
        ("victim == NULL safe", dict(victim=0, r13_flags=0x800, prob_f32=0.0), 0x050F385B, None, 0x050F3AD1),
        ("hit_ctx == NULL safe", dict(hit_ctx_ptr=0, r13_flags=0x800, prob_f32=0.0), 0x050F385B, None, 0x050F3AD1),
        ("hit_rec == NULL safe", dict(hit_rec_ptr=0, r13_flags=0x800, prob_f32=0.0), 0x050F385B, None, 0x050F3AD1),
    ]

    for label, kw, exp1, exp_r14, exp2 in cases:
        setup_hit(**kw)
        end1 = run_to(0x050F36D2, 0x050F3724, 0x050F385B)
        require(end1 == exp1, f"[{label}] Site1 got {end1:08X}, expected {exp1:08X}")
        require(u.reg_read(reg.UC_X86_REG_RSP) == stack_rsp, f"[{label}] Site1 RSP drift")
        require(u.reg_read(reg.UC_X86_REG_RBP) == frame_rbp, f"[{label}] Site1 RBP drift")
        require(u.reg_read(reg.UC_X86_REG_RBX) == 0x1122334455667788, f"[{label}] Site1 RBX clobbered")
        require(rb(frame_rbp - 0x72) == kw.get("forced_72", 0), f"[{label}] Site1 mutated [rbp-0x72]")
        if exp_r14 is not None:
            require(u.reg_read(reg.UC_X86_REG_R14) == exp_r14, f"[{label}] Site1 r14 mismatch")

        setup_hit(**kw)
        end2 = run_to(0x050F3ACA, 0x050F3AD1, 0x050F3BBC)
        require(end2 == exp2, f"[{label}] Site2 got {end2:08X}, expected {exp2:08X}")
        require(u.reg_read(reg.UC_X86_REG_RSP) == stack_rsp, f"[{label}] Site2 RSP drift")
        require(u.reg_read(reg.UC_X86_REG_RBP) == frame_rbp, f"[{label}] Site2 RBP drift")
        require(u.reg_read(reg.UC_X86_REG_RBX) == 0x1122334455667788, f"[{label}] Site2 RBX clobbered")
        if end2 == 0x050F3AD1:
            require(u.reg_read(reg.UC_X86_REG_RAX) == kw.get("hit_rec_ptr", hit_rec), f"[{label}] Site2 RAX reload mismatch")

    coverage_msg = ""
    if sections is not None:
        try:
            import capstone

            md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
            cave_insns = [
                ins.address
                for name in (".text.helper", ".text.tramp_prob", ".text.tramp_mask")
                for ins in md.disasm(sections[name][1], sections[name][0])
            ]
            uncovered = [a for a in cave_insns if a not in visited]
            require(not uncovered, f"Uncovered cave instructions: {[hex(a) for a in uncovered]}")
            coverage_msg = f", {len(cave_insns)}/{len(cave_insns)} cave instructions covered"
        except ImportError:
            coverage_msg = " (capstone not installed; skipped instruction coverage count)"

    print(f"[OK] Unicorn XOM emulation: {len(cases) * 2}/{len(cases) * 2} scenarios passed{coverage_msg}, 0 XOM violations")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--linked-elf", type=Path, help="Pre-linked ELF from build.sh")
    ap.add_argument("--disasm", type=Path, help="Disassembly text from build.sh for static XOM audit")
    ap.add_argument("--toolchain", type=Path, help="Directory containing clang, lld, and llvm-objdump")
    ap.add_argument("--elf", type=Path, default=Path(os.environ["GTAVI_EBOOT_ELF"]) if os.environ.get("GTAVI_EBOOT_ELF") else None, help="Optional dumped PPSA38500 v01.002.001 eboot ELF for full Unicorn XOM emulation")
    args = ap.parse_args()

    sections: dict[str, tuple[int, bytes]] | None = None
    expected_memory: list[dict[str, str]] | None = None

    if args.linked_elf is not None:
        sections = parse_elf_sections(args.linked_elf.read_bytes())
        if args.disasm is not None:
            audit_disasm_xom(args.disasm.read_text(encoding="utf-8"))
            print("[OK] Static XOM disassembly audit passed")
        expected_memory = build_expected_memory(sections)
    elif args.toolchain is not None or shutil.which("clang"):
        sections, disasm = build_from_source(args.toolchain)
        audit_disasm_xom(disasm)
        print("[OK] Assembled from source & passed static XOM disassembly audit")
        expected_memory = build_expected_memory(sections)

    entry = verify_json_files(expected_memory)

    if args.elf is not None:
        emulate_xom(args.elf, entry, sections)
    else:
        print("[INFO] --elf / GTAVI_EBOOT_ELF not provided; skipped optional Unicorn XOM emulation against game eboot")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
