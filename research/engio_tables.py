#!/usr/bin/env python3
"""Encuentra tablas ENGIO (reg,val,...,0xFFFFFFFF) en ROM1 de la 5D2 y
marca valores con medidas interesantes."""
import struct, sys
rom = open(sys.argv[1], 'rb').read()[:0x800000]
BASE = 0xFF800000
W = struct.unpack('<%dI' % (len(rom)//4), rom)
INTEREST = {1872,1871,1880,1879,1053,1052,1054,1055,1056,1057,1248,1247,1250,1249,
            1080,1079,1088,1087,1920,1919,1904,1903,624,623,1244,1243,1252,1251}
def isreg(w): return 0xC0F00000 <= w <= 0xC0FFFFFF
tables = []
i = 0
while i < len(W)-2:
    if isreg(W[i]):
        j = i; pairs = []
        while j+1 < len(W) and isreg(W[j]):
            pairs.append((W[j], W[j+1])); j += 2
        if j < len(W) and W[j] == 0xFFFFFFFF and len(pairs) >= 3:
            tables.append((BASE+i*4, pairs)); i = j+1; continue
    i += 1
def mark(v):
    hi, lo = v >> 16, v & 0xFFFF
    return (hi in INTEREST) or (lo in INTEREST) or (v in INTEREST)
for addr, pairs in tables:
    hits = [(r, v) for r, v in pairs if mark(v)]
    if hits:
        print("table %08X  (%d regs)" % (addr, len(pairs)))
        for r, v in hits:
            print("   %08X = %08X   (hi=%d lo=%d)" % (r, v, v >> 16, v & 0xFFFF))
print("total tables:", len(tables), file=sys.stderr)
