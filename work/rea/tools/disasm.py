# Disassemble exported functions (or addresses) of a shipped PE with capstone. Read-only.
# usage: python -I dis.py <dll> <export-substring-or-0xaddr> [maxinsns]
import sys, os, bisect
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import pe, capstone
path = sys.argv[1]; what = sys.argv[2]; n = int(sys.argv[3]) if len(sys.argv) > 3 else 80
d, base, dd, off, cstr, secs = pe.load(path)
ex = pe.exports(path)
names = {}
for a, nm in ex: names.setdefault(a, nm)
if what.startswith('0x'): targets = [(int(what, 16), what)]
else: targets = [(a, nm) for a, nm in ex if what in nm]
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64)
for a, nm in targets[:6]:
    print('=====', hex(a), nm)
    o = off(a - base)
    code = d[o:o + n * 15]
    k = 0
    for ins in md.disasm(code, a):
        tgt = ''
        if ins.mnemonic in ('call', 'jmp') and ins.op_str.startswith('0x'):
            t = int(ins.op_str, 16)
            tgt = '  ; ' + names.get(t, '')
        print('  %x: %-8s %s%s' % (ins.address, ins.mnemonic, ins.op_str, tgt))
        k += 1
        if k >= n or ins.mnemonic in ('ret', 'int3') and k > 3: break
