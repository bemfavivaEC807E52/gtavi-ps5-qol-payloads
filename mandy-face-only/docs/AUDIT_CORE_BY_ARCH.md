# Audit: seat-core backend, reviewed by seat-arch (Phase 3, dual-axis)

| | |
|---|---|
| Target | `mandy-face-only` v1.2.0 working tree on top of `gtavi-ps5-qol-payloads@dd8dbf9` (uncommitted) |
| Files | `src/mandy_patch_spec.h`, `src/body_morph.{h,c}`, `src/body_http.{h,c}`, `src/mandy_face_only.c`, `build.sh`, `build.ps1`, `scripts/deploy_mandy_face.py`, `scripts/rollback_mandy_face.py`, `tests/test_body_morph.c` |
| Specs | `docs/BODY_MORPH_RE.md` (§2.4, §3.1–3.2, §4.1–4.3, §5), `brief-phase2-core.md`, frozen API contract plus `src/body_ui.html` |
| Mode | Read-only. No source file was changed; only this report was written. |
| Date | 2026-12-18 |

## Verdict: `NEEDS_FIX`

There is one HIGH finding (H-1). It is a real lifecycle defect, it reproduces on seat-core's own fixture, and a verified two-line fix exists. Everything else in the spec contract matches bit-for-bit. Memory safety, gating, the HTTP parser and config atomicity are sound. The two LOW items do not block a hardware test.

| ID | Severity | Axis | Location | Summary |
|---|---|---|---|---|
| H-1 | **HIGH** | 2 (baseline lifecycle), drifts from brief §3.3 | `src/body_morph.c:591-597, 617-618` | Any single non-matching `resolve()` throws away baselines. When the same Lucia instance returns, its edited values are captured as the new "original": deltas stack, and reset/disable/unhook can no longer restore stock. |
| L-1 | LOW | 1 (v1.1.0 compatibility) | `src/body_morph.c:114-128, 159-161, 177-180`; `src/mandy_face_only.c:207-211` | Configs that v1.1.0 accepted (inline `#` comment, unknown key, a line with no `=`) are now rejected as a whole. On first load this falls back to defaults, so the face turns **on** even when the file says `enabled=0`. |
| L-2 | LOW | 2 (HTTP robustness) | `src/body_http.c:502, 528-530` | The client deadline is checked before data that is already readable gets served, and it is not extended as a response makes progress. A slow watcher turn can drop a valid request or cut off the 36 KiB page. |

## Evidence collected

| Check | Result |
|---|---|
| seat-core host suite, compiled independently: `clang 23.1.6 -std=c11 -O2 -Wall -Wextra -Werror` on `tests/test_body_morph.c` + `body_morph.c` + `body_http.c` | `body_morph host tests passed (36 descriptors, config, gates, lifecycle, HTTP)`, exit 0 |
| Descriptor table diff: RE §2.4 markdown parsed against the `body_descs[]` initializer | **36/36** rows match on keyA, keyB, group, min, max, in contiguous order F00..F35 |
| Group masks built from `body_descs[]` | W0 `0x545522901`, W1 `0xABAA45202`: identical to the RE §3.2 constants (12 / 14 / 10 channels) |
| Whole-body bounds and gating constants (`body_morph.h:11-18`, `body_morph.c:96-97`) | S 100..200, W0 −100..120, W1 −40..120; GUID `0x6B13B6B43F959856`, story `0xD058819F`, domain `0x2DEEFADD`, RVAs `0DCDBCB0 / 0C160120 / 0C31F340 / 0DCECE80 / 0E67DAC8`: all correct |
| `python scripts/deploy_mandy_face.py --dry-run` | `[OK] v1.2.0 backend, 5 API routes, exact embedded UI (36,756 bytes, SHA256=97458d58…)`. The ELF embeds the current `body_ui.html`. |
| `python scripts/rollback_mandy_face.py --dry-run` | Completes with 0 network connections |
| UI to backend wire capture (Phase 2, real Chrome request bytes) | Worst-case POST with all 39 keys is 1134 B total (limit 4096). `Content-Type: application/json` exact, `Origin == "http://"+Host`, Content-Length present, no chunked encoding. Reset/save send `{}`; face sends `{"enabled":0|1}`. |
| Reproduction harness: seat-core fixture `#include`d unchanged, plus audit scenarios | H-1 and L-1 reproduce (Appendix A) |
| H-1 fix applied to a scratch copy of `body_morph.c` | seat-core suite still passes in full; the H-1 repro returns to single-delta behaviour and disable restores stock (Appendix B) |

