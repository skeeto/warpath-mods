import pefile, capstone, sys

import os
EXE = os.environ.get("WARPATH_EXE", "Warpath21stCentury.exe")
pe = pefile.PE(EXE, fast_load=False)
base = pe.OPTIONAL_HEADER.ImageBase
data = pe.__data__
secs = []
for s in pe.sections:
    secs.append((s.Name.rstrip(b"\x00").decode("latin1"),
                 base + s.VirtualAddress, s.Misc_VirtualSize, s.PointerToRawData, s.SizeOfRawData))
def off_to_va(off):
    for n,sva,vsz,raw,rsz in secs:
        if raw <= off < raw+rsz: return sva+(off-raw)
    return None
def va_to_off(va):
    for n,sva,vsz,raw,rsz in secs:
        if sva <= va < sva+max(vsz,rsz): return raw+(va-sva)
    return None

targets = [int(x,16) for x in sys.argv[1:]]
text = [s for s in secs if s[0]==".text"][0]
_,tva,tvsz,traw,trsz = text
seg = data[traw:traw+trsz]

print("== direct CALL/JMP (E8/E9 rel32) references ==")
for i in range(len(seg)-5):
    op = seg[i]
    if op in (0xE8, 0xE9):
        rel = int.from_bytes(seg[i+1:i+5], 'little', signed=True)
        src = tva + i
        dst = (src + 5 + rel) & 0xFFFFFFFF
        if dst in targets:
            kind = "call" if op==0xE8 else "jmp"
            print(f"  0x{src:08X}  {kind}  -> 0x{dst:08X}")

# Also dump a few instructions before each caller for context (constants pushed)
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
