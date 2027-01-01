/*
  Copyright 2009-2010, jimmikaelkael
  Licenced under Academic Free License version 3.0
  Review Open PS2 Loader README & LICENSE files for further details.
*/

#include "internal.h"
#include "xmodload.h"
#include "cdvdman_read.h"
#include "stream.h"
#include "libcdvd-common.h"

IRX_ID(MODNAME, 1, 1);

//------------------ Patch Zone ----------------------
struct cdvdman_settings_common cdvdman_settings = {MODULE_SETTINGS_MAGIC};

//----------------------------------------------------
extern struct irx_export_table _exp_cdvdman;
extern struct irx_export_table _exp_cdvdstm;

// internal functions prototypes
static int cdvdman_writeSCmd(u8 cmd, const void *in, u16 in_size, void *out, u16 out_size);
static unsigned int event_alarm_cb(void *args);

struct cdvdman_cb_data
{
    sceCdCBFunc user_cb;
    int reason;
};

cdvdman_status_t cdvdman_stat;
static struct cdvdman_cb_data cb_data;

static int cdvdman_scmdsema;
static int cdvdman_cbsema;

volatile unsigned char cdvdman_cdinited = 0;

//-------------------------------------------------------------------------
void cdvdman_init(void)
{
    //M_DEBUG("%s\n", __FUNCTION__);

    if (!cdvdman_cdinited) {
        M_DEBUG("%s - initializing\n", __FUNCTION__);
        cdvdman_stat.err = SCECdErNO;
        cdvdman_cdinited = 1;
    }
}

//-------------------------------------------------------------------------
int sceCdInit(int init_mode)
{
    M_DEBUG("%s(%d)\n", __FUNCTION__, init_mode);

    cdvdman_init();

    // End CDVDFSV's wait for the power-off interrupt (lab/CDVDFSV.md)
    SetEventFlag(cdvdman_stat.intr_ef, CDVDEF_FSV_S596);

    return 1;
}

//-------------------------------------------------------------------------
int sceCdMmode(int media)
{
    M_DEBUG("%s(%d)\n", __FUNCTION__, media);
    return 1;
}

//-------------------------------------------------------------------------
u32 sceCdPosToInt(sceCdlLOCCD *p)
{
    u32 result;

    result = ((u32)p->minute >> 4) * 10 + ((u32)p->minute & 0xF);
    result *= 60;
    result += ((u32)p->second >> 4) * 10 + ((u32)p->second & 0xF);
    result *= 75;
    result += ((u32)p->sector >> 4) * 10 + ((u32)p->sector & 0xF);
    result -= 150;

    M_DEBUG("%s({0x%X, 0x%X, 0x%X, 0x%X}) = %d\n", __FUNCTION__, p->minute, p->second, p->sector, p->track, result);

    return result;
}

//-------------------------------------------------------------------------
sceCdlLOCCD *sceCdIntToPos(u32 i, sceCdlLOCCD *p)
{
    u32 sc, se, mi;

    M_DEBUG("%s(%d)\n", __FUNCTION__, i);

    i += 150;
    se = i / 75;
    sc = i - se * 75;
    mi = se / 60;
    se = se - mi * 60;
    p->sector = (sc - (sc / 10) * 10) + (sc / 10) * 16;
    p->second = (se / 10) * 16 + se - (se / 10) * 10;
    p->minute = (mi / 10) * 16 + mi - (mi / 10) * 10;

    return p;
}

//-------------------------------------------------------------------------
sceCdCBFunc sceCdCallback(sceCdCBFunc func)
{
    int oldstate;
    sceCdCBFunc old_func;

    M_DEBUG("%s(0x%X)\n", __FUNCTION__, func);

    if (sync_flag_locked) {
        M_DEBUG("%s(0x%X) cdvd busy, failed to set callback\n", __FUNCTION__, func);
        return NULL;
    }

    CpuSuspendIntr(&oldstate);

    old_func = cb_data.user_cb;
    cb_data.user_cb = func;

    CpuResumeIntr(oldstate);

    return old_func;
}

//-------------------------------------------------------------------------
static int cdvdman_writeSCmd(u8 cmd, const void *in, u16 in_size, void *out, u16 out_size)
{
    int i;
    u8 *p;

    WaitSema(cdvdman_scmdsema);

    if (CDVDreg_SDATAIN & 0x80) {
        SignalSema(cdvdman_scmdsema);
        return 0;
    }

    if (!(CDVDreg_SDATAIN & 0x40)) {
        do {
            (void)CDVDreg_SDATAOUT;
        } while (!(CDVDreg_SDATAIN & 0x40));
    }

    if (in_size > 0) {
        for (i = 0; i < in_size; i++) {
            p = (void *)((const u8 *)in + i);
            CDVDreg_SDATAIN = *p;
        }
    }

    CDVDreg_SCOMMAND = cmd;
    (void)CDVDreg_SCOMMAND;

    while (CDVDreg_SDATAIN & 0x80) {
        ;
    }

    i = 0;
    if (!(CDVDreg_SDATAIN & 0x40)) {
        do {
            if (i >= out_size) {
                break;
            }
            p = (void *)((u8 *)out + i);
            *p = CDVDreg_SDATAOUT;
            i++;
        } while (!(CDVDreg_SDATAIN & 0x40));
    }

    if (!(CDVDreg_SDATAIN & 0x40)) {
        do {
            (void)CDVDreg_SDATAOUT;
        } while (!(CDVDreg_SDATAIN & 0x40));
    }

    SignalSema(cdvdman_scmdsema);

    return 1;
}

