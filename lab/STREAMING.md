# CDVD streaming (sceCdSt*): what neutrino has to emulate

This is the specification for rewriting neutrino's CD/DVD streaming emulation
(`iop/cdvdman_emu/src/streaming.c` and the stream RPCs in `iop/cdvdfsv`). It collects
what is known about the real modules, marks how each fact is known, and lists what is
still open. The goal is to emulate every IOPRP version, not one: where versions differ,
the difference is described and the emulation must be able to follow it.

How a statement is known:

| Mark | Source |
|------|--------|
| **[S]** | The source of ps2sdk's reverse-engineered modules, "based on the module from SCE SDK 3.1.0": `iop/cdvd/cdvdstm/src/cdvdstm.c` (stm), `iop/cdvd/cdvdman/src/cdvdman.c` (man), `iop/cdvd/cdvdfsv/src/cdvdfsv.c` (fsv). Line numbers are for ps2sdk 0e612106e. Only the 2.60+ structure (streaming in cdvdstm) is in there. |
| **[I]** | Import/export tables of the retail modules in the lab set (`CDVDMAN.md`, `CDVDFSV.md`, `CDVDSTM.md`). |
| **[M]** | Measured with the lab on PCSX2 (`RESULTS.md`, findings 9-14). Timing on PCSX2 is not the PS2's; counts that depend on timing are indications, not facts. |
| **[D]** | Sony's documentation (EE device reference 3.0.2, sceCdSt*). |
| **[?]** | Open: not known, or sources disagree. Listed again in "Open questions". |

---

## 1. Where streaming lives, per version

There are **two stream engines in every version**: one for IOP callers and one for the EE.
They have their own buffer, banks, position and error state; they share the drive.

| Versions | IOP stream (`sceCdSt*` from IOP modules) | EE stream (libcdvd `sceCdSt*` through cdvdfsv) |
|----------|------------------------------------------|-----------------------------------------------|
| 1.40-2.55 (cdvdman 0x0106-0x021d) | Inside CDVDMAN: exports 56-61, 67, 68, 77, stream callback slot 0 (`sceCdstm0Cb`, 48) **[I]** | Inside CDVDFSV: it imports `sceCdRead`, `sceCdstm1Cb` (49) and `sceCdSC`, and **none** of `sceCdSt*` (56-61) in any of the 13 versions **[I]** |
| 2.42+ (optional) | A game may ship and load its own CDVDSTM.IRX (variants A/B/C, `CDVDSTM.md`) **[I]** | idem |
| 2.60-3.10 (cdvdman 0x0220+) | CDVDMAN's `sceCdSt*` forward to CDVDSTM through `devctl("cdrom_stm0:", 0x4393/0x4394)`; without CDVDSTM loaded they return 0 **[S]** **[M]** (finding 9, era 4) | CDVDFSV drops `sceCdRead` and `sceCdstm1Cb` **[I]** and forwards the stream RPC to CDVDSTM with `devctl("cdrom_stm0:", 0x4396)` (0x4398 for CDDA) **[S]** (fsv:2931-2937) |

Consequences for neutrino:

