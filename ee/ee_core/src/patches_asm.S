/*
  Copyright 2010, jimmikaelkael <jimmikaelkael@wanadoo.fr>
  Licenced under Academic Free License version 3.0
  Review Open PS2 Loader README & LICENSE files for further details.
*/

#include <ee_cop0_defs.h>
#include <syscallnr.h>

#define ABI_EABI64 // force all register names to EABI64 (legacy toolchain)
#include "as_reg_compat.h"

.set push
.set noreorder
.set noat
# .set nomacro                    # Uncomment to set nomacro, to check for hidden macro instructions.

/**************************************************************************
 *
 * .text section
 *
 **************************************************************************/

.text

.globl SRWI_IncrementCntrlFlag
.ent SRWI_IncrementCntrlFlag
SRWI_IncrementCntrlFlag:
# Wait for interrupts to be disabled, to avoid causing a hang if the di instruction binds within an interrupt handler.
    lui     $at, 1
1:
    di
    sync.p
    mfc0    $v0, $12
    and     $v0, $v0, $at       # Wait until EIE == 0
    bne     $v0, $zero, 1b
    nop
    lui     $at, 0x003e
    lw      $v0, -17388($at)
    addiu   $v0, 1
    sw      $v0, -17388($at)

    jr      $ra
    ei
.end SRWI_IncrementCntrlFlag

.set pop

