#!/usr/bin/env python3
"""test_language.py -- the game's text in the other languages (port/src/turok_language.c), compiled and asked.

  - every English entry is found (the list is sorted), has every language, and is still a string of the game or of the port's
    menus, so a label that is reworded shows up here instead of staying English;
  - every string the engine names text_* is translated, or listed below as the same everywhere;
  - every text fits its place: the glyphs' advance (12 px large, 8 px small) times the place's scale, inside its box;
  - only characters the fonts draw are used, digits the game writes into a string come through, the small font gets no accents;
  - in English every string comes back as the same pointer."""
import glob
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SOURCE = f'{ROOT}/port/src/turok_language.c'
ENGINE = f'{ROOT}/src/PR/tengine'
LANGUAGES = ('french', 'spanish', 'italian', 'german')
SAME = {'ok', 'gpu', 'cpu', '+', 'controller pak', 'raptor', 'cyborg', 'moschops', 'greg mode', 'dana mode', 'rhia jam', 'amy jam',
        'robins cheat', 'garys cheat', 'the big cheat', 'warp longhunter', 'warp trex', 'warp campaigner', '!\\'}
DRIVER = r'''
#include <stdio.h>
#include <string.h>
#include "turok_language.h"
int g_cfg_language;
void *pFont[26];
unsigned char FontGermanA[128], FontGermanO[128], FontGermanU[128], FontComma[128], letter[128];
int main(void)
{
    static char line[256];
    char **t;
    int i;
    for (i = 0; i < 26; i++) pFont[i] = letter;
    memset(letter, 0x55, sizeof letter);
    while (fgets(line, sizeof line, stdin)) {
        line[strcspn(line, "\n")] = 0;
        g_cfg_language = 0;
        if (turokText(line, 1) != line) puts("ENGLISH CHANGES");
        for (g_cfg_language = 1; g_cfg_language < TUROK_LANGUAGES; g_cfg_language++) { puts(turokText(line, 1)); puts(turokText(line, 0)); }
    }
    for (g_cfg_language = 0; g_cfg_language < TUROK_LANGUAGES; g_cfg_language++)
        for (i = 10000; i < 10030; i++)
            if ((t = turokTrainingText(i))) { printf("#%d#%d", g_cfg_language, i); for (; *t; t++) printf("|%s", turokText(*t, 1)); puts(""); }
    printf("glyphs ");
    for (i = 0; i < 256; i++) if (turokAccentGlyph(i)) putchar(i);
    puts("");
    return 0;
}
'''


def read(path):
    return open(path, encoding='latin-1').read()


def names(path):
    """The English strings a source file names: {variable: string}, {variable_i: string} for an array."""
    src = re.sub(r'/\*.*?\*/|//[^\n]*', '', read(path), flags=re.S)
    found = dict(re.findall(r'char\s+(\w+)\[\w*\]\s*=\s*\{?\s*"([^"]*)"', src))
    for name, body in re.findall(r'char \*const\s+(\w+)\[\w*\]\s*=\s*\{(.*?)\}', src, re.S):      # a setting's texts, one a value
        found.update({f'{name}_{i}': s for i, s in enumerate(re.findall(r'"([^"]*)"', body))})
    return found


def width(path, name):
    """A box's width when the game is not in English."""
    return int(re.search(rf'#define\s+{name}\s+\(?(?:g_cfg_language \? )?(\d+)', read(path))[1])