---

## Axis 1: Spec contract

### 1.1 F00–F35, W0, W1, S table: PASS

`src/body_morph.c:10-47` matches RE §2.4 bit-for-bit (see the evidence table). `max_pct` is 150 everywhere. Every dual-key row (B ≠ 0) has min −100, and every single-key row has min −50. The test file carries its own independent reference table (`tests/test_body_morph.c:19-73`).

### 1.2 Lucia-only gating: PASS

| Gate (RE §3.1 / §4.1–4.2, brief §3.2) | Implementation | Assessment |
|---|---|---|
| Active player and model GUID `6B13B6B43F959856` | `body_morph.c:305-308`: `P0=ptr(B+0DCDBCB0)`, `model=ptr(P0+20)`, `u64(model+60)`, plus handle `+9C` | Correct. Pointers must be canonical user addresses `[0x10000, 2^47)` and 4-byte aligned (`:233-246`). |
| Switch barrier `0C160120` | `:248-259`: selector 3/4/5 maps to `150/1C0/290`, otherwise `10`; tests `u8(+sel+38)`. A read failure is reported as `switch_busy` (`:324-328`). | Exact per RE §4.2(2). Fails closed. |
| Reverse player table `0C31F340` plus story `D058819F` | `:263-300`: groups of `0x1710`, slots `+0x10+j*0x170`, compact handle `+8` resolved through pool `0DCECE80` (`ptr(pool)+i*u32(pool+8)`, meta check `(~m&mask)==0 && (m&07FE0000)==(h&FFFE0000)`), key `+0x14` | Matches RE §4.2(3)/(4) verbatim. It requires exactly one record that is both "this ped" and "Lucia", and rejects a Lucia record pointing elsewhere or this ped carrying another key. An unreadable table fails closed, which matches RE "未能确认表覆盖时跳过". |
| Full-swap probe `0113C28C` = `E8 0F 21 00 00` | `:311-322`, checked on every resolve and before the switch/owner verdict | Correct. The conflict stays visible even when the donor model is already loaded. |
| `C+F0 == 1`, `C+F1 != 0`, D0/T cross-check | `:336-359` (C via `+D8 → kind → +C0 → +10+8*slot`, `N0 < 0x1000`, `T_cnt < 0x2000`); `:381-447` (T order verified, unique hit, `T.valueIndex == D0.valueIndex`, no two controls sharing a float) | Correct. When `F1 == 0` the state is `fastpath_unavailable`, D0 is still counted for diagnostics, and no write path is reachable (`:604-607`). |

The core brief does not require RE §4.2(5) (the `A/O` component-consistency object) and it is not implemented. This is informational only.

### 1.3 Zero overlap / zero persistent writes: PASS

