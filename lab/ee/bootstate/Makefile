# bootstate.elf for a disc of its own: SYSTEM.CNF names it
bootstate.elf: start.S
	mips64r5900el-ps2-elf-gcc -x assembler-with-cpp -nostdlib -mno-abicalls -Wl,-e,_start -Wl,-T$(PS2SDK)/ee/startup/linkfile -Wl,-zmax-page-size=128 -o $@ $<

iso: bootstate.elf
	mkdir -p iso && cp bootstate.elf iso/SLES_999.99
	printf 'BOOT2 = cdrom0:\\SLES_999.99;1\r\nVER = 1.00\r\nVMODE = PAL\r\n' > iso/SYSTEM.CNF
	mkisofs -quiet -o bootstate.iso iso

clean:
	rm -rf bootstate.elf bootstate.iso iso
