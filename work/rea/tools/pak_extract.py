import struct, sys, zlib, re
pak, outdir = sys.argv[1], sys.argv[2]
pats = sys.argv[3:]
f = open(pak, 'rb')
f.seek(-44, 2)
magic, ver, ioff, isz = struct.unpack('<IIqq', f.read(24))
print('magic %x ver %d index %d size %d' % (magic, ver, ioff, isz))
f.seek(ioff); idx = f.read(isz); p = 0
def rd(fmt):
    global p
    v = struct.unpack_from(fmt, idx, p); p += struct.calcsize(fmt); return v
def fstr():
    global p
    (n,) = rd('<i')
    if n < 0:
        s = idx[p:p-2*n].decode('utf-16-le').rstrip('\0'); p += -2*n
    else:
        s = idx[p:p+n].decode('latin-1').rstrip('\0'); p += n
    return s
mount = fstr(); (num,) = rd('<i')
print('mount', mount, 'entries', num)
for i in range(num):
    name = fstr()
    off, size, usize, comp = rd('<qqqi'); p += 20
    blocks = []
    if ver >= 3:
        if comp:
            (nb,) = rd('<i'); blocks = [rd('<qq') for _ in range(nb)]
        (enc, bsz) = rd('<BI')
    if any(re.search(pt, name) for pt in pats):
        hdr = 8+8+8+4+20 + ((4+16*len(blocks)) if comp else 0) + 5
        if comp:
            data = b''
            for (s, e) in blocks:
                f.seek(s if ver < 5 else s); data += zlib.decompress(f.read(e - s))
        else:
            f.seek(off + hdr); data = f.read(size)
        fn = outdir + '/' + name.replace('/', '__')
        open(fn, 'wb').write(data)
        print('got', name, size, usize, comp)
