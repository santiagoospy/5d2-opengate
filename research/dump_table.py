#!/usr/bin/env python3
"""Vuelca tablas ENGIO de ROM1 (5D2) y busca quien las referencia."""
import struct, sys
rom = open(sys.argv[1], 'rb').read()[:0x800000]
BASE = 0xFF800000
W = struct.unpack('<%dI' % (len(rom)//4), rom)
def table(addr):
    i = (addr - BASE)//4; out = []
    while W[i] != 0xFFFFFFFF:
        out.append((W[i], W[i+1])); i += 2
    return out
def xrefs(val):
    return [BASE+i*4 for i, w in enumerate(W) if w == val]
for a in sys.argv[2:]:
    a = int(a, 16)
    print("== table %08X  refs: %s" % (a, ", ".join("%08X" % x for x in xrefs(a))))
    for r, v in table(a):
        print("   %08X = %08X   (%5d,%5d)" % (r, v, v >> 16, v & 0xFFFF))
