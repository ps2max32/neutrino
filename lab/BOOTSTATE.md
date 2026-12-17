# The state a game starts with

A game from disc starts after the system's browser and PS2LOGO. A game from
neutrino starts after a launcher. An IOP reboot does not reset everything, so a
game can find something else than it does from disc. This file records what a
disc boot leaves, measured with the programs below (ROM 2.00, PCSX2, the whole
boot: browser, PS2LOGO, game), and what neutrino leaves.

## Programs

- `ee/bootstate`: stores every register at its first instruction, then waits. For
  comparing the savestates of two boots.
- `ee/spustate`, `iop/spustate`: prints all the SPU2's registers.
- `ee/spudirty`, `iop/spudirty`: a launcher that leaves the SPU2 in a bad state
  (noise in the sample memory, reverb over all of it), then starts neutrino.

`bootstate` and `spustate` must be the boot file of a disc image. PS2LOGO only
accepts a disc with a valid logo: overwrite the boot file inside a copy of a
game's image. In PCSX2 the boot must be the full one (`-slowboot`): a fast boot
skips the browser and PS2LOGO, and leaves an SPU2 that was never initialized.

## EE

The memory from 0x00100000, the scratchpad, and the memories of VU0 and VU1 are
the same: cleared. Registers differ where the system's loader leaves
temporaries ($gp, $sp, $ra, the t registers). No game is known to use them.

## SPU2

The IOP reboot keeps the SPU2's registers and memory. From disc a game gets
what PS2LOGO left:

| | Core 0 | Core 1 |
|---|---|---|
| ATTR | C080: on, not muted, effects on | C081: the same, and core 0 as input |
| MMIX | 0FFF | 0FFF |
| MVOL | 3FFF | 3FFF |
| EVOL | 1428 | 0 |
| AVOL | 0 | 7FFF |
| Effect area (halfwords) | FC810 - FFFFF | EFFF8 - EFFFF |
| Effect | SD_EFFECT_MODE_STUDIO_3 | none: all 0 |
| Voices | off, on the silent sample at 0x5000 | the same |

Most games call `sceSdInit(0)` (SD_INIT_COLD), which sets nearly all of this. A
driver that calls it with SD_INIT_HOT keeps MVOL, EVOL, the effects' settings
and the effect area, and turns the effects on. With a launcher's effect area in
the middle of the memory, the SPU2 writes its effects over the game's samples:
Half-Life (SLES-50504) then has noise in one channel, or no music
([#104](https://github.com/ps2max32/neutrino/issues/104)).

neutrino's `spu2init.irx` sets this state once, before the game starts. It does
not do so when a game reboots the IOP: that keeps the SPU2 from disc too.

`rom0:CLEARSPU`, which the system starts before its browser, cannot be used for
this. It clears 0x3000 bytes of a buffer of 0xC00, 9 KiB past its own memory,
which is harmless only with nothing loaded after it.