- An EE `sceCdStInit` never changes the IOP stream's buffer, and the other way round. A game
  can use both: Giants: Citizen Kabuto (IOPRP224) streams its sound effects from its IOP
  module IOPSFX.IRX (imports `sceCdStInit/StRead/StStart/StStop`) and its music from the
  EE (#145). neutrino today has one state for both (section 8).
- In 2.60+ both engines write cdvdman's single stream flag (`sceCdSC(0|1|2)`), so only one of
  them is *running* at a time; starting one silently takes the drive callbacks from the other
  (man:4751-4760, 4080-4099) **[S]**. Whether the pre-2.60 split (CDVDMAN + CDVDFSV) has the
  same limitation is **[?]**.
- neutrino replaces CDVDMAN and CDVDFSV and fakes CDVDSTM.IRX (`emu-dvd-file.toml`); its
  cdvdman_emu exports an empty `cdvdstm` library. So neutrino must provide both engines
  itself, for every version.

---

## 2. Model: banks

Described from the 2.60+ source **[S]**; the measurements suggest the same model from 2.34
(era 3) and a timer-driven variant before that (section 6).

- `sceCdStInit(bufmax, bankmax, buf)`: `bufmax` is in **sectors**. A bank holds
  `bufmax / bankmax` sectors (integer division; the remainder is unused). The buffer is in
  IOP memory, also for the EE stream (the EE passes an IOP address from
  `sceSifAllocIopHeap`) **[S]** **[D]**.
- Per bank one flag: filled (ready for the reader) or not. Positions: the reader's bank and
  byte offset in it (`cur`, `offs`), the filler's bank (`gp`), and the next LSN to fill.
- **One fill = one drive read of one whole bank** at the stream's LSN, into bank `gp`.
  The LSN advances when the fill is *issued*; the bank is marked filled when it
  *completes* **[S]** (stm:559-593).
- A completed bank is accepted only if the next bank is free and is not the reader's bank.
  Otherwise the bank stays unaccepted and the engine polls with an **8 ms** alarm, sending the
  drive nothing, until the reader frees a bank. So at most `bankmax - 1` banks are visible
  to the reader (plus the unaccepted one in the buffer) **[S]** (stm:532-556).
- A fill that cannot be issued (drive busy) is retried after **200 ms** **[S]**.
- Each fill has a timeout: 15 s for the first fill after Start/Seek/SeekF and during
  retries, otherwise the stream timeout (default 5000 ms, `sceCdSetTimeout(2, ms)`). A
  timeout breaks the read, which completes with SCECdErABRT **[S]**.
- Errors: READ (0x30) or ABRT (0x01) give three re-reads (lsn-32, lsn-16, lsn), other
  errors one re-read. There is no retry limit. The error reaches the reader once **[S]**.
  (neutrino reads images, so read errors are rare; the timeout path matters for slow
  backends.)

## 3. The calls

IOP and EE calls behave the same unless noted. "Waits" means the call sleeps until the
drive's command in flight has completed (`sceCdSync(0)`).

| Call | Effect **[S]** (2.60+) |
|------|-----------------------|
| Init | Sets geometry and buffer, registers the drive callback. Does **not** stop a stream and does not reset positions. Returns 1. |
| Start(lsn, mode) | Copies the mode, clears all banks, sets the LSN, resets reader and (IOP only, see below) filler position, **waits**, marks the stream running and sends `sceCdNop`; the Nop's completion triggers the first fill. Returns 1, or 0 if the Nop was refused (then the stream is not running). Does not wait for data. |
| Read, IOP | **Always blocking** in 3.1.0: `mode` is ignored (man:2606-2625). Sleeps until all sectors are copied, or until an error comes with 0 sectors. Copies with memcpy. A bank is freed at the start of the next step, so a fully read bank stays counted until the next Read. |
| Read, EE | Non-blocking; the EE library loops for STMBLK. Copies with one SIF DMA per contiguous piece and waits for it before freeing the bank and replying. Returns `(u16)sectors | (err << 16)`. |
| Read, both | When the reader has caught up at a bank boundary, the call returns what it has (possibly 0) even if the next bank is ready; the next call gets it. Error 273 (0x111) = "stream not running and buffer empty". |
| Stat | Counts consecutive filled banks from the reader's bank, stopping at the filler's bank: **whole banks** × sectors per bank. The partly read current bank counts as a whole bank. |
| Seek(lsn) | Clears the banks, sets the LSN, resets positions, **waits for the fill in flight** (no break; its data is discarded), then as Start (keeps the mode). |
| SeekF(lsn) | Lazy: only records the new LSN; the next drive callback applies it. Until then Read, Stat and Start return 0. Returns 0 if no stream is running. |
| Stop | Marks the stream stopped, **breaks** the fill in flight (`sceCdBreak`), clears the banks and positions, **waits**, resets cdvdman's last error to 0. After Stop the engine never writes the buffer again. Returns 1. |
| Pause | Marks the stream stopped and **waits** for the fill in flight; keeps the buffer. The completed fill is neither accepted nor dropped. Returns 1. |
| Resume | Marks the stream running and sends `sceCdNop`; its completion accepts the bank filled during the pause and issues the next fill. Returns 1, or 0 if the Nop was refused. |

Details that differ between the two engines **[S]** (and may be bugs of the original):

- EE Start does not reset the filler's bank `gp` (IOP Start does). After an EE stream that
  ended without Stop/Seek the next EE stream can stall (stm:908-909).
- IOP latches READ/ABRT for the reader only during a retry, EE always.
- Resume while a fill is in flight: the Nop is refused and the stream stops silently.

The 20-byte EE request (RPC 0x80000595 function 9, 10 for CDDA) is
`lsn|bufmax, sectors|bankmax, buffer, cmd, trycount | spindlctrl<<8 | datapattern<<16`;
the reply is one int **[S]** (fsv:2931; ee/rpc/cdvd/src/ncmd.c:717-723).

## 4. Interaction with the drive and other commands

- **Drive callback**: cdvdman calls the stream's callback after **every** completed command
  while that stream is running, not only after its own fills: a `sceCdNop`, a seek, the abort
  of a break, another thread's read. The stream treats each one as "the fill in flight
  completed" **[S]** (man:4080-4099). Start and Resume depend on this (they send a Nop).
- **User callback** (`sceCdCallback`): fires once per filled bank with SCECdFuncRead (1);
  SCECdFuncReadCDDA (2) for CDDA streams. A Stop that breaks a fill in flight gives
  SCECdFuncBreak (8) **[S]**. Measured on all versions: once per bank with reason 1, and from
  2.02 a final 8 at Stop **[M]** (findings 9, 12). How many fills happen, and so how many
  callbacks, differs per era (section 6).
- **Normal reads during a stream**: Sony's documentation forbids them until StStop **[D]**.
  The 3.1.0 code does not check for a stream; a read is refused only while the drive is busy
  (a fill in flight), and when it gets in, its completion counts as a fill completion **[S]**.
  The lab measured a rejected read and an intact stream (finding 13) **[M]**, which fits
  "refused while busy". Whether a read issued while the stream is full or waiting is accepted
  on older versions is **[?]**.
- **sceCdSync / sceCdStatus during a stream**: in 3.1.0, `sceCdSync(1)` is 1 only while a
  fill is in flight, `sceCdSync(16/17)` are busy for the whole stream, `sceCdStatus` reports
  the drive **[S]**. Measured: up to 2.30 `sceCdSync(1)` = 1 and status 0x12 (Seek); from 2.34
  `sceCdSync(1)` = 0 and status 0x0A (Pause); after Stop status 0x06 up to 1.65, 0x0A from
  2.02 **[M]** (finding 14).
  The drive is busy up to 2.30 because a full stream does not stop reading: when no bank is
  free, CDVDMAN (and CDVDFSV for the EE stream) reads 16 sectors into a spare buffer, again and
  again, until there is room (disassembly of 2.22's and 2.24's modules). The change is between
  module version 0x215 (2.30) and 0x216 (2.34), which are consecutive. Shadow Hearts
  (SLUS-20347, IOPRP 2.22) depends on it: its loader takes `sceCdSync(1)` = 0 while its FMV
  streams for "the drive is free", and starts a read of its own in the middle of the stream.
  What a game can poll, per version (STSPEC, lines `ST state`, neutrino the same except for 1.65's
  `sceCdSync(17)` when idle):

  | | `sceCdSync(1)` | `sceCdDiskReady(1)` | `sceCdStatus` | `sceCdSync(17)` |
  |---|---|---|---|---|
  | a read or a fill in flight | 1 | 6 | 0x12 while it seeks, then 0x06 | 1; up to 1.60 it waits |
  | just after a read | 0 | 2 | 0x06: the drive reads ahead | 0 |
  | some time after a read | 0 | 2 | 0x0A: its buffer is full | 0 |
  | stream, buffer full, up to 2.30 | 1 | 6 | 0x12 | 1; up to 1.60 it waits |
  | stream, buffer full, from 2.34 | 0 | 2 | 0x0A | 1 |
  | stream stopped | 0 | 2 | 0x0A | 0 |
- **Read path inside cdvdman**: a fill is `sceCdRE`, which reads CDs as raw 2340-byte sectors
  through cdvdman's own buffer, checks the sector IDs and copies 2048 bytes. That is why the
  PCSX2 log shows 2340-byte reads for 2.60+ (finding 10); the data the game gets is 2048
  bytes per sector, as before **[S]** (man:6798-6850).

## 5. Data path to the EE

The ring buffer is in IOP memory. Data moves to the EE only during an EE Read call, by SIF
DMA into the EE address of the request, at most one bank per DMA. The reply is sent after the
DMA has completed **[S]**. Sony asks for a 64-byte aligned EE buffer **[D]**.

## 6. Differences between versions

From the lab (findings 9, 10, 14), all **[M]** on PCSX2; the mechanism before 2.60 is
inferred from the measurements, not from source:

| Era | Versions | Fill model | Callbacks during a stream | Stop |
|-----|----------|-----------|---------------------------|------|
| 0A | 1.40 | Timer-driven, 16-sector reads regardless of banks; re-reads the same LSN when full | grow with time | reason 1 |
| 0B | 1.46 | Timer-driven, one bank per read, no re-reads | grow with time | reason 1 |
| 1 | 1.50-1.65 | Timer-driven, stops after ~8 fills; large reads underrun | ~8 | no extra callback |
| 2 | 2.02-2.30 | As era 1 | ~8 | `sceCdBreak`: reason 8 |
| 3 | 2.34-2.55 | Demand-driven: one bank per read, refill as banks are consumed | one per fill | 8 only if a fill was in flight |
| 4 | 2.60+ (CDVDSTM) | As section 2 | one per fill; none counted during the pre-fill in the lab (see open questions) | 8 if a fill was in flight |

Also per version: `sceCdSync`/`sceCdStatus` during and after a stream (section 4), the
version split of where the EE stream lives (section 1), and whether IOP `sceCdStRead`
honours `mode` before 2.60 **[?]**.

## 7. What a game can observe (the contract)

Whatever the implementation, these must match the version the game was built with:

1. The two engines are independent: own buffer, geometry, position, error.
2. After Stop returns, the buffer is never written again; Pause and Seek wait for the fill
   in flight.
3. Data appears in whole banks; at most `bankmax - 1` banks ahead (2.60+; earlier eras per
   section 6).
4. Stat in whole banks of `bufmax / bankmax` sectors.
5. IOP Read blocking (at least in 2.60+); EE Read non-blocking with `(u16)sectors | err << 16`;
   error 273 when the stream is not running and empty.
6. Return values of every call as in section 3, including SeekF's lazy behaviour.
7. User callbacks: SCECdFuncRead once per filled bank, SCECdFuncBreak when Stop breaks a fill
   (era 2+), counts per era.
8. `sceCdSync`/`sceCdStatus` during and after a stream per era.
9. The stream reads at the speed of the drive: the drive model of `cdvdman_read.c`
   (#234, `SEEK.md`) applies to fills as to other reads, so a stream is neither faster
   nor slower than the real drive (as far as the backend allows).

## 8. neutrino today (master 603b9ba) against this

| # | neutrino | Real | Effect |
|---|----------|------|--------|
| 1 | One stream state; cdvdfsv routes the EE stream RPCs to the IOP `sceCdSt*` exports | Two engines | An EE Init moves the IOP stream's buffer: #145 Giants (IOPSFX's sound data read into a ring that overlaps its own buffers; verified with checksums on a SCPH-70004) |
| 2 | `cdvdman_read_set_stm0_callback` refuses while a read is busy, so Stop/Pause usually leave the callback set and the stream keeps filling after Stop | Stop breaks and waits; nothing after | Writes into memory the game reuses (fixed on branch `stream-stop`; not the cause of #145's sound) |
| 3 | The stream callback runs on every callback event and moves the ring when `StIsReading` is set | Callback on every completion too, but the bank is only accepted by the engine's own logic | Possible ring moves on foreign events; `StIsReading` is set before the read is locked (a window) |
| 4 | Ring counted in sectors (`wr`/`rd`/`streamed`), filled while `bufmax - streamed >= banksize` | Bank flags, at most `bankmax - 1` ahead | More read-ahead than the real drive; Stat in sectors, not whole banks |
| 5 | IOP `sceCdStRead` honours `mode` (non-blocking possible) | Always blocking in 2.60+; earlier [?] | |
| 6 | Init resets positions | Init does not | |
| 7 | Fill retry after 200 ms; no fill timeout | 200 ms, plus 5 s / 15 s timeouts and retries | Rarely matters for images |
| 8 | EE copy: busy-waits on `sceSifDmaStat` | The real module spins too | neutrino's rule: sleep, not spin |
| 9 | User callback: once per fill (fires through `cdvdman_cb_event`) | Per era (section 6) | Era 0-2 counts and the Break at Stop are not emulated |
| 10 | Callback/Status/Sync per era: partly (the lab's finding 14 mentions an SDK-revision setting that is not on master) | Per era | |

## 9. Design of the rewrite

1. **The drive** (`cdvdman_read.c`): one queue of read requests, each tagged with its owner
   (normal read, IOP stream, EE stream). A completion is delivered to its owner; the drive
   model times every read, fills included.
2. **The stream engine**: one implementation, two instances (IOP, EE), the bank model of
   section 2. Fills are issued and completed in thread context; interrupts only wake the
   thread. Waiting is done by sleeping (event flags, DMA completion), never by spinning.
3. **The API**: cdvdman_emu's `sceCdSt*` exports use the IOP instance; cdvdfsv's stream RPC
   uses the EE instance through the `cdvdstm` library cdvdman_emu already exports (as the
   real CDVDFSV talks to CDVDSTM).
4. **A version profile**: everything that differs per version (section 6, the Sync/Status
   values, Break at Stop, blocking IOP read) in one table, chosen by the version of the
   CDVDMAN neutrino replaces (known from the game's IOPRP at the IOP reboot), with a default
   for games without one.
5. **Bugs of the originals** (EE Start without `gp` reset, Resume while running, CDDA
   pre-fill into bank 0): emulated only where a game is known to depend on them; each one
   is listed in the profile so the choice is visible.

## 10. Verification

- **Lab as conformance test**: run the streaming tests (runs 6-15) with neutrino's
  cdvdman_emu as one more "version" and compare with the retail modules. New tests: an IOP and
  an EE stream after each other with different buffers (#145); Stop while a fill is in
  flight; Stat granularity; Read at a bank boundary; a checksum of every sector read against
  the image.
- **Debug build**: a per-read checksum trace (LSN, count, sum) checked against the image on
  the host.
- **Hardware**: Giants: Citizen Kabuto (#145, menu name entry and in-game walking/shooting),
  Max Payne (#63, EE stream for FMV), Macross (#142), then games of the open audio/FMV issues
  (#46, #48, #58, #75, #98, #102, #163, #229, #233) after checking with the trace that they
  stream.

## 11. Open questions

1. Before 2.60: can the IOP and EE stream run at the same time (no shared stream flag)? How
   does CDVDFSV's EE stream use `sceCdstm1Cb`? Needs disassembly of a 2.24 CDVDFSV/CDVDMAN
   (Giants ships IOPRP211 and IOPRP224) or a lab test with both streams.
2. ~~Before 2.60: is IOP `sceCdStRead` blocking regardless of `mode`?~~ Answered by STSPEC:
   before 2.60 mode 0 does not block; from 2.60 every IOP read blocks.
3. The era 0-2 timer model: interval, cap, and what drives it; whether the measured counts
   hold on a real drive or are PCSX2 timing.
4. ~~Era 4 in the lab: no callback counted during the pre-fill, while the 3.1.0 source fires
   the user callback once per bank. Test setup or real?~~ Real, by STSPEC: up to 2.55 the
   user callback gets reason 1 for every fill; from 2.60 it is called once, with reason 8.
5. Normal reads while a stream is full or waiting, per version: accepted (and counted as a fill
   completion) or refused?
6. Which games use the IOP stream, which the EE stream, which both, and which load their own
   CDVDSTM.IRX. Known so far: Giants: Citizen Kabuto both; Max Payne, LEGO Racers 2 and
   Macross (CRI middleware) the EE stream.
7. ~~The exact `sceCdSync`/`sceCdStatus` flip point between 2.30 and 2.34 (finding 14).~~
   Module versions 0x215 and 0x216, section 4.
8. Everything marked [M] on real hardware (the lab's "Still needed").

## 12. State of the rewrite

STSPEC with neutrino's cdvdman_emu as one more version, on PCSX2, against the retail modules
of all 29 IOPRP versions: the same results, except for timing (callback and EE call counts,
Stat while the stream is still filling) and the points below. Two IOP-stream buffers after an
EE stream (#145) stay apart in every version.

Not emulated yet:
- `sceCdSync(16)` from 2.34 waits for the end of the whole stream; here it waits for a read in flight only.
- 1.65's `sceCdSync(17)` is 1 before the first stream of a boot has been stopped (lines `ST state`).
- The fill timeouts (5 s, 15 s) of the real modules.
- Resume on a running stream returns 1 (the real module stops and returns 0); EE Start resets
  `gp` (the real one does not). Section 9.5: only where a game depends on it.
- EE stream Init returns 0 on the retail modules up to 2.13, and v1.40's IOP stream data is
  bad in the lab; both not understood yet, so not emulated.
