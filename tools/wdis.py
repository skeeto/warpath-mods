import pefile, capstone, sys, struct

import os
EXE = os.environ.get("WARPATH_EXE", "Warpath21stCentury.exe")
pe = pefile.PE(EXE, fast_load=False)
base = pe.OPTIONAL_HEADER.ImageBase
data = pe.__data__
secs = []
for s in pe.sections:
    name = s.Name.rstrip(b"\x00").decode("latin1")
    secs.append((name, base + s.VirtualAddress, s.Misc_VirtualSize, s.PointerToRawData, s.SizeOfRawData))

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

# IAT names
iat = {}
for entry in pe.DIRECTORY_ENTRY_IMPORT:
    dll = entry.dll.decode("latin1")
    for imp in entry.imports:
        nm = imp.name.decode("latin1") if imp.name else f"{dll}#{imp.ordinal}"
        iat[imp.address] = f"{dll.split('.')[0]}!{nm}"

def read_cstr(va, maxlen=60):
    off = va_to_off(va)
    if off is None: return None
    end = data.find(b"\x00", off, off+maxlen+1)
    if end < 0: end = off+maxlen
    s = data[off:end]
    try:
        t = s.decode("latin1")
        if all(32 <= ord(c) < 127 or c=='\t' for c in t) and len(t)>=2:
            return t
    except: pass
    return None

md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_32)
md.detail = True

def annotate(insn):
    notes = []
    # call/jmp targets
    for op in insn.operands:
        if op.type == capstone.x86.X86_OP_IMM:
            t = op.imm
            if insn.mnemonic in ("call","jmp") or insn.mnemonic.startswith("j"):
                notes.append(f"-> 0x{t:08X}")
            s = read_cstr(t)
            if s is not None:
                notes.append(f'"{s}"')
        if op.type == capstone.x86.X86_OP_MEM:
            if op.mem.base == 0 and op.mem.index == 0 and op.mem.disp != 0:
                d = op.mem.disp & 0xFFFFFFFF
                if d in iat:
                    notes.append(f"[{iat[d]}]")
                else:
                    s = read_cstr(d)
                    if s is not None: notes.append(f'mem "{s}"')
    return "  ; " + " ".join(notes) if notes else ""

def dump(start, end):
    off = va_to_off(start)
    code = data[off: off + (end-start)]
    for insn in md.disasm(code, start):
        print(f"  0x{insn.address:08X}: {insn.mnemonic:6} {insn.op_str}{annotate(insn)}")

if __name__ == "__main__":
    a = int(sys.argv[1], 16)
    b = int(sys.argv[2], 16) if len(sys.argv) > 2 else a + 0x120
    print(f"== disasm 0x{a:08X} .. 0x{b:08X} ==")
    dump(a, b)
