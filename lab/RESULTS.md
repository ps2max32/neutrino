# CDVD Behavior Test Results

## Runs

| Run | Date | Platform | Disc | Status |
|-----|------|----------|------|--------|
| Run 1 | 2026-03-15 | PCSX2 v2.5.336 | None | IOP-side data only; read tests skipped |
| Run 2 | 2026-03-16 | PCSX2 v2.5.336 | Custom test ISO (CD, 512 KB TEST.BIN) | Full EE tests; IOP module disabled |
| Run 3 | 2026-03-16 | PCSX2 v2.5.336 | Custom test ISO (CD, 512 KB TEST.BIN) | Full EE + IOP module tests (IOP reads broken — wrong mmode arg) |
| Run 4 | 2026-03-16 | PCSX2 v2.5.336 | Custom test ISO (CD, 512 KB TEST.BIN) | Full EE + IOP module tests (IOP mmode fixed) |
| Run 5 | 2026-03-18 | PCSX2 v2.5.336 | Custom test ISO (CD, 512 KB TEST.BIN) | IOP only — confirmed fio_read=2048 for all versions after fixing reentrant read sync |
| Run 6 | 2026-03-18 | PCSX2 v2.5.336 | Custom test ISO (CD, 512 KB TEST.BIN) | IOP only — streaming callback test (sceCdSt* API) added |
| Run 7 | 2026-03-19 | PCSX2 v2.5.336 | Custom test ISO (CD, 512 KB TEST.BIN) | IOP only — streaming test with full reason array (bankmax=4) |
| Run 8 | 2026-03-19 | PCSX2 v2.5.336 | Custom test ISO (CD, 512 KB TEST.BIN) | IOP only — parameterized streaming sweep: bufmax {16,32,64,128} × bankmax {2,3,4} × sectors {1..64} on 6 representative firmwares |
| Run 9 | 2026-03-20 | PCSX2 v2.5.336 | Custom test ISO (CD, 512 KB TEST.BIN) | EE + IOP — read speed tests: sceCdRead (3×128 sectors), fioRead_large (3×128 sectors), fioRead_small (128×1 sector), sceCdStRead (STMBLK, 4 banks×16 sectors, 256 KiB); all 33 versions |
| Run 10 | 2026-03-25 | PCSX2 v2.5.336 | Custom test ISO (CD, 512 KB TEST.BIN) | IOP only — parameterized streaming sweep: B=32 × K=4 × S={1,2,4,8,16,32}; all 22 versions (renamed v1.40–v3.10); cdvdstm.irx loaded externally for v2.60+ |
| Run 11 | 2026-03-25 | PCSX2 v2.5.336 | Custom test ISO (CD, 512 KB TEST.BIN) | Same as Run 10 with PCSX2 CDVD sector-read debug logging enabled; CDRead block sizes, sector sizes, and re-read patterns captured for all 29 firmware versions |
| Run 12 | 2026-05-29 | PCSX2 v2.5.336 | Custom test ISO (DVD, 512 KB TEST.BIN) | EE + IOP — CB_FUNCS: which `sceCd*` commands fire the user callback and with what reason, EE (libcdvd) vs IOP-direct path; all 29 versions |
| Run 13 | 2026-05-30 | PCSX2 v2.5.336 | Custom test ISO (DVD, 512 KB TEST.BIN) | IOP only — CB_STREAM: does the general `sceCdCallback` fire during `sceCdStRead` streaming, and with what reason |
| Run 14 | 2026-05-30 | PCSX2 v2.5.336 | Custom test ISO (DVD, 512 KB TEST.BIN) | IOP only — CC_STREAM: normal `sceCdRead` issued during active streaming (reject/queue? data integrity? callbacks?). Disruptive — jams the drive |
| Run 15 | 2026-05-31 | PCSX2 v2.5.336 | Custom test ISO (DVD, 512 KB TEST.BIN) | IOP only — ST_STATUS: return values of `sceCdSync`/`sceCdStatus`/`sceCdGetReadPos`/`sceCdGetError` during active streaming; 27 versions |

BIOS: Europe v02.00 (14/06/2004)

---

## Module Layout Table

| Version | MAN ver | man text | man BSS | FSV ver | fsv text | Free IOP | mmode | search |
|---|---|---:|---:|---|---:|---:|:---:|:---:|
| bios_baseline | 0x0104 | 19,760 | 91,184 | 0x0104 | 18,816 | 1772 KiB | 0 | 1† |
| ioprp14 | 0x0106 | 14,528 | 91,184 | 0x0105 | 9,008 | 1790 KiB | 0 | 1 |
| ioprp15 | 0x0207 | 19,616 | 91,484 | 0x0207 | 15,168 | 1774 KiB | 0 | 1 |
| ioprp16 | 0x020a | 21,536 | 91,500 | 0x020a | 18,656 | 1767 KiB | 0 | 1 |
| **← mmode added →** | | | | | | | | |
| ioprp165 | 0x020b | 24,752 | 91,532 | 0x020b | 19,072 | 1763 KiB | 1 | 1 |
| ioprp202 | 0x020d | 25,360 | 91,568 | 0x020d | 19,424 | 1762 KiB | 1 | 1 |
| ioprp205 | 0x020e | 25,888 | 91,568 | 0x020e | 19,664 | 1756 KiB | 1 | 1 |
| ioprp21  | 0x020e | 25,952 | 91,568 | 0x020e | 19,664 | 1754 KiB | 1 | 1 |
| ioprp210 | 0x020e | 25,952 | 91,568 | 0x020e | 19,664 | 1754 KiB | 1 | 1 |
| ioprp211 | 0x0210 | 27,712 | 92,360 | 0x0210 | 19,584 | 1752 KiB | 1 | 1 |
| ioprp213 | 0x0210 | 27,712 | 92,360 | 0x0210 | 19,584 | 1752 KiB | 1 | 1 |
| ioprp214 | 0x0210 | 27,712 | 92,360 | 0x0210 | 19,584 | 1749 KiB | 1 | 1 |
| **← search broken →** | | | | | | | | |
| ioprp224 | 0x0214 | 30,368 | 91,660 | 0x0214 | 19,744 | 1742 KiB | 1 | **0** |
| ioprp23  | 0x0215 | 30,720 | 91,660 | 0x0215 | 19,440 | 1737 KiB | 1 | **0** |
| **← BSS shrink →** | | | | | | | | |
| ioprp234 | 0x0216 | 33,552 | **51,900** | 0x0216 | 21,568 | 1727 KiB | 1 | 1 |
| ioprp241 | 0x0218 | 35,904 | 51,920 | 0x0218 | 21,696 | 1725 KiB | 1 | 1 |
| ioprp242 | 0x0219 | 35,904 | 51,920 | 0x0219 | 21,744 | 1724 KiB | 1 | 1 |
| ioprp243 | 0x021a | 36,096 | 51,920 | 0x021a | 21,744 | 1723 KiB | 1 | 1 |
| ioprp250 | 0x021c | 39,520 | 52,016 | 0x021c | 22,576 | 1715 KiB | 1 | 1 |
| ioprp253 | 0x021d | 40,944 | 52,016 | 0x021d | 22,624 | 1713 KiB | 1 | 1 |
| ioprp255 | 0x021d | 40,944 | 52,016 | 0x021d | 22,624 | 1715 KiB | 1 | 1 |
| **← BSS shrink again →** | | | | | | | | |
| ioprp260 | 0x0220 | 40,224 | **35,168** | 0x0220 | 17,072 | 1778 KiB | 1 | 1 |
| ioprp271   | 0x0222 | 47,328 | 35,584 | 0x0222 | 17,056 | 1769 KiB | 1 | 1 |
| ioprp271_2 | 0x0222 | 47,248 | **54,304** | 0x0222 | 17,072 | 1750 KiB | 1 | 1 |
| ioprp280   | 0x0223 | 48,112 | 54,304 | 0x0223 | 19,024 | 1748 KiB | 1 | 1 |
| ioprp300   | 0x0225 | 49,504 | 54,304 | 0x0225 | 19,408 | 1744 KiB | 1 | 1 |
| ioprp300_2 | 0x0226 | 50,464 | 54,320 | 0x0226 | 19,872 | 1743 KiB | 1 | 1 |
| ioprp300_3 | 0x0226 | 50,528 | 54,320 | 0x0226 | 19,872 | 1742 KiB | 1 | 1 |
| ioprp300_4 | 0x0225 | 49,888 | 54,320 | 0x0225 | 19,408 | 1744 KiB | 1 | 1 |
| ioprp310   | 0x0226 | 50,464 | 54,320 | 0x0226 | 19,872 | 1742 KiB | 1 | 1 |
| dnas280    | 0x0223 | 49,728 | 54,304 | 0x0223 | 19,376 | 1746 KiB | 1 | 1 |
| dnas300    | 0x0225 | 51,440 | 54,320 | 0x0225 | 19,776 | 1742 KiB | 1 | 1 |
| dnas300_2  | 0x0226 | 52,896 | 54,320 | 0x0226 | 20,320 | 1740 KiB | 1 | 1 |

