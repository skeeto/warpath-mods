import pefile, capstone, sys, struct, re

import os
EXE = os.environ.get("WARPATH_EXE", "Warpath21stCentury.exe")
pe = pefile.PE(EXE, fast_load=False)
base = pe.OPTIONAL_HEADER.ImageBase
print(f"ImageBase = 0x{base:08X}")
print(f"EntryPoint = 0x{base + pe.OPTIONAL_HEADER.AddressOfEntryPoint:08X}")

# ---- sections ----
secs = []
print("\n== SECTIONS ==")
for s in pe.sections:
    name = s.Name.rstrip(b"\x00").decode("latin1")
    va = base + s.VirtualAddress
    vsz = s.Misc_VirtualSize
    raw = s.PointerToRawData
    rsz = s.SizeOfRawData
    secs.append((name, va, vsz, raw, rsz))
    print(f"  {name:8} VA 0x{va:08X}  vsize 0x{vsz:06X}  raw 0x{raw:06X}  rsize 0x{rsz:06X}")

data = pe.__data__  # full file bytes

def va_to_off(va):
    for name, sva, vsz, raw, rsz in secs:
        if sva <= va < sva + max(vsz, rsz):
            return raw + (va - sva)
    return None

def off_to_va(off):
    for name, sva, vsz, raw, rsz in secs:
        if raw <= off < raw + rsz:
            return sva + (off - raw)
    return None

# ---- imports ----
print("\n== IMPORTS (IAT thunk VA -> name) ==")
iat = {}
if hasattr(pe, "DIRECTORY_ENTRY_IMPORT"):
    for entry in pe.DIRECTORY_ENTRY_IMPORT:
        dll = entry.dll.decode("latin1")
        for imp in entry.imports:
            nm = imp.name.decode("latin1") if imp.name else f"ord_{imp.ordinal}"
            iat[imp.address] = (dll, nm)  # imp.address is the VA of the IAT slot
    # print a focused subset
    interesting = ("CreateWindow","Button","SendMessage","SendDlgItem","GetDlgItem",
                   "SetDlgItem","LoadBitmap","SetWindowText","ShowWindow","SetWindowPos",
                   "MoveWindow","DialogBox","CreateDialog")
    for addr,(dll,nm) in sorted(iat.items()):
        if any(k.lower() in nm.lower() for k in interesting):
            print(f"  0x{addr:08X}  {dll}!{nm}")
print(f"  ... total imports: {len(iat)}")

# ---- anchor strings ----
anchors = [b"pbAutoShop", b"pbBuyAll", b"pbInvest", b"pbColonize",
           b"Auto-Shop", b"AutoShop", b"Auto-Invest", b"autominer",
           b"Invest", b"Industr", b"Mining", b"BuyAll", b"Colonize"]
print("\n== ANCHOR STRING LOCATIONS (VA) ==")
strvas = {}
for a in anchors:
    hits = []
    start = 0
    while True:
        i = data.find(a, start)
        if i < 0: break
        va = off_to_va(i)
        # capture the full C string around it
        end = data.find(b"\x00", i)
        full = data[i:end].decode("latin1", "replace") if end>0 else a.decode()
        hits.append((va, i, full))
        start = i + 1
    for va, off, full in hits:
        if va is not None:
            strvas.setdefault(a, []).append(va)
            print(f"  {a.decode():12} VA 0x{va:08X} off 0x{off:06X}  \"{full[:40]}\"")

# ---- find code references (push imm32 / mov imm32) to those string VAs ----
print("\n== XREFS to anchor string VAs (4-byte LE matches in image) ==")
# build set of target VAs
targets = {}
for a, vlist in strvas.items():
    for v in vlist:
        targets[v] = a.decode()

# scan entire file for 4-byte LE equal to a target VA
for off in range(0, len(data)-4):
    val = data[off] | (data[off+1]<<8) | (data[off+2]<<16) | (data[off+3]<<24)
    if val in targets:
        ref_va = off_to_va(off)
        loc = f"VA 0x{ref_va:08X}" if ref_va is not None else f"off 0x{off:06X}"
        # which section
        secname = "?"
        for name, sva, vsz, raw, rsz in secs:
            if raw <= off < raw + rsz:
                secname = name
        print(f"  ref@{loc} [{secname}] -> 0x{val:08X} ({targets[val]})")
