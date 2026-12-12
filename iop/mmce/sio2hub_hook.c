// mmceman's sio2man hook (sio2man_hook.h) on maxsdk's sio2hub: sio2hub owns
// the SIO2 lock for all drivers beside sio2man (MX4SIO, MMCE), with priority
// inheritance, so mmceman's own hooks on sio2man are not built.
#include <sio2hub.h>
#include "sio2man_hook.h"

int sio2man_hook_init()
{
    return 0;
}

void sio2man_hook_deinit()
{
}

void sio2man_hook_sio2_lock()
{
    sio2hub_lock();
}

void sio2man_hook_sio2_unlock()
{
    sio2hub_unlock();
}