† bios_baseline search_ret is garbage (141968) — `sceCdSearchFile` called without `sceCdMmode`; mmode_ret=0 means old cdvdman ignores the call.

**Columns:** `mmode` = `sceCdMmode(SCECdMmodeCd)` return value. `search` = `sceCdSearchFile` success (1=found, 0=not found).

---

## EE Behavior Table (Run 2, disc present)

All 31 successfully tested versions are **identical** on every measured behavioral metric:

| Metric | Value | Notes |
|--------|-------|-------|
| `init_ret` | 1 | All versions |
| `disk_type` | 18 | All versions |
| `sceCdRead()` return | 1 | Read queued successfully |
| `cb_before_sync_100ms_poll` | 0 | Callback does NOT fire before sync |
| `cb_after_sync` | 1 | Callback fires AFTER sync completes |
| `cb_reason` | 1 | `SCECdFuncRead` (=1) |
| `sync_ret` | 0 | `sceCdSync(0)` completes without timeout |
| `sync0_ticks` | ~61,000,000 | 128 sectors @ 147 MHz ≈ 415 ms |
| `sync1_poll_count` | ~1,850,000–1,870,000 | `sceCdSync(1)` polling iterations per read |
| `nosync_byte_immediate` | 0xaa | Buffer not yet written immediately after `sceCdRead()` |
| `nosync_byte_after_spin` | 0x31 | Buffer **IS** written before sync returns (DMA completes early) |
| `nosync_byte_after_sync` | 0x31 | Buffer confirmed valid after sync |
| `read2_while_busy_ret` | 0 | Concurrent read rejected |
| `err_after_sync` | 0 | No error |

Versions skipped (search_ret=0, read tests not run): **ioprp224**, **ioprp23**

---

## IOP Test Table (Run 4 — mmode fixed; Run 5 — fio confirmed)

IOP test module (CDVD.IRX) loaded after EE tests for each version.
All versions have `read_ret=1` (IOP reads work across the board).
`fio_read` column updated in Run 5: all versions return 2048 when the reentrant read is properly
awaited before the ioman open (see Finding 8).

| Version | mmode_ret | cb_intr_ctx | cb_thread_id | cb_sync_inside | cb_reenter | sync_ret | open_ret | fio_read |
|---|:---:|:---:|---:|:---:|:---:|:---:|:---:|---:|
| bios_baseline | 18 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp14 | 18 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp15 | 18 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp16 | 18 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp165 | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp202 | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp205 | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp21  | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp210 | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp211 | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp213 | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp214 | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp224 | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp23  | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp234 | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp241 | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp242 | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp243 | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp250 | 1 | **1** | -100 | 0 | **1** | -1 † | 2 | **2048** |
| ioprp253 | 1 | **1** | -100 | 0 | **1** | -1 † | 2 | **2048** |
| ioprp255 | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp260 | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp271   | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp271_2 | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp280   | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp300   | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp300_2 | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp300_3 | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| ioprp300_4 | 1 | **1** | -100 | 0 | **1** | -1 † | 2 | **2048** |
| ioprp310   | 1 | **1** | -100 | 0 | **1** | 0 | 2 | **2048** |
| dnas280    | 1 | **1** | -100 | 0 | **1** | -1 † | 2 | **2048** |
| dnas300    | 1 | **1** | -100 | 0 | **1** | -1 † | 2 | **2048** |
| dnas300_2  | 1 | **1** | -100 | 0 | **1** | -1 † | 2 | **2048** |

† `sync_ret=-1` = SYNC_TIMEOUT on IOP side (5-second timeout hit waiting for reentrant read).
  `sceCdStop()` is called on timeout, which clears cdvdman busy state, allowing subsequent ioman open to succeed.

**Column notes:**
- `mmode_ret`: `sceCdMmode(SCECdMmodeCd)` return — 18=old cdvdman (no-op/wrong), 1=accepted
- `cb_intr_ctx`: `QueryIntrContext()` from inside callback — **1=interrupt context for ALL versions**
- `cb_thread_id`: -100 for all (confirms interrupt context — no active thread)
- `cb_sync_inside`: `sceCdSync(1)` from inside callback — 0=done (drive idle by callback time)
- `cb_reenter`: `sceCdRead()` return from inside callback — **1=accepted for ALL versions**
- `sync_ret`: `iop_cdvd_sync()` result after waiting for reentrant read — 0=ok, -1=timeout
- `open_ret`: IOP `open("cdrom0:\\TEST.BIN;1")` — 2=success, -16=EACCES/busy, -1=error
- `fio_read`: bytes read — 2048=success, 0=EOF/no data, -1=read error, —=open failed

---

## IOP Streaming Table (Run 10 — cdvdstm variants included)

`sceCdStInit(32,4,buf)` + `sceCdStStart(lsn,&mode)` + 200ms wait + 4× `sceCdStRead(4,...,0,&err)`
+ `sceCdStStop()`. Callback registered across the entire sequence with all reasons recorded.
cdvdstm.irx loaded externally for v2.60+. Loop condition updated from `rd != 1` (Run 7) to
`rd <= 0`, so Era 3 variants now complete all 4 reads instead of breaking after the first.

| Version | init | start | cb_count | reasons (in order) |
|---|:---:|:---:|:---:|:---|
| v1.40 | 1 | 1 | 7 | `1 1 1 1 1 1 1`† |
| v1.46 | 1 | 1 | 8 | `1 1 1 1 1 1 1 1`† |
| v1.50 | 1 | 1 | 7 | `1 1 1 1 1 1 1` |
| v1.60 | 1 | 1 | 7 | `1 1 1 1 1 1 1` |
| v1.65 | 1 | 1 | 7 | `1 1 1 1 1 1 1` |
| **← sceCdStStop fires reason=8 →** | | | | |
| v2.02 | 1 | 1 | 8 | `1 1 1 1 1 1 1 8` |
| v2.05 | 1 | 1 | 8 | `1 1 1 1 1 1 1 8` |
| v2.10 | 1 | 1 | 8 | `1 1 1 1 1 1 1 8` |
| v2.11 | 1 | 1 | 8 | `1 1 1 1 1 1 1 8` |
| v2.13 | 1 | 1 | 8 | `1 1 1 1 1 1 1 8` |
| v2.14 | 1 | 1 | 8 | `1 1 1 1 1 1 1 8` |
| v2.20 | 1 | 1 | 8 | `1 1 1 1 1 1 1 8` |
| v2.21 | 1 | 1 | 8 | `1 1 1 1 1 1 1 8` |
| v2.24 | 1 | 1 | 8 | `1 1 1 1 1 1 1 8` |
| v2.30 | 1 | 1 | 8 | `1 1 1 1 1 1 1 8` |
| **← cb_count drops; reason=8 removed →** | | | | |
| v2.34 | 1 | 1 | 5 | `1 1 1 1 1` |
| v2.41 | 1 | 1 | 5 | `1 1 1 1 1` |
| v2.42 | 1 | 1 | 5 | `1 1 1 1 1` |
| v2.43 | 1 | 1 | 5 | `1 1 1 1 1` |
| v2.50 | 1 | 1 | 5 | `1 1 1 1 1` |
| v2.52 | 1 | 1 | 5 | `1 1 1 1 1` |
| v2.53 | 1 | 1 | 5 | `1 1 1 1 1` |
| v2.55 | 1 | 1 | 5 | `1 1 1 1 1` |
| **← sceCdSt* in cdvdstm.irx; consumption-based callbacks; ok=1 for all S →** | | | | |
| v2.60 | 1 | 1 | **2** | `1 1` |
| v2.70 | 1 | 1 | **2** | `1 1` |
| v2.71 | 1 | 1 | **2** | `1 1` |
| v2.80 | 1 | 1 | **2** | `1 1` |
| v3.00 | 1 | 1 | **2** | `1 1` |
| v3.10 | 1 | 1 | **2** | `1 1` |