def places():
    """(what, its strings, the most characters of the large font that fit)"""
    options, save, cheats, pause = (f'{ENGINE}/{f}.c' for f in ('options', 'loadsave', 'cheats', 'pause'))
    display, effects, controls, updates = (f'{ENGINE}/menu_{f}.c' for f in ('display', 'effects', 'controls', 'updates'))
    opt, sav, che, pau = names(options), names(save), names(cheats), names(pause)
    title = ('text_load', 'text_startgame', 'text_training', 'text_options', 'text_entercheat', 'text_cheatmenu')
    big = ('text_control_', 'text_blood', 'text_music', 'text_sfx', 'text_opacity', 'text_looksens', 'text_movesens', 'text_exit',
           'text_drawdist', 'text_move', 'text_recenter', 'text_invert', 'text_display', 'text_updates', 'text_padcontrols',
           'text_controls', 'text_fullscreen', 's_res_label')
    pick = lambda d, prefixes: [v for k, v in d.items() if k.startswith(tuple(prefixes))]
    config = read(f'{ROOT}/port/src/config.c')
    actions = re.findall(r'case BIND_\w+:\s+return "([^"]+)"', config) + ['touch aim', 'aim speed', 'gyro aim', 'gyro speed']
    buttons = re.findall(r'"(dpad \w+)"', config) + ['none', 'press button']
    boxes = [sav[k] for k in sav if re.match('text_(yes|no$|nocontroller|pak|incomp|error|noval|gamenot|gamesaved|button|must|aturok|toomany'
                                             '|noroom|cannot|saveover|existing|thisgame|delete|activated|invalid|code|entercheatcode)', k)]
    boxes += ['do you wish to', 'save your game', 'quit training', 'are you sure', 'restart game', 'how do you', 'wish to play',
              'tutorial', 'time challenge']
    cheat = [v for k, v in sav.items() if k in re.findall(r'\{(text_\w+),\s*sizeof', read(save))]
    row = lambda path, name, scale: (width(path, name) - 12 - 4) / (12 * scale)       # text starts 12 px into the box
    return [
        ('options', pick(opt, big), width(options, 'OPTIONS_WIDTH') / 12),
        ('display', pick(names(display), ['text_']) + ['effects', 'language english', 'back'], row(display, 'DISPLAY_WIDTH', .8)),
        ('effects', pick(names(effects), ['text_fx_']), (width(effects, 'FX_WIDTH') - 12 - 24 - 12) / 9.6),
        ('ground detail', pick(names(effects), ['text_fx_grass']), (width(effects, 'FX_WIDTH') - 12 - 24 - 27 - 12) / 9.6),
        ('updates', pick(names(updates), ['text_upd_']), row(updates, 'UPD_WIDTH', .8) + .5),
        ('gamepad', [names(controls)['text_pad_hint'], 'defaults'], row(controls, 'PAD_WIDTH', .8) + .5),
        ('an action', actions, 10),
        ('its button', buttons, 12),
        ('its key', ['press a key', 'none'], row(controls, 'CONTROLS_WIDTH', .8) - 11),
        ('bottom buttons', ['cancel', 'clear'], 8.5),
        ('pause menu', [v for k, v in pau.items() if re.match('text_(resume|options|keys|load|enter|cheat|restart|quit)', k)],
         (width(pause, 'PAUSE_WIDTH') - 4) / 12),
        ('title menu', [pau[k] for k in title] + pick(pau, ['text_difficulty']), (width(pause, 'TITLE_WIDTH') - 8) / 12),
        ('cheat menu', pick(che, ['text_' + s for s in ('invinc', 'spirit', 'all', 'unlim', 'big', 'tiny', 'pen', 'purdy', 'infinite', 'fly',
                                                        'quack', 'disco', 'warp', 'gallery', 'show', 'exit')]),
         (width(cheats, 'CHEAT_WIDTH') - 4) / 8.4),
        ('gallery help', pick(che, ['text_ginst']), (216 + 24 - 16) / 7.2),
        ('gallery help head', ['instructions'], (216 + 24 - 16) / 12),
        ('gallery names', list(names(f'{ENGINE}/tengine.c').values()), (320 - 17) / 12),
        ('message boxes', boxes + cheat, width(save, 'REQUESTOR_WIDTH') / 12),
        ('cheat codes given', cheat, (width(save, 'CHEATCODE_WIDTH') - 4) / 12),
        ('load menu', ['load', 'exit'], (width(save, 'LOAD_OPTIONSW') - 8) / 12),
        ('save menu', ['save', 'delete', 'show all', 'exit'], (width(save, 'SAVE_OPTIONSW') - 8) / 8.4),
        ('new save, small font', ['new note'], (160 - 6) / 8),
        ('best time, small font', ['best time'], 14),
        ('keys', ['level icons', 'exit'], (width(f'{ENGINE}/levelkeys.c', 'KEYS_WIDTH') - 4) / 12),
        ('in the game', [v for f in ('pickup', 'tmove', 'introcam', 'cinecam', 'onscrn') for k, v in names(f'{ENGINE}/{f}.c').items()
                         if k.startswith('text_')], 320 / 9.6),
    ]


