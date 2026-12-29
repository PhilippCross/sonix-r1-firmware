#!/usr/bin/env python3
"""The two shortcuts tools/lvgl_draw_patch.py puts into LVGL's text code give what LVGL gives.

lv_bidi.c copies a line without right-to-left letters as it is, lv_text_ap.c a text
without Arabic. Both files are also built as LVGL ships them, the patch taken back
out, and random lines -- Latin, Cyrillic, Korean, Hebrew, Arabic, broken UTF-8, cut
in the middle of a letter -- must come out of both the same, byte for byte.

python3 tests/lvgl_text_shortcuts_test.py   (after `make host`)
"""
from pathlib import Path
import importlib.util
import os
import shlex
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
LVGL = ROOT / 'lvgl'
OBJECTS = [str(p) for p in (ROOT / 'build_host').rglob('*.o') if 'lvgl' in p.relative_to(ROOT / 'build_host').parts]
if not OBJECTS or not (LVGL / 'src/misc/lv_bidi.c').is_file():
    sys.exit('needs LVGL and `make host` first')

spec = importlib.util.spec_from_file_location('lvgl_draw_patch', ROOT / 'tools/lvgl_draw_patch.py')
patch = importlib.util.module_from_spec(spec)
spec.loader.exec_module(patch)


def shipped(name):
    text = (LVGL / name).read_text(encoding='utf-8')
    assert patch.patched(name, text) == text, name + ' is not patched'
    for path, count, before, after in patch.EDITS:
        if path == name:
            text = text.replace(after, before)
    text = text.replace(patch.BODIES[name].rstrip('\n'), '')
    assert 'Sonix' not in text, name
    return text


C = r'''
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lvgl/lvgl.h"
#include "lvgl/src/misc/lv_bidi_private.h"
#include "lvgl/src/misc/lv_text_private.h"
#include "lvgl/src/misc/lv_text_ap.h"
lv_font_t font_ui_14;
void shipped_bidi(const char *, char *, uint32_t, lv_base_dir_t, uint16_t *, uint16_t);
void shipped_ap(const char *, char *);
size_t shipped_ap_len(const char *);
#define N(a) ((int)(sizeof(a) / sizeof(a[0])))
static const char *const PART[] = {
	"a", "Z", "1", "22", " ", "(", ")", "[", "]", "<", "-", ".", ":", "/", "%", "\xE2\x80\xA6", "\xC2\xB7", "\xE2\x80\x94", "\xD0\x96", "\xD1\x8F",
	"\xE6\x9B\xB2", "\xEA\xB0\x80", "\xEF\xBC\x9A", "\xC3\xA9", "\xE2\x82\xAC", "\xF0\x9F\x8E\xB5", "\xD5\xA1", /* 27 in one direction */
	"\xD7\x90", "\xD8\xA7", "\xD9\x84", "\xD9\x8B", "\xDB\x8C", "\xD9\x85", "\xE2\x80\xAE", "\xEF\xBB\xBC", "\xEF\xBB\xBF", /* 9 that are not */
	"\xFF", "\xD0", "\x96", "\xE2\x80", "\xF0\x9F", "\xC0\x80", "\xF4\x90\x80\x80", "\xF0\x80\x80\x80", "\xDC\x90"};
static void differ(const char *what, const char *s) {
	printf("%s differs:", what);
	for (; *s; s++) printf(" %02X", (unsigned char)*s);
	puts("");
	exit(1);
}
int main(void) {
	int plain = 0;
	lv_init();
	srand(7);
	for (int k = 0; k < 600000; k++) {
		char s[160] = "", a[700], b[700];
		uint16_t pa[200] = {0}, pb[200] = {0};
		int kind = rand() % 4, upto = kind < 2 ? 27 : kind == 2 ? 36 : N(PART);
		for (int i = rand() % 18; i > 0; i--) strcat(s, PART[rand() % upto]);

		memset(a, 0x55, sizeof(a)); memset(b, 0x55, sizeof(b));
		lv_text_ap_proc(s, a); shipped_ap(s, b);
		if (strcmp(a, b) || lv_text_ap_strlen(s) != shipped_ap_len(s)) differ("the Arabic pass", s);
		plain += !strcmp(a, s);
		if (upto == N(PART)) continue; /* the bidi pass is given whole letters, cut or not */

		uint32_t cut = rand() % 4 ? (uint32_t)strlen(s) : (uint32_t)rand() % (uint32_t)(strlen(s) + 1), at = 0, letters = 0;
		while (at < cut) { uint32_t next = at; if (!lv_text_encoded_next(s, &next) || next > cut) break; at = next; letters++; }
		lv_base_dir_t dir = (lv_base_dir_t)(rand() % 3);
		memset(a, 0x55, sizeof(a)); memset(b, 0x55, sizeof(b));
		lv_bidi_process_paragraph(s, a, cut, dir, pa, (uint16_t)letters);
		shipped_bidi(s, b, cut, dir, pb, (uint16_t)letters);
		if (memcmp(a, b, sizeof(a)) || memcmp(pa, pb, sizeof(pa))) differ("the order of a line", s);
	}
	if (plain < 100000) return 2;
	puts("LVGL text shortcuts: the same as LVGL over 600000 texts");
	return 0;
}
'''


def flags(*cmd):
    return shlex.split(subprocess.run(cmd, check=True, capture_output=True, text=True).stdout)


with tempfile.TemporaryDirectory(prefix='sonix-lvgl-text-') as tmp:
    tmp = Path(tmp)
    cc = shlex.split(os.environ.get('CC', 'cc'))
    common = ['-O1', '-I.', '-Ilvgl', '-Ilvgl/src/misc', '-DLV_CONF_INCLUDE_SIMPLE=1', '-DHOST_BUILD=1',
              *flags('sdl2-config', '--cflags'), *flags('pkg-config', '--cflags', 'freetype2')]
    names = {'src/misc/lv_bidi.c': ['lv_bidi_process_paragraph=shipped_bidi', 'lv_bidi_process=shipped_bidi_all', 'lv_bidi_detect_base_dir=shipped_bidi_dir',
                                    'lv_bidi_get_logical_pos=shipped_bidi_logical', 'lv_bidi_get_visual_pos=shipped_bidi_visual',
                                    'lv_bidi_calculate_align=shipped_bidi_align', 'lv_bidi_set_custom_neutrals_static=shipped_bidi_neutrals'],
             'src/misc/lv_text_ap.c': ['lv_text_ap_proc=shipped_ap', 'lv_text_ap_strlen=shipped_ap_len', 'ap_chars_map=shipped_ap_map']}
    made = []
    for name, renames in names.items():
        # The includes are relative to the directory it lies in.
        text = shipped(name).replace('#include "../', '#include "%s/' % (LVGL / 'src')).replace('#include "lv_', '#include "%s/lv_' % (LVGL / 'src/misc'))
        source = tmp / Path(name).name
        source.write_text(text, encoding='utf-8')
        made.append(str(source.with_suffix('.o')))
        subprocess.run([*cc, *common, *('-D' + r for r in renames), '-c', str(source), '-o', made[-1]], check=True, cwd=ROOT)
    (tmp / 'main.c').write_text(C, encoding='utf-8')
    subprocess.run([*cc, *common, str(tmp / 'main.c'), *made, *OBJECTS, '-o', str(tmp / 'test'), *flags('sdl2-config', '--libs'),
                    *flags('pkg-config', '--libs', 'freetype2'), '-lm', '-lpthread'], check=True, cwd=ROOT)
    subprocess.run([str(tmp / 'test')], check=True)