**Column notes:**
- `init`: `sceCdStInit(32, 4, buf)` return — 1=ok
- `start`: `sceCdStStart(lsn, &mode)` return — 1=ok
- `cb_count`: total callback invocations during the streaming session
- `reasons`: ordered list — 1=`SCECdFuncRead`, 8=`SCECdFuncBreak`
- For v2.60+: cdvdstm.irx loaded externally; without it, cdvdman stubs return 0 for all sceCdSt* calls (as shown in Run 7)

† v1.40/v1.46: timer-driven callbacks — count grows with test duration and may vary between runs.

**Era 3 change vs Run 7:** Run 7 used `if (rd != 1) break`, which stopped after the first
`sceCdStRead` call (since it returns the sector count 4, not 1). That gave cb_count=4 = bankmax.
Run 10 uses `if (rd <= 0) break`, completing all 4 reads. The extra callback (cb=5 vs 4) reflects
one bank refill that fires while the reads are in progress.

**cdvdstm callback model:** Unlike cdvdman, cdvdstm fires one callback per bank-boundary
*crossed by the reader* rather than per bank filled by the drive. For B=32, K=4 (bank_size=8):
4 reads × 4 sectors = 16 sectors = 2 bank-boundaries → cb=2. This is consumption-based vs
the fill-based model of cdvdman.

---

## IOP Streaming Parameter Sweep (Run 8)

Parameterized sweep across 6 representative firmwares:
`bufmax` ∈ {16, 32, 64, 128} × `bankmax` ∈ {2, 3, 4} × `sectors-per-read` ∈ {1, 2, 4, 8, 16, 32, 64 where ≤ bufmax}.
`STREAM_READS = 4`, pacing delay = `nsec × 1302 µs` (~1.5 MiB/s) between reads, 200 ms pre-fill wait.

### Ring buffer geometry

`sceCdStInit(bufmax, bankmax, buf)` prints the actual allocation:

| bufmax | bankmax | bank size (sectors) | total (sectors) |
|-------:|-------:|--------------------:|----------------:|
| 16 | 2 | 8 | 16 |
| 16 | 3 | 5 | 15 |
| 16 | 4 | 4 | 16 |
| 32 | 2 | 16 | 32 |
| 32 | 3 | 10 | 30 |
| 32 | 4 | 8 | 32 |
| 64 | 2 | 32 | 64 |
| 64 | 3 | 21 | 63 |
| 64 | 4 | 16 | 64 |
| 128 | 2 | 64 | 128 |
| 128 | 3 | 42 | 126 |
| 128 | 4 | 32 | 128 |

**Formula:** `bank_size = floor(bufmax / bankmax)` sectors; `total = bank_size × bankmax`.
When `bankmax` does not divide `bufmax` evenly, the remainder sectors are silently discarded.

### sceCdStRead success (`ok`)

`sceCdStRead(nsec, buf, 0 /*non-blocking*/, &err)` returns 1 only for `nsec=1` in all tested
firmware/buffer combinations. All `nsec ≥ 2` return non-1 (`ok=0`), regardless of bufmax or
bankmax. The mode=0 (non-blocking) call requires all `nsec` sectors to be immediately available
in the ring buffer; because our pacing drains sectors faster than PCSX2's simulated drive refills
them for larger reads, those calls fail.

### Callback count vs. sectors-per-read

The central finding of Run 8: **for ioprp165 and all later firmware, the callback count is
completely independent of the sectors-per-read parameter**. The same `cb_count` is observed
for `S=1` and `S=64` within the same `(bufmax, bankmax)` group.

Summary table — `cb_count` and reasons for `B=32` across all bankmax values (all S give the same
result except where noted):

| Firmware | K=2 (all S) | K=3 (all S) | K=4 (all S) | reasons |
|---|:---:|:---:|:---:|:---|
| bios_baseline | 5–6† | 6 | 6–9† | all `1` |
| ioprp14 | 5–6† | 6 | 6–9† | all `1` |
| ioprp165 | 5 | 6 | 7 | all `1` |
| ioprp214 | 6 | 7 | 8 | `(K+3)×1` then `8` |
| ioprp23  | 6 | 7 | 8 | `(K+3)×1` then `8` |
| ioprp255 | 2 | 3 | 4 | all `1` (reason=8 appears for large S‡) |

† **bios_baseline / ioprp14**: callback count grows with test duration — larger S means longer
pacing delays means more bank fills means more callbacks. They do not have the fixed-count
behaviour of later firmware.

‡ **ioprp255**: reason=8 (`SCECdFuncBreak`) occasionally appears as the final callback for
long-running tests (e.g. K=3, S=32), suggesting `sceCdStStop` fires reason=8 asynchronously
when the stop overlaps with an in-progress bank fill; for short tests it resolves synchronously
with no extra callback.

### Callback count vs. bankmax and bufmax

For **ioprp255** (clearest pattern), `cb_count = bankmax` across all tested bufmax values:

| bufmax | K=2 | K=3 | K=4 |
|-------:|:---:|:---:|:---:|
| 16  | 2 | 3 | 4 |
| 32  | 2 | 3 | 4 |
| 64  | 2 | 3 | 4 |
| 128 | 2 | 3 | 4 |

**Interpretation:** exactly one `SCECdFuncRead` callback fires per bank once it is initially
filled by the drive. After the initial fill of all banks, no further callbacks are generated
as sectors are consumed and re-filled.

For **ioprp165 / ioprp214 / ioprp23**, the count is `bankmax + X` where X decreases as
bufmax increases (larger banks take longer to fill, fewer complete in the test window):

| bufmax | ioprp165 K=2 | ioprp214 K=2 (reason=1 only) |
|-------:|:---:|:---:|
| 16  | 5 (or 6 for S=1) | 6 (or 7 for S=1) |
| 32  | 5 | 5 |
| 64  | 4 | 4 |
| 128 | 2 | 2 |

The extra callbacks above `bankmax` reflect additional bank-complete events driven by the
drive continuing to fill banks during the 200 ms pre-fill window.

---

## IOP Streaming Parameter Sweep (Run 10 — all versions, B=32 K=4)

