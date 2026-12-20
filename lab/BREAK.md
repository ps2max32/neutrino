# sceCdBreak: what the real cdvdman does

`cdbreak.elf` (`ee/cdbreak`, with `iop/cdbreak` inside it) resets the IOP with
each IOPRP image (the ROM's modules first, then V140 ... V310, as ee_core does:
imgdrv.irx and `rom0:UDNL img0:`), loads cdbreak.irx and calls sceCdBreak in
several situations. The module writes its text to EE memory (0x1C00000, a slot
per version); `cdbreak.elf dump <file>` writes it to the host afterwards.

```
make -C ee/cdbreak       # -> build/apps/neutrino/lab/cdbreak.elf (builds the IRX too)
cdbreak.elf run brk V140,V146,V150     # the IOP resets: no more output
cdbreak.elf dump host:brk/g1.bin       # after the host link is back
```

`brk/` (next to the ELF) holds `IMGDRV.IRX` (neutrino's imgdrv.irx) and the
images as `V140.IMG` ... `V310.IMG`, the same files as the `iso` target copies
(`ioprp/<version>/<file>`, see `Makefile`). The dump is the text of each
version's slot after a 16-byte header (its first word: the length).

A disc must be in the drive (a DVD; the results below are GT4, DVD-9). Run a
few versions at a time: a run of all 30 at once hung the PS2 after some
versions (each group of 3-6 versions passes). A reset of the PS2 clears the
results.

## The cases

Each case is followed by a 32-sector read that is compared with a reference
read (`next:`): all of them read right after every break, in every version.

- `idle`: sceCdBreak with nothing running.
- `read seek +0`: a 256-sector read far from the head, broken ~55 us after
  sceCdRead (before the drive has done anything).
- `read seek +3000`: the same, broken 3 ms later (during the seek).
- `read seq +15000`: a 256-sector read where the head is, broken 15 ms later
  (during the transfer).
- `seek +3000`: sceCdSeek, broken 3 ms later.
- `chain +15000`: the callback starts the next 8-sector read from the callback
  (interrupt context), as GUN's FILEIO does; broken after 15 ms.

Each is run from a thread (`thread`), from a thread between CpuSuspendIntr and
CpuResumeIntr (`suspend`, as GUN's FILEIO does) and from an alarm handler
(`alarm`, interrupt context; not for seek and chain). The three give the same
results, apart from the alarm's later moment (it fires ~350 us after the read).

Columns: `brk` sceCdBreak's return value, `cb` the callbacks (reason, 8 =
SCECdFuncBreak), `err` sceCdGetError after the break (1 = SCECdErABRT), `wr`
the sectors written to the buffer (of 256).

## Results (SCPH-70004, ROM 2.20)

Files: `results/break/scph70004-*.txt`.

The same in every version:

- sceCdBreak returns 1, also from interrupt context and with interrupts off.
- Idle: no callback.
- A read broken during the seek or the transfer stops: the sectors read until
  then are in the buffer (0 in the seek, 48 after 15 ms of transfer), then one
  callback with reason 8 (Break), never reason 1, and SCECdErABRT.
- A seek broken during the seek: one callback with reason 8.
- sceCdSync(1) is done when the callback comes (within ~0.4 ms of the break).
- The next read works.

What differs:

| Version | idle: err | read +0 | seek: err | read from the callback |
|---|---|---|---|---|
| ROM, V140-V150 | 0 | all 256 sectors, cb 8, err 0 | 0 | accepted, never runs (no callback) |
| V160 | ABRT | all 256, cb 8, err 0 | 0 | accepted, never runs |
| V165-V221 | ABRT | all 256, cb 8, err 0 | 0 | accepted, never runs |
| V224-V234 | ABRT | all 256, cb 8, err 0 | 0 | works |
| V241-V255 | ABRT | 0 sectors, cb 8, err 0 | 0 | works |
| V260 | ABRT | all 256, cb **1**, err 0 (break ignored) | 0 | works |
| V270-V271 | ABRT | stays busy > 10 s, no callback, the next read refused | 0 | works |
| V280 | ABRT | stays busy > 10 s, ... | ABRT | works |
| V300-V310 | ABRT | 64 sectors, cb 8, ABRT | ABRT | works |

(V165 and later also return 1 from sceCdMmode, the ROM to V160 20.)

A chain broken during a read: six reads with reason 1, then the running read
ends with reason 8 and ABRT; the callback does not start another read then.

## neutrino (cdvdman_emu)

Before, it did otherwise:

- During a read sceCdBreak returned 0 and did nothing: the read finished and
  the callback said reason 1.
- Idle it set ABRT and called the callback with reason 8 (through a thread:
  it blocks, so not from interrupt context or with interrupts off).

Now (`cdvdman_read.c`, `scmd.c`) it does what all versions agree on: a running
read stops at its next 8 sectors, a running seek at once; SCECdErABRT and a
callback with reason 8; it returns 1 and never blocks. Idle: no callback,
SCECdErABRT from V160 (CDVDMAN 0x020a) on. A broken seek: SCECdErABRT from
V280 (0x0223) on. Not emulated: the versions' differences for a break right
after sceCdRead (all now as a break in the seek: nothing read), and the
callback reads that never run up to V221. A stream fill and cdvdman's own
reads for sceCdSearchFile are not broken (sceCdBreak returns 0 then, as
before); the stream engine stops its fills itself.

GUN (SLUS_211.39, IOPRP300) cancels running reads from its FILEIO with
interrupts off and replies "cancelled" on reason 8. With reason 1 its sound
stream starved and the game froze at the end of the horse ride (#47); with
the fix it goes on, in PCSX2 and on a SCPH-70004.
