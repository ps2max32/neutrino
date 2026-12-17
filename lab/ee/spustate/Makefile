EE_BIN  = spustate.elf
EE_OBJS = main.o spustate_irx.o
EE_LIBS = -lpatches

all: $(EE_BIN)

spustate_irx.c: ../../iop/spustate/spustate.irx
	bin2c $< $@ spustate_irx

../../iop/spustate/spustate.irx:
	$(MAKE) -C ../../iop/spustate

clean:
	rm -f $(EE_OBJS) $(EE_BIN) spustate_irx.c

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal
