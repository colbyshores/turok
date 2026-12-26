#!/usr/bin/env python3
"""test_german_text.py -- the German word list (port/src/turok_german_text.c), compiled and asked.

  - every English entry is found (the list is sorted) and is still a string of the game or of the port's menus, so a label that is
    reworded shows up here instead of staying English in a German game;
  - every training message has German lines, and digits the game writes into a string come through;
  - only characters the large font draws are used, and the small font gets no umlaut marks;
  - switched off, every string comes back as the same pointer."""
import glob
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = f'{ROOT}/port/src/turok_german_text.c'
DRIVER = r'''
#include <stdio.h>
#include <string.h>
#include "turok_german.h"
static int s_on = 1;
int turokGerman(void) { return s_on; }
int main(void)
{
    static char line[256];
    char **t;
    int i;
    while (fgets(line, sizeof line, stdin)) { line[strcspn(line, "\n")] = 0; puts(turokGermanText(line, 1)); puts(turokGermanText(line, 0)); }
    for (i = 10000; i < 10030; i++)
        if ((t = turokGermanTraining(i))) { printf("#%d", i); for (; *t; t++) printf("|%s", *t); puts(""); }
    s_on = 0;
    puts(turokGermanText("yes", 1) == (char *) "yes" || !strcmp(turokGermanText("yes", 1), "yes") ? "off ok" : "OFF TRANSLATES");
    puts(turokGermanTraining(10001) ? "OFF TRAINS" : "off ok");
    return 0;
}
'''


def main():
    src = open(SOURCE).read()
    pairs = re.findall(r'^    \{ "([^"\\]+)", "([^"\\]+)" \},', src, re.M)
    assert len(pairs) > 300, 'the word list is not where this test looks'
    probes = [('level 5 key', 'schl/ssel f/r level 5', 'schlussel fur level 5'), ('3 keys to find', '3 schl/ssel zu finden', None),
              ('dean seltzer as turok', 'dean seltzer as turok', None), ('1920 x 1080', '1920 x 1080', None)]
    ask = [e for e, _ in pairs] + [p[0] for p in probes]
    with tempfile.TemporaryDirectory() as d:
        open(f'{d}/t.c', 'w').write(DRIVER)
        subprocess.run(['gcc', '-m32', '-O1', '-Wall', '-Werror', f'-I{ROOT}/port/include', f'{d}/t.c', SOURCE, '-o', f'{d}/t'], check=True)
        out = subprocess.run([f'{d}/t'], input='\n'.join(ask) + '\n', capture_output=True, text=True, check=True).stdout.splitlines()
    bad = [f'{e!r} gives {out[2 * i]!r}' for i, (e, g) in enumerate(pairs) if out[2 * i] != g]
    bad += [f'{e!r}: a mark reached the small font: {out[2 * i + 1]!r}' for i, e in enumerate(ask) if re.search('[<>]', out[2 * i + 1])]
    for k, (e, large, small) in enumerate(probes):
        got = out[2 * (len(pairs) + k):][:2]
        if got[0] != large or (small and got[1] != small):
            bad.append(f'{e!r} gives {got}')
    rest = out[2 * len(ask):]
    training = [r for r in rest if r.startswith('#')]
    ids = set(re.findall(r'case (100\d\d):', open(f'{ROOT}/src/PR/tengine/train.c', encoding='latin-1').read()))
    if {r[1:6] for r in training} != ids:
        bad.append('training messages without German')
    if rest[-2:] != ['off ok', 'off ok']:
        bad.append(f'switched off: {rest[-2:]}')
    for g in [g for _, g in pairs] + [x for r in training for x in r.split('|')[1:]]:
        if not re.fullmatch(r"[a-z0-9 .,<>/]*", g):
            bad.append(f'{g!r}: a character the font does not have')
    files = [f for f in glob.glob(f'{ROOT}/src/PR/tengine/*.c') + glob.glob(f'{ROOT}/port/src/*.c') if f != SOURCE]
    strings = set(re.findall(r'"([^"\\\n]*)"', '\n'.join(open(f, encoding='latin-1').read() for f in files)))
    bad += [f'{e!r} is no string of the game any more' for e, _ in pairs if e not in strings]
    for b in bad:
        print('test_german_text:', b)
    print('test_german_text:', 'FAIL' if bad else f'PASS ({len(pairs)} strings, {len(training)} training messages)')
    return bool(bad)


if __name__ == '__main__':
    sys.exit(main())