def main():
    src = open(SOURCE, encoding='utf-8').read()
    src = src[src.index('s_text[] = {'):src.index('#define ENTRIES')]
    table = {e: re.findall(r'"([^"]*)"', t) for e, t in re.findall(r'^    \{ "([^"\\]+)",\s*\{(.*?)\} \},$', src, re.M | re.S)}
    assert len(table) > 340, 'the word list is not where this test looks'
    bad = [f'{e!r} has {len(t)} languages' for e, t in table.items() if len(t) != 4 or not all(t)]
    probes = [('level 5 key', 4, 'schlüssel für level 5', 'schlussel fur level 5'), ('3 keys to find', 1, '3 clés à trouver', '3 cles a trouver'),
              ('dean seltzer as turok', 2, 'dean seltzer as turok', 'dean seltzer as turok'), ('1920 x 1080', 3, '1920 x 1080', '1920 x 1080')]
    ask = list(table) + [p[0] for p in probes]
    with tempfile.TemporaryDirectory() as d:
        open(f'{d}/t.c', 'w').write(DRIVER)
        subprocess.run(['gcc', '-m32', '-O1', '-Wall', '-Werror', '-fsanitize=undefined', f'-I{ROOT}/port/include', f'{d}/t.c', SOURCE,
                        '-o', f'{d}/t'], check=True)
        out = subprocess.run([f'{d}/t'], input='\n'.join(ask) + '\n', capture_output=True, encoding='latin-1', check=True)
    bad += [out.stderr] if out.stderr else []
    out = out.stdout.splitlines()
    said = {(e, k): out[8 * i + 2 * k:][:2] for i, e in enumerate(ask) for k in range(4)}
    bad += [f'{e!r} in {LANGUAGES[k]} gives {said[e, k]}' for e in table for k in range(4) if said[e, k][0] != table[e][k]]
    bad += [f'{e!r} in {LANGUAGES[k - 1]} gives {said[e, k - 1]}' for e, k, *want in probes if said[e, k - 1] != want]
    bad += [f'{e!r}: an accent reached the small font: {s[1]!r}' for (e, _), s in said.items() if not s[1].isascii()]
    rest = out[8 * len(ask):]
    glyphs = rest.pop()[7:]
    ids = set(re.findall(r'case (100\d\d):', read(f'{ENGINE}/train.c')))
    training = {}
    for r in rest:
        _, k, body = r.split('#')
        training[int(k), body[:5]] = body.split('|')[1:]
    if set(training) != {(k, i) for k in range(1, 5) for i in ids}:
        bad.append('training messages are missing')
    for (k, i), lines in training.items():
        high = 16 + sum(18 if x else 8 for x in lines)
        if high > 180 or max(map(len, lines)) * 9.6 > 280:
            bad.append(f'training {i} in {LANGUAGES[k - 1]} does not fit: {high} px, {max(map(len, lines))} characters')
    # The large font: letters, digits and these; the rest would be drawn as a letter. Lines with other characters are the small font's.
    large = re.compile(f"[a-z0-9 .,{re.escape(glyphs)}]*")
    for e, t in table.items():
        if re.search('[A-Z%]|[.]{3}', e):
            continue
        bad += [f'{x!r}: a character the font does not have' for x in t if not large.fullmatch(x)]
    bad += [f'{x!r}: a character the font does not have' for t in training.values() for x in t if not large.fullmatch(x)]
    for what, strings, most in places():
        assert strings, what
        for e in strings:
            for k, x in enumerate(table.get(re.sub(r'\d', '0', e, count=1), table.get(e, []))):
                if len(x) > most:
                    bad.append(f'{what}: {x!r} ({LANGUAGES[k]}) has {len(x)} characters, {int(most)} fit')
    files = glob.glob(f'{ENGINE}/*.c') + [f for f in glob.glob(f'{ROOT}/port/src/*.c*') if f != SOURCE]
    strings = {s for f in files for s in re.findall(r'"([^"\\\n]*)"', read(f))}
    bad += [f'{e!r} is no string of the game any more' for e in table if e not in strings and e not in ('warp level 0', 'level warp 0')]
    for f in glob.glob(f'{ENGINE}/*.c'):
        if not f.endswith('/train.c'):
            bad += [f'{os.path.basename(f)}: {s!r} has no translation' for k, s in names(f).items()
                    if k.startswith('text_') and not {s, re.sub(r'\d', '0', s, count=1)} & (set(table) | SAME)]
    for b in bad:
        print('test_language:', b)
    print('test_language:', 'FAIL' if bad else f'PASS ({len(table)} strings, {len(training) // 4} training messages, 4 languages)')
    return bool(bad)


if __name__ == '__main__':
    sys.exit(main())
