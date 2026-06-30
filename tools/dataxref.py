import pefile, capstone, sys

import os
EXE = os.environ.get("WARPATH_EXE", "Warpath21stCentury.exe")
pe = pefile.PE(EXE, fast_load=False)
base = pe.OPTIONAL_HEADER.ImageBase
data = pe.__data__
secs=[]
for s in pe.sections:
    secs.append((s.Name.rstrip(b"\x00").decode("latin1"),
                 base+s.VirtualAddress, s.Misc_VirtualSize, s.PointerToRawData, s.SizeOfRawData))
def off_to_va(off):
    for n,sva,vsz,raw,rsz in secs:
        if raw<=off<raw+rsz: return sva+(off-raw)
    return None

target = int(sys.argv[1],16)
tb = target.to_bytes(4,'little')
print(f"== refs to 0x{target:08X} ==")
start=0
while True:
    i = data.find(tb, start)
    if i<0: break
    va = off_to_va(i)
    sec = "?"
    for n,sva,vsz,raw,rsz in secs:
        if raw<=i<raw+rsz: sec=n
    if va is not None:
        print(f"  ref @ 0x{va:08X} [{sec}]")
    start = i+1
