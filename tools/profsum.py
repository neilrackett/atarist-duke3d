import re, sys
excl = {}; incl = {}; calls = {}
for line in open(sys.argv[1]):
    m = re.match(r'^0x([0-9a-f]+): (.*), (\S+)$', line.strip())
    if not m: continue
    name = m.group(3); body = m.group(2)
    for ent in body.split(', '):
        f = ent.split()
        if len(f) < 4 or f[1] != '=': continue
        calls[name] = calls.get(name, 0) + int(f[2])
        if len(f) >= 5:
            incl[name] = incl.get(name, 0) + int(f[4].split('/')[2])
        if len(f) >= 6:
            excl[name] = excl.get(name, 0) + int(f[5].split('/')[2])
        incl.setdefault(name, 0); excl.setdefault(name, 0)
frames = int(sys.argv[2]); hz = 32084988
tot = sum(excl.values())
print("total exclusive cycles %d = %.1f ms/frame over %d frames" % (tot, tot/hz*1000/frames, frames))
print("%-28s %9s %9s %7s %10s" % ("function", "excl ms/f", "incl ms/f", "excl %", "calls/f"))
for n, c in sorted(excl.items(), key=lambda x: -x[1])[:int(sys.argv[3]) if len(sys.argv) > 3 else 40]:
    print("%-28s %9.2f %9.2f %6.1f%% %10.1f" % (n, c/hz*1000/frames, incl[n]/hz*1000/frames, 100.0*c/tot, calls[n]/frames))