//--------------------------------------------------------------
int cdvdman_sendSCmd(u8 cmd, const void *in, u16 in_size, void *out, u16 out_size)
{
    int r, retryCount = 0;

retry:

    r = cdvdman_writeSCmd(cmd & 0xff, in, in_size, out, out_size);
    if (r == 0) {
        DelayThread(2000);
        if (++retryCount <= 2500)
            goto retry;
    }

    DelayThread(2000);

    return 1;
}

//--------------------------------------------------------------
// The callback's hardware timer, held only while a callback is pending
static int cb_timer = -1;
static int cb_timer_irq;

static volatile int cb_timer_armed;
#define CB_TIMER_CHECK 36864 // 1ms of the 36.864MHz system clock

// Acknowledge the timer's interrupt request in the interrupt controller
static void cb_timer_ack(void)
{
    *(volatile u32 *)0xBF801070 = ~(1 << cb_timer_irq); // I_STAT: writing 0 clears
}

static int cb_timer_intr(void *args)
{
    // One callback: stop the timer
    SetTimerMode(cb_timer, 0);
    cb_timer_ack();
    // An interrupt more (the timer passed its compare value again before it
    // was stopped, or a request left from before) must not call it again
    if (!cb_timer_armed)
        return 1;
    cb_timer_armed = 0;
    event_alarm_cb(args);
    return 1;
}

// The timer's interrupt request can get lost on a real PS2. The timer's status
// then keeps saying that the compare value was reached, and it makes no new
// request until that status is read, so the callback would never come. Read it
// for as long as the callback has not come; the timer, which repeats, then
// makes a new request 100us later. The callback itself is not called from here
static unsigned int cb_timer_check(void *args)
{
    if (cb_timer_armed)
        GetTimerStatus(cb_timer);
    return CB_TIMER_CHECK;
}

// A game's module can ask for a timer at any time, also while a callback is
// pending, and not every module copes without one: NU_SOUND of Ace Combat
// (IOP delay on a 32-bit timer with prescale 256) then waits forever. The
// thread manager and that request leave no other timer, so a 32-bit timer is
// not the first choice. Timers 0 and 1 are not either: padman 4.3 programs
// them without allocating them, so they only look free, and allocating one
// already clears its mode. That leaves timer 2, the only 16-bit timer with a
// prescaler, which is how to ask for it; 16 bits are enough here. A game that
// keeps timer 2 for itself (Shadow Hearts Covenant) leaves a 32-bit one
static int cb_timer_alloc(void)
{
    int timer = AllocHardTimer(TC_SYSCLOCK, 16, 8);

    if (timer < 0)
        timer = AllocHardTimer(TC_SYSCLOCK, 32, 1);

    return timer;
}

//--------------------------------------------------------------
/*
 * The real CDVDMAN calls the callbacks from its CDVD interrupt handler.
 * Here a hardware timer's interrupt calls them, about 100us later, from
 * interrupt context as well.
 *
 * Not from an alarm: a callback that sets or cancels an alarm of its own
 * from inside the kernel's alarm handling can make the kernel lose track
 * of its alarm list, and an alarm then fires over and over (Cy Girls hangs
 * the IOP that way). The timer is allocated for each callback only, so a
 * game's modules find it free; without a free timer, and with the
 * ALARM_CB compatibility flag, the alarm is used.
 *
 * One callback at a time, as the drive does one command at a time: besides
 * the read thread (reads, and seek, pause, stop and standby, which the drive
 * does as well), a game's thread calls this for break and GetToc. The
 * callback's data and timer are shared.
 */