- `git diff dd8dbf9 -- src/mandy_patch_spec.h` changes only the version string and a comment (`416 → 640 B`, which agrees with RE §5's `0x60+17*0x20=0x280`). `MANDY_HOOK_RVA 0x0042DF66`, `MANDY_CAVE_RVA 0x08F6A980` and `MANDY_BSS_RVA 0x0E7C5600` are unchanged. `cave_42deb0.S/.ld` are untouched. `install_or_sync_patch` and `unhook_and_restore_game` are byte-identical to the base.
- The body module's only write primitive is `write_body_float` (`mandy_face_only.c:831-837`): one 4-byte `mdbg_copyin`, aligned, to the current game pid only. It is called solely from `commit_float` (`body_morph.c:513`) with addresses `V+4*valueIndex` or `ped+5C/+6C`. There are no `PersChar`, outfit, save, or `.text` writes, and no new hooks.

### 1.4 HTTP contract vs frozen API and `body_ui.html`: PASS

- **`GET /api/status`** (`body_http.c:64-92`): all 21 fields are present with the contracted types. Booleans are `true/false`, counters are numbers, `model_guid` is `"0x%016llX"`, and `story_key`, `avail_mask_lo` and `avail_mask_hi` are `"0x%08X"`. `values` holds `body_size`, `body_fat`, `body_muscle`, `f00..f35`. `missing_channels = 36 − resolved`.
- **`POST /api/body`** (`:139-230`): accepts any subset. `body_enabled` takes `true/false` or `0/1`. `propagate_groups` must be a bool, and propagation happens only when fat or muscle actually changed. Fine keys sent explicitly in the same request are exempt from propagation (`body_morph.c:74`). That is a refinement of the contract wording; the UI accounts for it by stripping pending group members whenever the total changes. Validation is atomic, with commit only after `body_config_valid`.
- **`/api/reset`, `/api/save`, `/api/face`**: these require `{}`, `{}` and `{"enabled":0|1}` (integer) respectively, matching what the UI sends. `config_dirty` is set on body/reset/face, cleared on a successful save, and cleared when a new valid disk snapshot is adopted. A failed save returns 500 with `{"error":…}`, which the UI shows.
- **Headers** (`:494-498`): every response carries `Cache-Control: no-store` and `Connection: close` (a superset of "on `/api/*`"). The `/?mock=1` route serves the UI in offline preview mode.

### L-1 (LOW): legacy v1.1.0 configs that are now rejected switch the face on

**Where:** `body_morph.c:114-128` (`config_number` rejects trailing text), `:159-161` (a line without `=` rejects the file), `:177-180` (an unknown key rejects the file); `mandy_face_only.c:207-211` keeps the "last valid snapshot", which on first load means the built-in defaults (`enabled=1`).

**Proof** (Appendix A, `repro_legacy_config`):

```
enabled=0 # face off              -> REJECTED (face enabled=1)
enabled=0 / notify=0 / my_note=1  -> REJECTED (face enabled=1)
[mandy] / enabled=0               -> REJECTED (face enabled=1)
```

v1.1.0 accepted all three: values went through `atoi`, unknown keys and lines without `=` were skipped, and the face stayed off. Brief §1 requires 100% compatibility with v1.1.0. The default file written by v1.1.0 still parses, so only hand-edited configs are affected. Rejection also sets `disk_invalid`, which blocks `保存到 PS5` until the file is fixed.

**Minimal fix:** in `body_config_parse`, cut the value at the first unescaped `#` or `;`, and skip (with a log warning) both unknown keys and lines without `=`. Keep strict range and integer validation for known keys, which is the brief's "reject malformed or out-of-range" requirement.

---

## Axis 2: Standards and hard bugs

### H-1 (HIGH): baselines are lost on any intermediate non-matching resolve, so edits stack and stock cannot be restored

**Where:** `body_morph.c:591-597`. `body_tick` calls `forget()` (`:571-575`, which wipes `fine[][]` and `scale[]`) whenever `resolve()`'s player tuple differs from `session->bound`, even when `resolve()` fails. A failed or short-circuited resolve fills that tuple only partially. For example, after a GUID mismatch `handle` is never read (`:308`), so the tuple is guaranteed to differ. `:617-618` then wipes `fine[][]` again whenever the bound `V` differs from the previous one, and after a `forget()` that previous value is 0.

**Mechanism:** Lucia is active with F02 = +25, written with baseline 0.00 and last 0.25. For one tick the active-player pointer is null, points at Jason, or the model read shows a cutscene double. `forget()` runs. The same Lucia instance then returns, with the same `ped`, `+9C` handle, model, `C`, `D0` and `V`, which is the same generation by brief §3.3's own tuple. The session has no record left, so `sample_float` captures the edited 0.25 as the baseline and writes 0.25 + 0.25. Reset, disable and unhook all restore to 0.25. The scale channels behave the same way through `orig_5C`.

**Proof** (Appendix A, seat-core's fixture unchanged):

```
H-1 after apply      : F02.A=0.250  ped+5C=0.350
H-1 after round trip : F02.A=0.500  ped+5C=1.025   <- one null-P0 tick, same instance back
H-1 after disable    : F02.A=0.250  ped+5C=0.350   <- stock is 0.000 / -0.100
H-1 model flip       : F02.A=0.500                 <- transient non-Lucia GUID on same ped
```

**Why HIGH:** Lucia↔Jason switching is a core mechanic. RE §4.2(4) documents the inactive partner staying streamed in, and RE §3.2/§4.3 show Leonida keeping per-protagonist records across switches and re-capturing only when "当前值异于上次目标". Each round trip compounds every active slider; clamping to `[-0.5, 1.5]` bounds memory but not appearance. The "重置原版" and rollback guarantees break for the rest of the game session. It also contradicts brief §3.3: "Capture base on first activation per ped generation … on rebind if current float != last, re-capture".

**Minimal fix (verified, Appendix B):** on a player change, clear only `session->bound` and keep the per-float ownership records. Remove the `V`-change `memset`. `sample_float` (`:535-542`) already drops any record whose exact address or last written value no longer matches (`owned->address != address || |last − current| > 1e-5`). That keeps the brief's re-capture semantics for a genuinely new entity, component or table, and seat-core's own new-generation test (`test_apply_and_restore`, third block) still passes. `forget()` remains correct for `pid <= 0` (`:584-586`).

```diff
@@ body_tick
     if (!resolve(&s, &b, st)) {
         if (!same_player(&session->bound, &b))
-            forget(session);
+            session->bound = (struct body_binding){0};
         return;
     }
     if (!same_player(&session->bound, &b))
-        forget(session);
+        session->bound = (struct body_binding){0};
@@
-    if (session->bound.values != b.values)
-        memset(session->fine, 0, sizeof(session->fine));
     session->bound = b;
```

This fix does not cover a `V` array that the game relocates while copying the floats. That case still re-captures, which is consistent with the brief's "re-capture if … table changes". It belongs in the hardware matrix below.

### L-2 (LOW): HTTP client deadline drops ready requests and is not extended as a response progresses

**Where:** `body_http.c:528-530` disconnects on `now_ms >= c->deadline` before looking at `revents`. `:502` sets a single 500 ms deadline for the whole response, and it is never refreshed as bytes go out.

**Failure:** a connection accepted just before a slow watcher turn arrives with its request already sitting in the socket buffer, and it is dropped unread. Examples of a slow turn: `sweep_wardrobe_slots` on a catalog update, or a body tick that commits many floats, each commit re-running `resolve()`. Separately, the 36,756 B page plus headers must finish within 500 ms of the first send, which a congested phone Wi-Fi link or an intervening long watcher turn can miss, leaving a truncated page. The UI recovers from dropped API calls on its next poll; a truncated page needs a manual reload.

**Minimal fix:** serve whenever `p->revents & p->events` is set, and apply the deadline only when no progress was made. Refresh `c->deadline` after each successful `send`, keeping the existing 500 ms idle bound, which still covers slowloris.

### Checked and clean

- **Memory bounds:** the static `rows[0x2000]` buffer is 98,304 B. `N0 < 0x1000` gives at most 49,152 B and `T_cnt < 0x2000` at most 98,292 B. `drow` and `trow` fit in `uint16_t`. All address arithmetic is 64-bit, every read passes through `user_range`, and the `mem_read` → `phys_rw` fallback only ever sees user-range VAs.
- **TOCTOU:** every write re-runs `resolve`, `same_binding`, the D0/T row re-match, `prior == current` and `still_current`. Each write is then read back and `still_current` is checked again (`commit_float`, `:481-531`). Non-finite floats are refused. Another writer's change is never undone (`:488-491, 539-540`). A single external write cannot be made atomic beyond this, and the RE acknowledges that.
- **HTTP parser:** the request is copied into a NUL-terminated 4097 B buffer; embedded NUL → 400; duplicate Content-Length → 400; chunked or encoded bodies → 400; length overflow is checked per digit; extra bytes → 400; strict ASCII header names; Host is required on 1.1; a foreign `Origin` → 403; non-JSON media type → 415. In the JSON parser: no leading zeros, `+`, fractions or exponents; magnitude ≤ 200; duplicate or unknown keys → 400; trailing garbage → 400; commit only after full validation. seat-core's error-matrix tests cover these cases (`tests/test_body_morph.c:591-626`).
- **Partial I/O and poll integration:** non-blocking sockets; one recv and at most two sends per turn; POLLOUT is re-armed while a response is pending; the poll timeout is bounded by client deadlines; no busy-spin; at most 2 clients and accept only while a slot is free; listener errors self-heal through `update_listener`. The watcher keeps its 500 ms cadence and the 1800 ms install stagger without sleeping (`mandy_face_only.c:924-955, 1018-1055`). SIGPIPE is ignored.
- **Shutdown:** on STOP, the stop file, `unhook_and_exit` or TAKEOVER, the listener and clients are closed first (`:1057`). Then one restore tick runs with `body_enabled=0`; unresolved values are counted and logged. After that comes the face unhook, which is skipped on TAKEOVER. The lock is released last, so a successor never captures before the predecessor has restored. `FD_CLOEXEC` does not apply because the daemon never execs.
- **Config atomicity:** write to a temp file, `fflush`/`fclose`, then `rename` (`:134-146`). The previous bytes are kept as `config.txt.prev`. A save is refused if the disk content changed since the last observed snapshot, which protects a pending rollback (`:155-168`). An invalid disk config is rejected as a whole and the last valid snapshot stays active. `enabled`, `notify`, `unhook_and_exit` and `log` are preserved, and `log_path` is accepted as an alias. A stale `unhook_and_exit=1` is cleared at startup through the same guarded save.
- **Rollback / deploy:** rollback snapshots and hashes before writing, sets `enabled=0`, `body_enabled=0` and `unhook_and_exit=1`, waits for a fresh `CLEAN UNHOOK & EXIT COMPLETE` marker in the configured log, refuses to clear the flag if the config changed during shutdown, and then clears `unhook_and_exit` while preserving slider and LAN settings. `--disable-only` forces a real content change so that unsaved HTTP toggles are overridden. Deploy verifies the ELF, the exact embedded UI and the backend literals; backs up both configs; disables full swaps; and preserves body settings.

## Cross-seat note (UI-owned, not a core defect)

In the `comp_not_ready` and `fastpath_unavailable` states, core reports `lucia_active=true` with `avail_mask=0`. That is correct, because nothing is writable. `body_ui.html` currently badges all 36 rows as 通道缺失 in those states. In `comp_not_ready` it also shows the "36 个通道未能解析" notice. seat-arch will gate the badge and notice on `comp_f1 && ped_state === "lucia_ready"`. No backend change is needed.

## Hardware validation items (not findings)

1. `owned_player` cost: each `resolve()` scans `u32(S0+148)` groups (accepted up to 256), and `commit_float` re-runs `resolve()` for every float. Record the real group count and per-POST latency while dragging 全身体脂 (12–24 commits).
2. TAKEOVER window: the successor waits at most 2 s (`acquire_lock_socket`) while the predecessor runs its restore tick. Measure the restore duration with all 36 channels and the scale active.
3. Run the RE §4.3 matrix after the H-1 fix: Lucia↔Jason round trips, cutscene doubles, respawn, and a `V` relocation with copied values. Confirm a single delta and a restore back to stock.

## Appendix A: reproduction harness

The harness was built in the auditor's scratch directory against the unchanged repo sources with `clang -std=c11 -O2 -Wall -Wextra -I src -I tests`.

```c
#define main seatcore_tests_main
#include "test_body_morph.c"            /* seat-core fixture, unchanged */
#undef main

static void repro_rebind_compounds(void) {
    init_game();
    game.cfg.values.fine[2] = 25;   game.cfg.values.body_size = 150;
    tick();                                         /* F02.A 0.25, +5C 0.35 */
    uint64_t saved = game.player;
    game.player = 0;          tick();               /* one tick: P0 == NULL */
    game.player = saved;      tick();               /* identical instance back */
    game.cfg.body_enabled = 0; tick();              /* disable / reset path */
    /* variant: store_u64(MODEL+0x60, Jason GUID); tick(); restore Lucia GUID; tick(); */
}

static void repro_legacy_config(void) {
    /* "enabled=0 # face off\n", "enabled=0\nnotify=0\nmy_note=1\n", "[mandy]\nenabled=0\n" */
}
```

Output against the unchanged sources:

```
body_morph host tests passed (36 descriptors, config, gates, lifecycle, HTTP)
H-1 after apply      : F02.A=0.250  ped+5C=0.350
H-1 after round trip : F02.A=0.500  ped+5C=1.025
H-1 after disable    : F02.A=0.250  ped+5C=0.350
H-1 model flip       : F02.A=0.500
L-cfg enabled=0 # face off          -> REJECTED (face enabled=1)
L-cfg enabled=0 notify=0 my_note=1  -> REJECTED (face enabled=1)
L-cfg [mandy] enabled=0             -> REJECTED (face enabled=1)
L-cfg enabled=0 unhook=0 log=…      -> accepted (face enabled=0)
```

## Appendix B: H-1 fix validation

The H-1 diff was applied to a scratch copy of `src/body_morph.c`, and the full suite was compiled with `-Werror`:

```
body_morph host tests passed (36 descriptors, config, gates, lifecycle, HTTP)   <- seat-core suite, exit 0
H-1 after apply      : F02.A=0.250  ped+5C=0.350
H-1 after round trip : F02.A=0.250  ped+5C=0.350   <- single delta
H-1 after disable    : F02.A=0.000  ped+5C=-0.100  <- stock restored
H-1 model flip       : F02.A=0.250
```
