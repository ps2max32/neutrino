# mx4sio_bd_mini.irx, the MX4SIO (SD card in memory card port 2) block device
# driver for BDM, built with LLVM from ps2sdk's iop/sio/mx4sio_bd (ps2sdk
# 508965376). The SIO2 lock is maxsdk's sio2hub (src/sio2man_hook.c), which
# hooks every sio2man: the ROM's SIO2MAN and the game's. The git history of
# this directory has ps2sdk's sources first, then each change.
IOP_OBJS = spi_sdcard_crc7.o spi_sdcard_driver.o crc16.o sio2man_hook.o mx4sio.o
IOP_CFLAGS += -DMINI_DRIVER
IOP_BIN = mx4sio_bd_mini.irx

include ../Rules.make