void cdvdman_cb_event(int reason)
{
    iop_sys_clock_t callback_delay = {0,0};
    iop_sys_clock_t check_delay = {CB_TIMER_CHECK,0};

    WaitSema(cdvdman_cbsema);

    M_DEBUG("    %s(%d) cb=0x%x\n", __FUNCTION__, reason, cb_data.user_cb);

    cb_data.reason = reason;

    ClearEventFlag(cdvdman_stat.intr_ef, ~CDVDEF_CB_DONE);

    if ((cdvdman_settings.flags & CDVDMAN_COMPAT_ALARM_CB) == 0)
        cb_timer = cb_timer_alloc();
    if (cb_timer >= 0) {
        cb_timer_irq = GetHardTimerIntrCode(cb_timer);
        SetTimerMode(cb_timer, 0);
        SetTimerCounter(cb_timer, 0);
        SetTimerCompare(cb_timer, 3687); // about 100us of the 36.864MHz system clock
        // No request left from the timer's previous use
        cb_timer_ack();
        RegisterIntrHandler(cb_timer_irq, 1, &cb_timer_intr, &cb_data);
        cb_timer_armed = 1;
        EnableIntr(cb_timer_irq);
        // Interrupt at the compare value (repeat, as timrman does it); the handler stops it
        SetTimerMode(cb_timer, (1 << 6) | (1 << 4) | (1 << 3));
        SetAlarm(&check_delay, &cb_timer_check, NULL);
    } else {
        SetAlarm(&callback_delay, &event_alarm_cb, &cb_data);
    }

    WaitEventFlag(cdvdman_stat.intr_ef, CDVDEF_CB_DONE, WEF_AND, NULL);

    if (cb_timer >= 0) {
        int oldstate;

        CancelAlarm(&cb_timer_check, NULL);
        DisableIntr(cb_timer_irq, &oldstate);
        ReleaseIntrHandler(cb_timer_irq);
        FreeHardTimer(cb_timer);
        cb_timer = -1;
    }

    M_DEBUG("    %s(%d) done\n", __FUNCTION__, reason);

    SignalSema(cdvdman_cbsema);
}

//--------------------------------------------------------------
int cdvdman_has_callback(void)
{
    return cb_data.user_cb != NULL;
}

//--------------------------------------------------------------
// Fire callback from interrupt context
static unsigned int event_alarm_cb(void *args)
{
    struct cdvdman_cb_data *cb_data = args;

    M_DEBUG("      %s reason=%d cb=0x%x\n", __FUNCTION__, cb_data->reason, cb_data->user_cb);

    // Allow new read to start
    if (cb_data->reason == SCECdFuncRead) {
        sync_flag_locked = 0;
        iSetEventFlag(cdvdman_stat.intr_ef, CDVDEF_MAN_UNLOCKED);
    }

    // Callback user
    // - is likely to start another read
    if (cb_data->user_cb != NULL) {
        cb_data->user_cb(cb_data->reason);
    }

    // Wakeup threads
    iSetEventFlag(cdvdman_stat.intr_ef, CDVDEF_CB_DONE|CDVDEF_STM_DONE);

    M_DEBUG("      %s done\n", __FUNCTION__);

    return 0;
}

//-------------------------------------------------------------------------
static int intrh_cdrom(void *common)
{
    if (CDVDreg_PWOFF & CDL_DATA_RDY)
        CDVDreg_PWOFF = CDL_DATA_RDY;

    if (CDVDreg_PWOFF & CDL_DATA_END) {
        CDVDreg_PWOFF = CDL_DATA_END; // Acknowledge it; the power-off command comes later
        iSetEventFlag(cdvdman_stat.intr_ef, CDVDEF_STM_DONE|CDVDEF_FSV_S596); // Notify FILEIO and CDVDFSV of the power-off event.
        cdvdman_power_off_intr();
    } else
        CDVDreg_PWOFF = CDL_DATA_COMPLETE; // Acknowledge interrupt

    return 1;
}

//-------------------------------------------------------------------------
int _start(int argc, char **argv)
{
    iop_sema_t smp;
    iop_event_t event;

    // Register exports
    RegisterLibraryEntries(&_exp_cdvdman);
    RegisterLibraryEntries(&_exp_cdvdstm);

    // Create SCMD semaphores
    smp.initial = 1;
    smp.max = 1;
    smp.attr = 0;
    smp.option = 0;
    cdvdman_scmdsema = CreateSema(&smp);
    // The callbacks' semaphore
    cdvdman_cbsema = CreateSema(&smp);

    // Create interrupt event flag
    event.attr = EA_MULTI;
    event.option = 0;
    event.bits = CDVDEF_MAN_UNLOCKED;
    cdvdman_stat.intr_ef = CreateEventFlag(&event);

    // start cdvdman threads
    cdvdman_read_init();
    stm_module_init();

    // register cdrom device driver
    cdvdman_initdev();

    // Install interrupt handler
    RegisterIntrHandler(IOP_IRQ_CDVD, 1, &intrh_cdrom, NULL);
    EnableIntr(IOP_IRQ_CDVD);

    // Acknowledge hardware events (e.g. poweroff)
    if (CDVDreg_PWOFF & CDL_DATA_END)
        CDVDreg_PWOFF = CDL_DATA_END;
    if (CDVDreg_PWOFF & CDL_DATA_RDY)
        CDVDreg_PWOFF = CDL_DATA_RDY;

    // init disk type stuff
    cdvdman_stat.err = SCECdErNO;
    cdvdman_stat.disc_type_reg = (int)cdvdman_settings.media;
    M_DEBUG("DiskType=0x%x\n", cdvdman_settings.media);

    return MODULE_RESIDENT_END;
}

//-------------------------------------------------------------------------
int _shutdown(void)
{
    return 0;
}

// in the export table (src/exports.ilb): functions that are not emulated
int _dummy(void)
{
    return 1;
}
