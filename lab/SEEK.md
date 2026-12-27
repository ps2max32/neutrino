# Drive timing: seek, read speed, read-ahead

Neutrino's cdvdman_emu reads from fast media (HDD, USB, network), and slows its
reads down to the speed of a real drive (`iop/cdvdman_emu/src/cdvdman_read.c`,
issue #234). This directory holds the program that measured a real drive,
the measurements, and the check of the model against the drive.

## The program

- `iop/cdseek`: cdseek.irx, the tests, on the cdvdman in the PS2's ROM.
- `ee/cdseek`: cdseek.elf, which has cdseek.irx inside it and loads it with
  its arguments. It runs as a normal ELF (from mxlink, ps2link or a browser),
  and goes back to the loader when it is done.

```
make -C ee/cdseek          # -> build/apps/neutrino/lab/cdseek.elf (builds the IRX too)
cdseek.elf [tests] [host:<trace>]
```

The tests are letters (default `iutsrkl`):

| | |
|---|---|
| `c` | certify the drive first (S-command 0x1A with ROMVER, as the browser does before it boots a disc). A loader that does not do it leaves the drive refusing reads. |
| `i` | information only: disc type, volume size, layers |
| `u` | spin-up time after `sceCdStop` and after `sceCdStandby` |
| `t` | read speed over the disc |
| `s` | seek time against the distance |
| `r` | read-ahead: reads after a wait |
| `k` | small skips forward after a read |
| `l` | layers of a dual layer DVD: seeks between and within them |
| `p` | replay a trace (needs the trace argument) |

The disc must be in the drive when the program starts. If the drive tried to
read without one, it can stay busy (N-command 06) until a power-cycle.

## Results (SCPH-70004)

Measured with a Quake III Revolution CD and a Gran Turismo 4 DVD-9 (PTP:
layer 1 starts at the inside as well). Files are in `results/seek/`:
`q3-cd.txt`, `gt4-dvd9.txt`, `gt4-layers.txt`.

- **Read speed**, linear over the disc (CAV), the same for SpinMax and SpinNom:
  - CD: 1372 KiB/s + 6.57 KiB/s per 1000 sectors, at most 3000 KiB/s.
  - DVD: 2129 KiB/s + 1.62 KiB/s per 1000 sectors, at most 5400 KiB/s.
    Each layer from its own start.
- **Seek**: grows with the cube root of the distance d in sectors:
  - CD: 14.9 ms + 4.41 ms * cbrt(d).
  - DVD: 59 ms + 2.0 ms * cbrt(d), plus 50 ms for a change of layer. The DVD
    fit is 16 % above the single-seek measurements, which is what the replay
    below needed.
- **Read-ahead**: after a read the drive goes on reading, into a buffer of 32
  sectors. A read that continues where the previous one ended gets those
  sectors from the buffer. That still takes time, the same on a CD and a DVD:
  1.2 ms for 1 to 4 sectors, 1.5 ms for 8, 1.86 ms for 16. When the buffer is full the drive pauses, and going on
  after that costs CD 11 ms, DVD 30 ms.
- **The same single sector again** (lines `seek from <lsn> +0`): DVD 1.2 ms,
  from the buffer; CD 13-35 ms, a seek. The sector before it (`-1`) costs a
  seek on both. The last sector of a longer read again: CD 22 ms on average
  (203 times in the Quake III replay). Not measured on a DVD; the model takes
  a seek.
- **Spin-up**: 1.2-2.2 s after `sceCdStop`, 0.2 s after `sceCdStandby`.
- Not in the model: streams of small reads hiccup by 22-42 ms twice per 64
  sectors.

PCSX2's model (CDVD.cpp) is different. It uses a fast seek of 30 ms below
4371 (CD) / 14764 (DVD) sectors and a full seek of 100 ms, plus half a
rotation, with a 16 sector buffer.

## Checking the model: replay

1. Record a trace: what a game read, as lines `lsn sectors gap`. The gap is
   the time in microseconds between the end of one read and the start of the
   next. These traces came from a temporary `printf` at the start of
   cdvdman_emu's `cdvdman_read_sectors`.
2. Replay it on the real disc: `cdseek.elf cp host:<trace>`. The program
   waits each gap, does each read, and prints `P <i> <lsn> <sectors> <us>`.
3. Compute the model on the same trace:
   `iop/cdseek/model.py <replay log> cd|dvd <trace> [layer 1 start]`.
   It does the same integer steps as cdvdman_read.c.

| Disc | Reads | Drive | Model | Before the model |
|---|---:|---:|---:|---:|
| Quake III (CD), start to the first map | 958 | 12.3 s | 12.4 s | 1.35 s |
| GT4 (DVD-9), start to the menus | 664 | 17.2 s | 16.6 s | 3.9 s |

Traces and replays: `results/seek/{q3,gt4}-{trace,replay}.txt`. GT4's
layer 1 starts at 1622384.

## When the data is in the game's buffer

A read must not only end at the right time: its data must not be there too
early either. The drive leaves the buffer as it is during the seek, and then
fills it at its read speed. LEGO Racers 2 depends on that. It reads its sounds
one by one into the same buffer, and starts the next read while the SPU2 DMA
still sends the previous sound from it. That DMA runs at 1512 KiB/s (measured
on a SCPH-70004), the drive reads that place of the CD at about 1405 KiB/s: it
never catches up, but half a millisecond too early can be too much.

So cdvdman_emu starts each part of 8 sectors as late as the device allows, to
end when the drive would. A device slower than the drive starts earlier.

## Other drives

Only the SCPH-70004 has been measured. Other CDVD firmware (mechacon)
versions may seek and buffer differently: run `cdseek.elf c` with a CD and
with a DVD on them, and compare with the files here.