`bufmax=32`, `bankmax=4`, `sectors-per-read` ∈ {1,2,4,8,16,32}. `STREAM_READS=4`, 200ms
pre-fill, pacing `nsec × 1302 µs` between reads. cdvdstm.irx loaded for v2.60+.
Loop stops when `rd ≤ 0` (updated from Run 8's `rd ≠ 1`).

`sceCdStInit(32,4,buf)` prints: `Stream Buffer 1Bank 16384byte 4banks … 65536byte used`
→ bank_size=8 sectors, 4 banks, ring=32 sectors total.

### cb_count vs sectors-per-read (B=32, K=4)

| Version | S=1 | S=2 | S=4 | S=8 | S=16 | S=32 | ok=1 for S≤ |
|---|:---:|:---:|:---:|:---:|:----:|:----:|:-----------:|
| v1.40 | 7† | 7† | 7† | 10† | 14† | 25† | all |
| v1.46 | 8† | 7† | 8† | 10† | 15† | 26† | all |
| v1.50 | 8 | 7 | 7 | 8 | 8 | 8 | 8 |
| v1.60 | 8 | 7 | 7 | 8 | 8 | 8 | 8 |
| v1.65 | 8 | 7 | 7 | 8 | 8 | 8 | 8 |
| v2.02 | 9 | 8 | 8 | 8 | 9 | 9 | 4 |
| v2.05 | 9 | 8 | 8 | 9 | 9 | 9 | 8 |
| v2.10 | 9 | 8 | 8 | 9 | 9 | 9 | 8 |
| v2.11 | 9 | 8 | 8 | 9 | 9 | 9 | 8 |
| v2.13 | 9 | 8 | 8 | 9 | 9 | 9 | 8 |
| v2.14 | 9 | 8 | 8 | 9 | 9 | 9 | 8 |
| v2.20 | 9 | 8 | 8 | 9 | 9 | 9 | 8 |
| v2.21 | 9 | 8 | 8 | 9 | 9 | 9 | 8 |
| v2.24 | 9 | 8 | 8 | 8 | 9 | 9 | 4 |
| v2.30 | 9 | 8 | 8 | 8 | 9 | 9 | 4 |
| v2.34 | 4 | 4 | 5 | 7 | 8 | 5 | 16 |
| v2.41 | 4 | 4 | 5 | 7 | 8 | 5 | 16 |
| v2.42 | 4 | 4 | 5 | 7 | 8 | 5 | 16 |
| v2.43 | 4 | 4 | 5 | 7 | 8 | 5 | 16 |
| v2.50 | 4 | 4 | 5 | 7 | 8 | 5 | 16 |
| v2.52 | 4 | 4 | 5 | 7 | 8 | 5 | 16 |
| v2.53 | 4 | 4 | 5 | 7 | 8 | 5 | 16 |
| v2.55 | 4 | 4 | 5 | 7 | 8 | 5 | 16 |
| **v2.60 (cdvdstm)** | **1** | **1** | **2** | **4** | **5** | **5** | **all** |
| **v2.70 (cdvdstm)** | **1** | **1** | **2** | **4** | **5** | **5** | **all** |
| **v2.71 (cdvdstm)** | **1** | **1** | **2** | **4** | **5** | **5** | **all** |
| **v2.80 (cdvdstm)** | **1** | **1** | **2** | **4** | **5** | **5** | **all** |
| **v3.00 (cdvdstm)** | **1** | **1** | **2** | **4** | **5** | **5** | **all** |
| **v3.10 (cdvdstm)** | **1** | **1** | **2** | **4** | **5** | **5** | **all** |

† Era 0 (v1.40/v1.46): timer-driven; cb_count grows with test duration (larger S = longer pacing delay = more bank fills). Values may vary between runs.

`ok=1 for S≤` column: the largest S value at which all STREAM_READS=4 reads return `rd > 0`. Beyond this S, the ring buffer is drained faster than the drive refills it and at least one read returns 0 (`ok=0`).

### Callback model by era

| Era | Versions | cb model | reason=8 |
|-----|----------|----------|----------|
| 0 | v1.40–v1.46 | timer-driven; grows with duration | No |
| 1 | v1.50–v1.65 | fill-based; ≈7–8 callbacks, capped | No |
| 2 | v2.02–v2.30 | fill-based; ≈8–9 callbacks, capped | Yes (last callback = sceCdStStop) |
| 3 | v2.34–v2.55 | mixed; cb=bankmax for small S, grows for large S | No |
| 4 | v2.60+ (cdvdstm) | consumption-based; cb = min(⌈4S/8⌉, bankmax+1) | No |

**Era 4 formula:** for B=32, K=4 (bank_size=8): `cb = min(ceil(STREAM_READS × S / bank_size), bankmax + 1)`
= `min(ceil(S/2), 5)`. One callback fires per bank-boundary crossed by the reader; the
+1 cap reflects one final refill after the last bank is consumed before `sceCdStStop`.

**Era 4 vs Run 8:** Run 8 found "cb_count independent of S for ioprp165+" — that was an
artifact of the old `rd ≠ 1` loop break: Era 3 firmware returns `rd = nsec` (sector count),
which broke the loop after one read, leaving only pre-fill callbacks (= bankmax, constant).
With the corrected `rd ≤ 0` condition, Era 3 shows S-dependent cb_count. Era 4 (cdvdstm) was
not tested in Run 8 (cdvdstm was not loaded); it is natively S-dependent.

---

## Finding 1: IOP Callback Context (CONFIRMED for ALL versions — Run 4)

**`cb_intr_ctx=1` (interrupt) and `cb_reenter=1` (reentry works) for every single IOPRP version.**

There is **no split** — the IOP callback always fires from interrupt context across all 33 versions:

```
cb_intr_ctx:   1     ← called from DMAC interrupt handler (ALL versions)
cb_thread_id:  -100  ← GetThreadId() from interrupt = -100 (ALL versions)
cb_sync_inside: 0    ← sceCdSync(1) returns "done" inside callback (ALL versions)
cb_reenter:    1     ← sceCdRead() SUCCEEDS from inside interrupt callback (ALL versions)
```

The Run 3 data showing cb_intr_ctx=0 for ioprp165+ was a false reading — reads were broken
(wrong `sceCdMmode` argument), so the callback never fired and the variable kept its
zero-initialised default.

### Neutrino implication
The IOP cdvdman callback is **always called from interrupt context** across all PS2 BIOS/IOPRP
versions (v0.1.04 through v0.2.26). Games that call `QueryIntrContext()` inside their callback
to decide between `iSignalSema` and `SignalSema` will always take the interrupt path.
`cdvdman_emu` dispatching the callback from a thread context is incorrect for all versions.

---

## Finding 2: EE Callback Timing (NEW — Run 2)

The EE-side callback fires **after** `sceCdSync(0)` returns, not before:

```
cb_before_sync_100ms_poll = 0   ← not fired during 100ms poll before sync
cb_after_sync              = 1   ← fired after sync completes
cb_reason                  = 1   ← SCECdFuncRead
```

This is **uniform across all 31 tested IOPRP versions** — no behavioral difference found.

### Neutrino implication
The EE callback thread must be able to run while the main thread blocks in `sceCdSync`. In PCSX2
testing, a thread priority issue causes deadlock: the callback thread never gets CPU time because
the main thread spins in `sceCdSync(1)`. A yield (nanosleep/nap) in the sync polling loop is
required. On real hardware this is not an issue (preemptive scheduling), but neutrino's EE
callback dispatch must not be blocked by the calling thread's priority.

---

## Finding 3: DMA Completes Before Sync Signals

```
nosync_byte_immediate = 0xaa   ← buffer unwritten immediately after sceCdRead()
nosync_byte_after_spin = 0x31  ← buffer written before sceCdSync(0) returns
nosync_byte_after_sync = 0x31  ← same value confirmed after sync
```

The DMA transfer completes and writes data to the buffer **before** `sceCdSync` signals done.
The sync primitive waits for drive/controller readiness, not for the DMA transfer itself.
This means a brief spin after `sceCdRead` may yield valid data without `sceCdSync` — but this
is not guaranteed behavior.

---

## Finding 4: sceCdRead() Behavior With No Disc (Run 1)

Three distinct regimes:

| Regime | Versions | Return | Error | Notes |
|---|---|---|---|---|
| **Old** | bios–ioprp16 (≤v0x020a) | **1** (queued) | 18 via callback | Starts anyway, error via callback later |
| **Middle** | ioprp165–ioprp214 (v0x020b–v0x0210) | 0 (fail) | **0** (silent) | Immediate fail, no error code set |
| **New** | ioprp224+ (≥v0x0214) | 0 (fail) | **254** (0xFE) | Immediate fail with explicit error |

Transition from silent fail (err=0) to explicit error (err=254): between ioprp214 (v0x0210)
and ioprp224 (v0x0214).

### Neutrino implication
`cdvdman_emu` returns 0 on failure — correct for modern firmware. Games targeting old firmware
expect `sceCdRead` to return 1 and receive an error via callback.

---

## Finding 5: sceCdMmode Support Added at ioprp165

```
ioprp14/15/16  (v≤0x020a): mmode_ret = 0  ← call not supported / no-op
ioprp165+      (v≥0x020b): mmode_ret = 1  ← call accepted
```

`sceCdSearchFile` requires `sceCdMmode` to be called first on ioprp165+ to properly enumerate
the disc. Without it, `search_ret=0` even though disk detection succeeds.

**Exception — ioprp224, ioprp23 (v0x0214–v0x0215):** `sceCdMmode` succeeds (ret=1) but
`sceCdSearchFile` still returns 0. PCSX2-specific emulation gap for these two versions.

---

## Finding 6: Concurrent Reads (Run 1, no disc)

| Regime | Versions | 2nd read while 1st in progress |
|---|---|---|
| **Old** | bios–ioprp16 (≤v0x020a) | Returns **1** — second read queued/accepted |
| **New** | ioprp165+ (≥v0x020b) | Returns 0 — second read rejected immediately |

With a disc (Run 2): all versions return `read2_while_busy_ret=0` — no change, concurrent
reads are always rejected when cdvdman has a pending operation.

---

## Finding 7: Memory Layout Milestones

### cdvdman (cdvd_driver) text size growth
```
ioprp14  v0.1.6  14,528b  ← smallest — old era
ioprp15  v0.2.7  19,616b  ← +5 KB: v2.x rewrite
ioprp16  v0.2.10 21,536b
ioprp165 v0.2.11 24,752b  ← sceCdMmode added
ioprp224 v0.2.14 30,368b
ioprp234 v0.2.16 33,552b  ← BSS restructured (91 KB → 52 KB)
ioprp250 v0.2.1c 39,520b
ioprp260 v0.2.20 40,224b  ← second BSS drop (52 KB → 35 KB)
ioprp310 v0.2.26 50,464b  ← largest
```
Text grew **3.5× from ioprp14 to ioprp310**.

### cdvdman BSS restructuring
```
~91,500b  bios–ioprp23     (monolithic static buffers)
~51,900b  ioprp234–255     (-40 KB at v0.2.16 — large buffer moved or dynamic)
~35,200b  ioprp260–271     (-17 KB at v0.2.20 — further reduction)
~54,300b  ioprp271_2–310   (+19 KB at v0.2.22 alt build — different target hardware)
```

**ioprp271 vs ioprp271_2** — same version (v0x0222), BSS 35,584b vs 54,304b. Two builds
for different hardware revisions (e.g., DTL vs consumer, or fat vs slim PS2).

### IOP free memory after CDVD modules loaded
```
ioprp14       1790 KiB  ← most free (small cdvdman v0.1.6)
ioprp260      1778 KiB  ← local maximum after BSS reduction
bios_baseline 1772 KiB
ioprp253      1713 KiB  ← least free (peak cdvdman v0.2.1d)
```
All versions leave >1700 KiB free for game modules.

### cdvdman load address evolution
```
bios/ioprp14  0x1ce30   (IOP OS v0.9.1, small kernel)
ioprp15       0x1d830
ioprp205      0x1e330
ioprp224      0x1f430
ioprp260      0x22330   (IOP OS v2.2, larger kernel)
ioprp310      0x22930
```

---

## Finding 8: IOP ioman fio_read = 2048 for ALL Versions (Run 5)

`open("cdrom0:\\TEST.BIN;1") + read(2048)` returns exactly 2048 bytes across **all 33 IOPRP
versions** when the reentrant `sceCdRead` (issued from inside the callback) is fully synced
before the ioman open is attempted.

```
fio_read = 2048   ALL versions (bios_baseline through ioprp310, dnas variants)
```

Run 4 variability (0 / -1 / -16 for many versions) was caused by the reentrant `sceCdRead`
leaving cdvdman in a busy state. The ioman cdrom0 driver internally calls cdvdman, so an
outstanding read caused open or read to fail. Once `iop_cdvd_sync()` is called for the
reentrant read before proceeding to the ioman section, all versions cleanly return 2048.

For SYNC_TIMEOUT versions (ioprp250/253/dnas280/dnas300/300_4/dnas300_2): the timeout handler
calls `sceCdStop()` which clears cdvdman busy state, allowing the ioman open to succeed
despite the reentrant read not having completed normally.

### Neutrino implication
`cdvdman_emu`'s ioman/cdrom0 interface must not be called while a cdvdman read is in progress.
The open/read path must internally wait for any outstanding operation to complete.

---

## Finding 9: sceCdSt* Streaming — Four Behavioral Eras (Runs 7 + 8)

The streaming API (`sceCdSt*`) divides across firmware versions into four distinct regimes.
Full reason arrays (Run 7) and the parameter sweep (Run 8) together establish:

1. **All streaming callbacks are reason=1 (`SCECdFuncRead`)** — in every era.
2. **Callback count is driven by `bankmax`, not by `sectors-per-read`** — for ioprp165+.
3. **`sceCdStStop()` may add one final reason=8** — era-dependent (see below).

### Era 0: bios_baseline, ioprp14 (v≤0x0106)
```
st_init=1, st_start=0 (bios) / 1 (ioprp14)
cb_count grows with test duration — not a fixed count per session
```
Callback fires once per bank fill event. The count is **not fixed**: it increases with
test duration because the drive keeps filling banks and each fill triggers a new callback.
Longer sector reads mean longer pacing delays mean more bank fills mean more callbacks.
`sceCdStStop()` fires reason=1 (not reason=8) — stop uses the same reason code as reads.

Note: `st_start=0` on bios_baseline because `sceCdMmode` was not called before streaming.

### Era 1: ioprp165 (v0x020b)
```
st_init=1, st_start=1
cb_count = bankmax + X  (X depends on bufmax; X≈3 for bufmax=32, X→0 for bufmax=128)
all reason=1, independent of sectors-per-read
```
Callback fires once per bank fill. The count stabilises to a **fixed value per
(bufmax, bankmax)** pair — the drive does not keep triggering callbacks indefinitely.
The "extra" callbacks above `bankmax` reflect bank fills during the 200 ms pre-fill window
before the application begins reading. `sceCdStStop()` fires no reason=8.

### Era 2: ioprp202–23 (v0x020d–0x0215)
```
st_init=1, st_start=1
cb_count = bankmax + X + 1  (same X as Era 1, plus one final reason=8)
reasons: (bankmax+X)×1  then  8
```
Identical behaviour to Era 1 for streaming reads. However, `sceCdStStop()` always fires
`SCECdFuncBreak` (8) as the **final** callback — always last regardless of bufmax/bankmax/
sectors-per-read. This is completely consistent across the entire sweep.

### Era 3: ioprp234–255 (v0x0216–0x021d)
```
st_init=1, st_start=1
cb_count = bankmax  (exactly — one callback per bank, initial fill only)
all reason=1; reason=8 appears only for long-running tests (timing-dependent)
```
The clearest regime. `cb_count = bankmax` exactly across all tested bufmax values (16–128)
and all sector sizes. The drive fires one `SCECdFuncRead` callback per bank on initial fill;
once all banks are filled no further callbacks are generated during streaming.
`sceCdStStop()` fires reason=8 only asynchronously (when a bank fill overlaps the stop).
For short-running tests the stop resolves synchronously with no callback.

Run 7 observed `cb_count=4` with `bankmax=4` — now confirmed as `cb_count = bankmax`.
The earlier interpretation ("one callback per sceCdStRead call") was incorrect.

### Era 4: ioprp260+ (v≥0x0220) and all dnas variants
```
st_init=0, st_start=0, cb_count=0
```
`sceCdStInit` returns 0 because the streaming functions moved out of cdvdman. Per the
official PS2 SDK documentation: *"Starting with Library Release 2.7, processing for the
streaming function group was split off into the cdvdstm.irx module."*

The test module imports `sceCdSt*` from cdvdman; on ioprp260+ those slots are stubs that
return 0. The streaming API is intact — it simply lives in `cdvdstm.irx` instead.
The transition point (cdvdman v0x021d → v0x0220) matches exactly where st_init goes to 0.

### Mechanism: streaming uses sceCdRead internally (confirmed by CDVD read log, Run 8)

PCSX2 CDVD read logging directly shows which `CDRead` calls are issued during the streaming
test. The block sizes in the log confirm the mechanism:

| Firmware | CDRead block size | Bank-aware? |
|---|---|---|
| bios_baseline, ioprp14 | **always 16 sectors** (hardcoded) | No |
| ioprp165, ioprp214, ioprp23 | **= `bank_size`** for bank≥16sec; 16 for smaller banks | Yes (with floor) |
| ioprp255 | **= `bank_size` exactly** for every tested configuration | Yes (exact) |

For ioprp255 (Era 3), every single CDRead issues exactly `floor(bufmax/bankmax)` sectors —
the bank size — across all 12 tested (bufmax, bankmax) combinations. `cb_count = bankmax`
because the drive issues exactly one CDRead per bank on start, and does not issue further
reads proactively.

For ioprp165/214/23 (Eras 1–2), the dominant CDRead block size equals `bank_size` for all
configurations with bank_size ≥ 16 sectors. For very small banks (bank < 16) the read size
floors at 16 sectors. Additional smaller or larger reads visible in some windows are
background reads from the previous test iteration bleeding through (these eras pre-fill
aggressively, so reads issued during one (bufmax, bankmax) session overlap the next).

For bios/ioprp14 (Era 0), the CDRead block size is hardcoded at 16 sectors regardless of
bank geometry. The streaming implementation in these early versions is not bank-aware.

All streaming callbacks are reason=1 — the same as a direct `sceCdRead` completion callback.
There is no separate streaming callback reason. Each CDRead completion fires the registered
callback through the same path as an explicit sceCdRead.

This explains every observation:

- **All reasons = 1**: callback is the sceCdRead completion, fired once per CDRead.
- **CDRead block = bank_size**: streaming issues one internal sceCdRead per bank of exactly
  `floor(bufmax/bankmax)` sectors.
- **cb_count = bankmax** (Era 3): one CDRead per bank on start, no further reads.
- **cb_count = bankmax + X** (Era 1/2): X additional CDReads are issued during the pre-fill
  window; X shrinks as bank_size grows (larger banks take longer to fill in the same window).
- **Era 0 continuous growth**: streaming keeps issuing new 16-sector CDReads as each completes,
  reading indefinitely regardless of application consumption.
- **reason=8 from sceCdStStop() (Era 2)**: `StStop` calls `sceCdBreak` to abort the in-flight
  background CDRead, which fires reason=8 through the break path. Era 3 does not do this.

### Neutrino implication
`cdvdman_emu`'s streaming should drive itself by calling its own internal `sceCdRead` path —
one call per bank. This naturally fires the user callback with reason=1 for each bank fill
with no special streaming callback code needed. The target read-ahead is `bankmax` once on
start (Era 3 behaviour): fill all banks initially, then issue one new internal `sceCdRead` per
bank whenever `sceCdStRead` drains it.

`cdvdman_emu`'s `sceCdStStop()` fires `SCECdFuncRead` instead of `SCECdFuncBreak` (8).
For Era 2 firmware (ioprp202–23) games that dispatch on the stop callback reason, neutrino
will deliver the wrong value. Fix: route `sceCdStStop()` through the internal break path.

For Era 4 (lib 2.7+ firmware): games that load `cdvdstm.irx` expect the streaming functions
to be exported by a separate `cdvdstm` library, not `cdvdman`. Neutrino already has a
`cdvdstm` export table stub (`exports.tab:209`) — it needs to be populated with the actual
streaming implementation to support these games.

---

## Read Speed Table (Run 9 — PCSX2, all IOPRP versions)

Tests: `sceCdRead` (3×128 sectors = 768 KiB), `fioRead_large` (3×128-sector reads, 1 `read()` call each),
`fioRead_small` (128×1-sector `read()` calls), `sceCdStRead` (STMBLK mode, 4 banks×16 sectors, 256 KiB total, 200 ms pre-fill).
All IOP values in KiB/s from IOP system clock. EE values from ps2_clock (576 kHz).

CD 1× speed = 150 KiB/s (raw), ~1230 KiB/s ≈ 8.2× for data sectors (2048-byte logical read).

### Interface summary

| Interface | Typical KiB/s | Notes |
|---|:---:|---|
| IOP `sceCdRead` | 1306–1341 | Very stable; ~8.5–8.9× single-speed |
| IOP `fioRead_large` | 1223–1237 | −6% vs sceCdRead; ioman overhead |
| IOP `fioRead_small` | 1219–1241 | ≈ fioRead_large; per-call overhead negligible |
| IOP `sceCdStRead` era 0–2 (bios–ioprp23) | 1611–2262 | Variable PCSX2 emulation |
| IOP `sceCdStRead` era 3 (ioprp234–255) | 3312–3419 | **~2.7× sceCdRead**; consistent jump |
| EE `sceCdRead` | 1220–1234 | ps2_clock measurement; aligns with IOP |
| EE `sceCdStRead` era 0–2 | 2227–2294 | Slightly higher than IOP |
| EE `sceCdStRead` era 3 | 3373–3495 | Same jump as IOP |

### Per-version read speed

`—` = test skipped or failed. EE fioRead broken from ioprp21+ (cdrom0: path mangled by newer firmware). EE READ_SPEED not run for ioprp224/ioprp23 (search_ret=0). sceCdStRead fails from ioprp260+ (init_ret=0; functions moved to cdvdstm.irx).

| Version | EE sceCdRead | EE fioRead | EE sceCdStRead | IOP sceCdRead | IOP fioRead_lg | IOP fioRead_sm | IOP sceCdStRead |
|---|---:|---:|---:|---:|---:|---:|---:|
| bios_baseline | 1227 | 1228 | 2243 | 1313 | 1230 | 1240 | — (start=0) |
| ioprp14 | 1229 | 1229 | 2246 | 1313 | 1232 | 1236 | 733 † |
| ioprp15 | 1229 | 1226 | 2294 | 1308 | 1233 | 1230 | 2247 |
| ioprp16 | 1232 | 1227 | 2271 | 1311 | 1230 | 1223 | 1614 |
| ioprp165 | 1230 | 1226 | 2280 | 1315 | 1235 | 1233 | 2217 |
| ioprp202 | 1227 | 1227 | 2281 | 1315 | 1230 | 1239 | 2219 |
| ioprp205 | 1229 | 1225 | 2257 | 1306 | 1237 | 1231 | 1614 |
| ioprp21  | 1232 | — ‡ | 2277 | 1313 | 1233 | 1233 | 2177 |
| ioprp210 | 1227 | — ‡ | 2227 | 1313 | 1234 | 1238 | 1860 |
| ioprp211 | 1232 | — ‡ | 2255 | 1332 | 1229 | 1236 | 2178 |
| ioprp213 | 1231 | — ‡ | 2268 | 1335 | 1236 | 1227 | 1611 |
| ioprp214 | 1226 | — ‡ | 2268 | 1337 | 1233 | 1232 | 2164 |
| ioprp224 | — § | — § | — § | 1337 | 1227 | 1222 | 2248 |
| ioprp23  | — § | — § | — § | 1330 | 1229 | 1237 | 2262 |
| **← Era 3: sceCdStRead speed jump at ioprp234 →** | | | | | | | |
| ioprp234 | 1232 | — ‡ | **3385** | 1328 | 1234 | 1221 | **3393** |
| ioprp241 | 1230 | — ‡ | **3446** | 1339 | 1232 | 1232 | **3388** |
| ioprp242 | 1230 | — ‡ | **3400** | 1338 | 1231 | 1231 | **3312** |
| ioprp243 | 1232 | — ‡ | **3373** | 1339 | 1232 | 1229 | **3334** |
| ioprp250 | 1230 | — ‡ | **3398** | 1335 | 1230 | 1233 | **3351** |
| ioprp253 | 1226 | — ‡ | **3495** | 1334 | 1227 | 1230 | **3397** |
| ioprp255 | 1220 | — ‡ | **3459** | 1330 | 1230 | 1230 | **3419** |
| **← Era 4: sceCdSt* in cdvdstm.irx →** | | | | | | | |
| ioprp260   | 1226 | — ‡ | — (init=0) | 1338 | 1232 | 1226 | — (init=0) |
| ioprp271   | 1230 | — ‡ | — (init=0) | 1341 | 1231 | 1226 | — (init=0) |
| ioprp271_2 | 1234 | — ‡ | — (init=0) | 1333 | 1231 | 1225 | — (init=0) |
| ioprp280   | 1234 | — ‡ | — (init=0) | 1330 | 1231 | 1233 | — (init=0) |
| ioprp300   | 1232 | — ‡ | — (init=0) | 1336 | 1231 | 1228 | — (init=0) |
| ioprp300_2 | 1228 | — ‡ | — (init=0) | 1337 | 1230 | 1231 | — (init=0) |
| ioprp300_3 | 1228 | — ‡ | — (init=0) | 1328 | 1231 | 1219 | — (init=0) |
| ioprp300_4 | 1232 | — ‡ | — (init=0) | 1334 | 1223 | 1230 | — (init=0) |
| ioprp310   | 1226 | — ‡ | — (init=0) | 1334 | 1228 | 1229 | — (init=0) |
| dnas280    | 1232 | — ‡ | — (init=0) | 1337 | 1234 | 1232 | — (init=0) |
| dnas300    | 1230 | — ‡ | — (init=0) | 1341 | 1225 | 1232 | — (init=0) |
| dnas300_2  | 1228 | — ‡ | — (init=0) | 1335 | 1228 | 1232 | — (init=0) |

† ioprp14 sceCdStRead IOP=733 KiB/s: seek anomaly — first streaming session of the run; disc head starting
from LSN 0. All subsequent versions unaffected (pre-fill covers seek time).

‡ EE fioRead broken from ioprp21 onwards: `open("cdrom0:\\TEST.BIN;1")` returns error immediately (kb=0,
ticks<1000). Newer firmware truncates/mangles the cdrom0: path. `sceCdRead` (LSN-based) and IOP fioRead
(different cdrom0 path handling) are unaffected.

§ EE READ_SPEED not run for ioprp224/ioprp23: `sceCdSearchFile` returns 0 for these versions in PCSX2
(no file handle to pass to the speed test).

---

## Finding 10: CDRead Sector Patterns by Era (Run 11)

Run 11 captured PCSX2's low-level CDRead log alongside the streaming test output. Every
CDRead issued by the CDVD driver is visible — both the sector address, block count, and
reported sector byte size. All 29 firmware versions were tested with B=32, K=4 (bank=8 sectors).

### CDRead summary by era

| Era | Versions | CDRead blk | Sector sz | Re-reads on ring-full |
|-----|----------|:----------:|:---------:|:---------------------:|
| 0A | v1.40 | **16** | 2048 | **Yes** (22 re-reads) |
| 0B | v1.46 | 8 | 2048 | No |
| 1 | v1.50–v1.65 | 8 | 2048 | No |
| 2 | v2.02–v2.30 | 8 | 2048 | No |
| 3 | v2.34–v2.55 | 8 | 2048 | No |
| 4 | v2.60–v3.10 | 8 | **2340** | No |

### Era 0A (v1.40): 16-sector CDRead, timer fires unconditionally

The v1.40 cdvdman issues CDReads in **16-sector (2-bank) chunks** regardless of bank
geometry. When the ring buffer is full, the timer continues to fire and re-issues the
CDRead from the **same sector position**, overwriting previously fetched data. The drive
advances only after the consumer drains at least one bank. 22 re-reads were observed
during the B=32 K=4 S=1 sweep.

Callback behaviour: one callback fires per timer tick regardless of ring state. The
callback count grows unboundedly with test duration (`cb` grows with `S`):

```
S=1:  cb=7   S=4:  cb=7   S=16: cb=14  S=32: cb=25
```

The re-read is a direct consequence of the tick-driven model: the timer does not inspect
whether the destination bank slot is already valid before issuing the next CDRead.

### Era 0B (v1.46): 8-sector CDRead, timer-driven, no underflow

v1.46 switched to **8-sector (1-bank) CDReads** and eliminated re-reads: when the ring is
full the timer fires a callback but issues no CDRead. The callback count still grows
unboundedly with test duration — v1.46 is not capped:

```
S=1: cb=8   S=4: cb=8   S=16: cb=15   S=32: cb=26
```

All S values succeed (`ok=1`). The timer fires often enough to keep up with even the
fastest consumer reads tested here.

### Era 1 (v1.50–v1.65): timer capped at 8 callbacks; ring underflow for large S

Starting at v1.50, the callback count **caps at 8** regardless of how much data the
consumer reads:

```
S=1:  cb=8   S=4:  cb=7   S=8:  cb=8   S=16: cb=8   S=32: cb=8
```

With only 8 banks pre-filled (8 × 8 = 64 sectors) and no further refills, large consumer
reads exhaust the ring:

- S≤4 (16 sectors consumed): ring holds ~64 sectors → no underflow → `ok=1`
- S=16 (64 sectors consumed): ring just empties → `ok=0` (4th read fails)
- S=32 (128 sectors consumed): ring empties after 2 reads → `ok=0`

The timer stops after 8 firings; no demand-driven refill exists yet.

### Era 2 (v2.02–v2.30): same as Era 1, plus reason=8 on stop

Callback counts and underflow behaviour are identical to Era 1 (cap at 8–9 streaming
callbacks). The only addition is the `sceCdStStop()` callback delivering `reason=8`
(`SCECdFuncBreak`) as the final event, explaining the `cb=9` vs `cb=8` split observed in
Run 10:

```
v2.02 S=1: cb=9 r: 1 1 1 1 1 1 1 1 8   (8 streaming + 1 stop)
v2.02 S=8: cb=8 r: 1 1 1 1 1 1 1 8     (7 streaming + 1 stop, ok=0)
```

Ring underflow now also appears at S=8 for some sub-versions, suggesting the cap
tightened to 7 actual streaming callbacks (before the stop callback). Consistent with
Finding 9's explanation that `sceCdStStop()` calls `sceCdBreak` to abort the in-flight
background CDRead, which fires reason=8.

### Era 3 (v2.34–v2.55): demand-driven, 1 callback per CDRead

CDRead size stays at 8 sectors. The timer is gone: each CDRead completion fires exactly
one callback, and a new CDRead is issued per bank consumed. The callback count now
follows consumption:

```
S=1: cb=4   S=2: cb=4   S=4: cb=5   S=8: cb=7   S=16: cb=8   S=32: cb=5
```

With B=32, K=4, bank=8: pre-fill issues exactly `bankmax=4` CDReads → 4 callbacks. Each
additional bank consumed issues 1 more CDRead → 1 more callback. `ok=1` for all S values
— demand-driven refills keep up with any consumer rate.

The observed CDRead positions for S=1 confirm clean sequential fills with no re-reads:
```
Sector 394 (+0)   bank 0 → cb fires
Sector 402 (+8)   bank 1 → cb fires
Sector 410 (+16)  bank 2 → cb fires
Sector 418 (+24)  bank 3 → cb fires   ← ring full; no further CDReads for S=1
```

### Era 4 (v2.60–v3.10 / cdvdstm): pre-fill silent, ring-full fires 1 callback

cdvdstm issues CDReads in **8-sector chunks** but uses a **raw sector size of 2340 bytes**
(vs 2048 for all earlier versions). 2340 = full CD sector minus the 12-byte sync pattern
(header + subheader + data + EDC + ECC). cdvdstm reads the raw sub-channel format and
strips/processes it internally.

The callback model is restructured: callbacks do **not** fire during pre-fill. One callback
fires when the ring first becomes **completely full** (all `bankmax` banks loaded). Subsequent
callbacks fire one-per-bank as each refill CDRead completes:

```
S=1: cb=1   S=2: cb=1   S=4: cb=2   S=8: cb=4   S=16: cb=5   S=32: cb=5
```

For S=1: pre-fill 4 CDReads → ring full → `cb=1`. Consumer reads 1 sector = ⅛ bank →
no refill triggered → total `cb=1`.

For S=16: pre-fill → `cb=1`; consumer reads 64 sectors = 8 banks consumed; only 4 refill
callbacks complete within STREAM_READS=4 loop → `cb=5`.

The CDRead positions for S=32 are the longest sequence (19 CDReads observed):
```
Sector 394 (8 blks, sz=2340)  ← bank 0  (no cb)
Sector 402 (8 blks, sz=2340)  ← bank 1  (no cb)
Sector 410 (8 blks, sz=2340)  ← bank 2  (no cb)
Sector 418 (8 blks, sz=2340)  ← bank 3  → ring full → cb=1 fires
Sector 426 (8 blks, sz=2340)  ← refill  → cb=2 fires
Sector 434 (8 blks, sz=2340)  ← refill  → cb=3 fires
...
```

All cdvdstm versions (v2.60–v3.10) produce **identical** CDRead patterns and callback counts.

### cb(S) table for B=32 K=4 — all versions

| Version | S=1 | S=2 | S=4 | S=8 | S=16 | S=32 | ok for large S |
|---------|----:|----:|----:|----:|-----:|-----:|:--------------:|
| v1.40 | 7 | 7 | 7 | 10 | 14 | 25 | ✓ (timer keeps up) |
| v1.46 | 8 | 7 | 8 | 10 | 15 | 26 | ✓ (timer keeps up) |
| v1.50 | 8 | 7 | 7 | 8 | 8 | 8 | ✗ S≥16 |
| v1.60 | 8 | 7 | 7 | 8 | 8 | 8 | ✗ S≥16 |
| v1.65 | 8 | 7 | 7 | 8 | 8 | 8 | ✗ S≥16 |
| v2.02 | 9 | 8 | 8 | 8 | 9 | 9 | ✗ S≥8 |
| v2.05–v2.21 | 9 | 8 | 8 | 9 | 9 | 9 | ✗ S≥16 |
| v2.24–v2.30 | 9 | 8 | 8 | 8 | 9 | 9 | ✗ S≥16 |
| v2.34–v2.55 | 4 | 4 | 5 | 7 | 8 | 5 | ✓ (demand-driven) |
| v2.60–v3.10 | 1 | 1 | 2 | 4 | 5 | 5 | ✓ (cdvdstm) |

Note: for Era 2, the last callback in each run is always reason=8; counts shown include it.

### Neutrino implications

**Sector size 2340**: `cdvdman_emu` streaming (invoked via cdvdstm.irx) must request raw
sub-channel sectors (CDVD raw mode) and strip the header/subheader/EDC/ECC bytes before
writing data into the ring buffer. If the underlying read delivers 2048-byte logical sectors
instead, the per-sector byte offset seen by the game will be wrong.

**Timer-based era underflow**: Eras 1–2 (v1.50–v2.30) games that use large `S` values
per `sceCdStRead` call may stall if Neutrino's streaming doesn't replicate the timer
behaviour. However, those games were written for firmware that also exhibited the underflow,
so they should not request more sectors than the ring holds in a single call.

**Era 0B (v1.46) vs Era 1 (v1.50)**: v1.46 has an uncapped timer; v1.50+ cap at 8. This
is the only version-pair boundary within the "timer-driven" group where application-visible
behaviour (whether S=32 succeeds) differs. Games targeting v1.46 hardware are unlikely to
exist in practice, but the boundary is documented here.

---

## Finding 11: cdvd Command Callbacks — EE vs IOP Reason Codes; GetToc Firmware Split (Run 12)

Which `sceCd*` commands fire the user callback, and with what reason code, measured two ways:
the **IOP-direct** path (cdvdman called directly from an IOP thread = the `ECS_EXTERNAL` path
cdvdfsv uses) and the **EE** path (libcdvd → cdvdfsv → cdvdman). They differ.

**IOP-direct** (cdvdman's own `sceCdCallback`) — reasons match the ps2sdk `SCECdvdCallbackReason`
enum exactly, uniform across all firmware except GetToc:

```
Read     -> 1
GetToc   -> 3 (v1.40-v1.65)  /  7 (v2.02+)   ← firmware-dependent
Seek     -> 4
Standby  -> 5
Stop     -> 6
Pause    -> 7
Break    -> 8
```

**EE** (libcdvd, delivered through cdvdfsv) — different, uniform across all firmware:

```
Read     -> 1
GetToc   -> (no callback)
Seek     -> 5      Standby -> 6     Stop -> 7     Pause -> 8
Break    -> 1      (fires the aborted Read's callback, not a Break code)
```

So the +1 shift (Seek/Standby/Stop/Pause), the GetToc suppression, and Break→Read are introduced
by **cdvdfsv's EE callback delivery**, not by cdvdman.

### Neutrino implication
`cdvdman_emu`'s IOP-side reason codes (which use the ps2sdk enum, including `Break=8`) are
**correct** — they match the IOP-direct path. Any EE-visible remapping belongs in `cdvdfsv`.
GetToc reason `7` on v2.02+ (neutrino emits `3`) is the only IOP-side divergence. Raw data:
`results/cb_funcs_ee.txt`, `results/cb_funcs_iop.txt`.

---

## Finding 12: User Callback Fires During Streaming (Run 13)

During `sceCdStRead` streaming, the **general** `sceCdCallback` fires **once per bank-fill**,
all with `reason = 1` (Read), uniform across every firmware. (v2.02+ append a single `reason 8`
/ Break from the `sceCdStStop` teardown.)

### Neutrino implication
`cdvdman_emu` firing `user_cb` for `ECS_STREAMING` bank-fill reads is **correct** — it matches
hardware. Raw data: `results/cb_stream_iop.txt`.

---

## Finding 13: Streaming Is Exclusive — Concurrent Disk Access Rejected (Run 14)

A normal `sceCdRead` issued while a stream is active is **rejected** (returns 0, never serviced);
the stream stays intact (16/16 sectors, no corruption); and the rejected read fires **no callback**.
Pushing it makes the drive jam (`Read Time Out 10000msec`).

```
concurrent_read: first_ret=0  data_diff=1  [read WRONG/none]   ← rejected, never serviced
stream:          got=16/16    data_diff=0  [stream OK]         ← stream uncorrupted
cb_count: all reason 1 (only the stream fills; the rejected read fires none)
```

This is confirmed by **Sony SDK v3.0.2**, which lists 16 libcdvd disk-access functions (incl.
`sceCdRead`, `sceCdGetToc`, `sceCdSeek`, `sceCdSearchFile`, `sceCdSync`, `sceCdStatus`-adjacent
status calls) that **cannot be used during streaming**. Streaming is exclusive by spec.

### Neutrino implication
A conforming game issues no concurrent disk access during streaming — so **concurrency is ruled
out as a cause of streamed-audio corruption** (e.g. Giants: Citizen Kabuto). neutrino was *more
permissive* (it only rejected when a fill happened to be in flight); added `STREAM_REJECT` guards
to all the libcdvd disk-access paths so streaming is exclusive, matching the spec. Raw data:
`results/cc_stream_iop.txt`.

---

## Finding 14: Drive Status During Streaming — Firmware Split (Run 15)

`sceCdSync` / `sceCdStatus` return a **fixed** state during streaming (the stream runs on a
separate path, invisible to the command interface) — and that fixed state **changed between SDK
revisions**:

```
during streaming, SDK <= v2.3.0 (<234) : sceCdSync(1) -> 1 (busy),  sceCdStatus -> 0x12 (Seek)
during streaming, SDK >= v2.3.4 (>=234): sceCdSync(1) -> 0 (idle),  sceCdStatus -> 0x0A (Pause)
sceCdGetReadPos = 0 and sceCdGetError = 0 in both eras.
after sceCdStStop : sceCdStatus -> 0x06 (Read) on <=v1.65,  0x0A (Pause) on v2.02+
```

### Neutrino implication
Spec-violating games (incl. multi-process EE+IOP titles) that poll these during streaming must
see the same values a real PS2 of that era did. `cdvdman_emu` now returns the fixed state during
streaming, selected per-game from the new `cdvdman.sdk` compatibility integer
(`cdvdman_settings.sdk_revision`, M*100+m*10+p): `<234` → busy/Seek, else idle/Pause. The exact
flip point in 231–233 is untested. Raw data: `results/st_status_iop.txt`.

---

## Still Needed

- **IOP SYNC_TIMEOUT on ioprp250/253/dnas280/dnas300/300_4/dnas300_2**: reentrant read from
  callback does not complete within 5 seconds on these versions. May indicate cdvdfsv interference
  or a version-specific reentrant read restriction. `sceCdStop()` recovers cdvdman state so
  subsequent ioman access still works, but the root cause is unknown.
- **`cb_called_by_fio`**: answered on the IOP side in Run 12 — a `cdrom0:` `open()/read()`
  (`ECS_IOOPS`) **does** fire `sceCdCallback` with `reason 1` (Read), all versions. Confirming the
  same on the EE side across all versions is still open.
- **ioprp224/ioprp23 EE search failure**: `sceCdSearchFile` returns 0 — PCSX2-specific gap
  or genuine firmware difference.
- **Real hardware validation**: interrupt-context callback, thread priority behaviour, and
  ioprp path loading confirmed in PCSX2 but not yet on hardware.
