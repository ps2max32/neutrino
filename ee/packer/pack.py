#!/usr/bin/env python3
"""Pack an EE ELF: its PT_LOAD segments as one LZMA stream behind a stub that
unpacks them and starts the program (ps2-packer's job, at its address).

  pack.py <stub.elf> <in.elf> <out.elf>

The stub (stub.c, start.S, stub.ld) runs at 0x1d00000; the payload follows it:
magic, destination, size, entry, the LZMA properties, the stream. The gaps
between segments become zeros; .bss is the program's (crt0) to clear.
"""
import lzma
import struct
import sys

STUB_ADDR = 0x01d00000
LIMIT = 0x01d80000  # the stub's stack and work memory are above it
LC, LP, PB = 1, 2, 2  # best for the R5900's 4-byte instructions

def load_stub(path):
    """The stub's segment, up to its symbol _payload"""
    e = open(path, 'rb').read()
    phoff, shoff = struct.unpack_from('<II', e, 28)
    phentsize, phnum, shentsize, shnum = struct.unpack_from('<HHHH', e, 42)
    loads = [struct.unpack_from('<8I', e, phoff + i * phentsize) for i in range(phnum)]
    loads = [p for p in loads if p[0] == 1]
    if len(loads) != 1 or loads[0][2] != STUB_ADDR:
        sys.exit(f'{path}: not one segment at {STUB_ADDR:#x}')
    _, off, _, _, filesz, _, _, _ = loads[0]
    payload = None
    for i in range(shnum):
        sh = struct.unpack_from('<10I', e, shoff + i * shentsize)
        if sh[1] == 2:  # SHT_SYMTAB
            strtab = struct.unpack_from('<10I', e, shoff + sh[6] * shentsize)
            for j in range(sh[5] // 16):
                name, value = struct.unpack_from('<II', e, sh[4] + j * 16)
                end = e.index(b'\0', strtab[4] + name)
                if e[strtab[4] + name:end] == b'_payload':
                    payload = value
    if payload is None or payload < STUB_ADDR + filesz:
        sys.exit(f'{path}: no _payload after the stub')
    seg = e[off:off + filesz]
    return seg + bytes(payload - STUB_ADDR - len(seg))


stub_path, in_path, out_path = sys.argv[1:4]
stub = load_stub(stub_path)
elf = open(in_path, 'rb').read()

if elf[:4] != b'\x7fELF' or elf[4] != 1 or elf[5] != 1:
    sys.exit(f'{in_path}: not a 32-bit little-endian ELF')
entry, phoff = struct.unpack_from('<II', elf, 24)
flags, = struct.unpack_from('<I', elf, 36)
phentsize, phnum = struct.unpack_from('<HH', elf, 42)

segs = []
for i in range(phnum):
    p_type, off, vaddr, _, filesz, memsz, _, _ = struct.unpack_from('<8I', elf, phoff + i * phentsize)
    if p_type == 1 and memsz:
        segs.append((vaddr, elf[off:off + filesz], memsz))
if not segs:
    sys.exit(f'{in_path}: no PT_LOAD segment')

lo = min(v for v, _, _ in segs)
hi = max(v + len(d) for v, d, _ in segs)
if max(v + m for v, _, m in segs) > STUB_ADDR:
    sys.exit(f'{in_path}: the program overlaps the stub at {STUB_ADDR:#x}')
image = bytearray(hi - lo)
for v, d, _ in segs:
    image[v - lo:v - lo + len(d)] = d

stream = lzma.compress(bytes(image), format=lzma.FORMAT_RAW, filters=[
    {'id': lzma.FILTER_LZMA1, 'preset': 9 | lzma.PRESET_EXTREME, 'lc': LC, 'lp': LP, 'pb': PB}])
payload = struct.pack('<4sIIIBBBB', b'NPK1', lo, len(image), entry, LC, LP, PB, 0) + stream
segment = stub + payload
if STUB_ADDR + len(segment) > LIMIT:
    sys.exit(f'{in_path}: packed, it does not fit below {LIMIT:#x}')

# ELF header, one program header, the segment at 128
ehdr = struct.pack('<4sBBBB8sHHIIIIIHHHHHH', b'\x7fELF', 1, 1, 1, 0, bytes(8), 2, 8, 1, STUB_ADDR, 52, 0,
                   flags, 52, 32, 1, 40, 0, 0)
phdr = struct.pack('<8I', 1, 128, STUB_ADDR, STUB_ADDR, len(segment), len(segment), 7, 128)
out = ehdr + phdr
out += bytes(128 - len(out)) + segment
open(out_path, 'wb').write(out)
print(f'{out_path}: {len(image)} -> {len(out)} bytes')
