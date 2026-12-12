/*
 * The SIO2 lock on maxsdk's sio2hub: sio2hub owns the SIO2 for every driver
 * beside sio2man (MX4SIO, MMCE), with priority inheritance, so this driver
 * has no hooks on sio2man of its own. SIO2 port 3 (PORT_NR, memory card
 * slot 2) is claimed hidden: the transfers of sio2man's users to it do
 * nothing, so mcman sees no card where the SD card is.
 */
#include <sio2hub.h>

#include "mx4sio.h"
#include "sio2man_hook.h"

int sio2man_hook_init()
{
    return sio2hub_claim(PORT_NR, SIO2HUB_HIDE);
}

void sio2man_hook_deinit()
{
    sio2hub_unclaim(PORT_NR);
}

void sio2man_hook_sio2_lock()
{
    sio2hub_lock();
}

void sio2man_hook_sio2_unlock()
{
    sio2hub_unlock();
}
