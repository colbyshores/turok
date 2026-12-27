#!/usr/bin/env python3
"""test_func_order.py -- the order of the functions in the 3DS program (tools/func_order.txt, tools/func_order.py).

The list is well formed; the way it is made is right on a made-up trace; and the program of a finished 3DS build
($TUROK_SHBIN_DIR, default build_3ds) starts with its start code, then the list in one piece, with no more than one
name in twenty missing. When too many are gone, make the list again (tools/func_order.py says how)."""
import collections
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, ROOT + '/tools')
import func_order as F

bad = 0


def check(ok, what):
    global bad
    print(('PASS  ' if ok else 'FAIL  ') + what)
    bad += not ok


groups = F.read_list(F.LIST)
names = [n for g in groups for n in g]
check(len(groups) == 2 and len(names) > 200 and len(set(names)) == len(names) and all(re.fullmatch(r'[\w.]+(\.a:[\w.+-]+)?', n) for n in names),
      'the list: %d functions of the main thread, %d of the audio thread, each once' % (len(groups[0]), len(groups[-1])))
check(not [n for n in names if F.is_hook(n)], 'none of the tracer\'s own functions is in it')

# a and b follow each other often, c and d now and then
got = F.chains(list('abcd'), collections.Counter({('a', 'b'): 99, ('c', 'd'): 20, ('b', 'c'): 1}), dict.fromkeys('abcd', 100))
check(len(got) == 1 and ''.join(got[0]) in ('abcd', 'dcba'), 'what follows each other lies side by side: %s' % got)
got = F.chains(list('abcd'), collections.Counter({('a', 'b'): 5, ('c', 'd'): 20}), dict.fromkeys('abcd', 100))
check([''.join(c) for c in got] == ['cd', 'ab'], 'the busier chain comes first: %s' % got)

build = os.environ.get('TUROK_SHBIN_DIR') or ROOT + '/build_3ds'
if not os.path.exists(build + '/turok.map'):
    check(False, 'no turok.map in %s: a 3DS build is needed' % build)
else:
    secs = F.sections(build + '/turok.map')
    where = {}
    for x, size, n in secs:
        where.setdefault(n, (x, size))
    there = [where[n][0] for n in names if n in where]
    check(len(there) * 20 >= len(names) * 19, '%d of %d listed functions are in the program' % (len(there), len(names)))
    check(there == sorted(there), 'they lie in the list\'s order')
    if there:
        inside = [n for x, _, n in secs if there[0] <= x <= there[-1] and n not in set(names)]
        check(not inside, 'nothing else lies between them%s' % (': ' + ' '.join(inside[:5]) if inside else ''))
        check(there[0] - 0x100000 < 0x400, 'only the start code lies before them')
print('test_func_order: ' + ('FAIL' if bad else 'PASS'))
sys.exit(bad != 0)
