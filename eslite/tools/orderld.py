#!/usr/bin/env python3
# An order file (names of functions, tools/gameorder.sh) as a section order for the linker, with the exact section and object file of
# every function, from the map and the symbols of an earlier link of the same objects.
#   orderld.py make ORDER SYMS MAP > order.ld        SYMS: chip symbols by sim/cache/syms.sh
#   orderld.py check ORDER SYMS BASE                 are they really one behind the other?
import bisect, re, sys
order = [l.strip() for l in open(sys.argv[2]) if l.strip()]
syms = [(int(a, 16), int(s, 16), n) for a, s, n in (l.split() for l in open(sys.argv[3]))]
where = {}
for a, s, n in syms: where.setdefault(n, (a, s))
if sys.argv[1] == 'check':
    at = int(sys.argv[4], 16); breaks = 0; lost = 0
    for n in order:
        if n not in where: lost += 1; continue
        a, s = where[n]
        if abs(a - at) > 2: breaks += 1; at = a
        at = a + (s + 1 & ~1)
    print('%d functions in the order, %d not there, %d not at their place' % (len(order), lost, breaks)); sys.exit()
places = []
for m in re.finditer(r'^ (\.text\S*)\s+0x([0-9a-f]+)\s+0x([0-9a-f]+)\s+(\S.*)$', open(sys.argv[4]).read(), re.M):
    if int(m[3], 16) and int(m[2], 16): places.append((int(m[2], 16), int(m[3], 16), m[1], m[4]))
places.sort(); starts = [p[0] for p in places]; done = set(); print('.text : {')
for n in order:
    if n not in where: continue
    i = bisect.bisect_right(starts, where[n][0]) - 1
    if i < 0 or where[n][0] >= places[i][0] + places[i][1]: sys.stderr.write('no section: %s\n' % n); continue
    _, _, section, obj = places[i]
    if (section, obj) in done: continue
    done.add((section, obj)); m = re.match(r'(.*/)?([^/(]+)(\(([^)]+)\))?$', obj)
    print(' *%s(%s)' % ('%s:%s' % (m[2], m[4]) if m[4] else '/' + m[2], section))
print(' *(.text.hot .text.hot.*)\n}')
