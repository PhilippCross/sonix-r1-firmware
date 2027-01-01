"""The panel's way to a plugin's screen and back, with real LVGL input dispatch.

python3 tests/glass_handover_test.py [--host-root DIR with build_host/lvgl]
Takes the hand-over out of src/main.c. The same with what was queued not thrown away must
fail: the page would be pressed by touches meant for the film.
"""
from pathlib import Path
import argparse, importlib.util, json, re, resource, shlex, subprocess, tempfile

root = Path(__file__).resolve().parent.parent
p = argparse.ArgumentParser(description=__doc__)
p.add_argument('--host-root', type=Path, default=root)
a = p.parse_args()
driver = a.host_root / 'lvgl/src/drivers/evdev/lv_evdev.c'
spec = importlib.util.spec_from_file_location('frame_patch', root / 'tools/lvgl_evdev_frames.py')
module = importlib.util.module_from_spec(spec); spec.loader.exec_module(module)
reader = module.patched(driver.read_text().replace(module.FRAME, ''))
main = (root / 'src/main.c').read_text()


def function(head):
    at = main.rindex(head)  # the player's own; the simulator's empty one comes first
    end, depth = main.index('{', at) + 1, 1
    while depth:
        depth += (main[end] == '{') - (main[end] == '}'); end += 1
    return main[at:end] + '\n'


FORGET = 'touch_forget_queued();'
state = '\n'.join(re.findall(r'^static (?:int fb_touch_fd|bool touch_parked|bool touch_enabled)[^;]*;', main, re.M))
parts = ['static void touch_wake(void) {', 'static void touch_forget_queued(void) {', 'void panel_touch_enable(bool enabled) {']
now = '#include "src/system/core/panel.h"\n' + state + '\n' + ''.join(function(h) for h in parts if h in main)
if FORGET in now:
    versions = [('queue kept', now.replace(FORGET, '(void)touch_forget_queued;'), False), ('actual', now, True)]
else:
    versions = [('actual', now, True)]
objects = sorted((a.host_root / 'build_host/lvgl').rglob('*.o'))
if len(objects) <= 100:
    raise SystemExit('SKIP: no host LVGL objects, build the host player first')
resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
with tempfile.TemporaryDirectory(prefix='sonix-glass-') as d:
    d = Path(d)
    (d / 'evdev.c').write_text(reader)
    for name, text, right in versions:
        inc, binary = d / 'handover.inc', d / name.replace(' ', '-')
        inc.write_text(text)
        libs = shlex.split(subprocess.check_output(['pkg-config', '--libs', 'freetype2', 'sdl2'], text=True))
        built = subprocess.run(['cc', '-std=gnu11', '-O1', '-g', '-Wall', '-Wextra', '-Werror', '-Wno-unused-variable', '-ffunction-sections', '-fdata-sections',
                                '-DHOST_BUILD=1', '-DLV_CONF_INCLUDE_SIMPLE=1', '-I' + str(root), '-I' + str(a.host_root), '-I' + str(a.host_root / 'lvgl'),
                                '-I' + str(driver.parent), '-I/usr/include/freetype2', '-I/usr/include/SDL2',
                                '-DEVDEV_IMPLEMENTATION=' + json.dumps(str(d / 'evdev.c')), '-DHANDOVER_IMPLEMENTATION=' + json.dumps(str(inc)),
                                str(root / 'tests/glass_handover_test.c'), *map(str, objects), '-Wl,--gc-sections', *libs, '-pthread', '-lm', '-ldl', '-o', str(binary)],
                               capture_output=True, text=True)
        assert built.returncode == 0, built.stderr
        ran = subprocess.run([str(binary), str(d / (binary.name + '.fifo'))], capture_output=True, text=True, timeout=30)
        said = ran.stdout + ran.stderr
        assert (ran.returncode == 0) == right, said
        if not right:
            assert 'opened == 1 && mini_presses == 1' in said, said
        print(('PASS ' if right else 'REJECTED ') + name + ': ' + said.strip().splitlines()[0])
