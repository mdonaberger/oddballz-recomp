"""
relift.py - Regenerate Oddballz's lifted tree from your own copy of the game.

Everything below work/ is derived from the game's NE binaries and is never
committed. One command, so a re-lift cannot silently skip a step:

    python tools/relift.py --prepare-only   # extract and verify the disc
    python tools/relift.py                  # lift with pcrecomp's code map
    python tools/relift.py --ida            # IDA 9's maps instead (needs idalib)
"""
import hashlib
import json
import os
import subprocess
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..'))
PC = os.path.abspath(os.environ.get('PCRECOMP_DIR', os.path.join(ROOT, '..', '..', 'pcrecomp')))
ISO = os.path.join(ROOT, 'game', 'Oddballz - Your Wacky Computer Petz (P.F. Magic).ISO')
DISC = os.path.join(ROOT, 'game', 'disc')
INSTALL = os.path.join(ROOT, 'game', 'install')

MODULES = [
    'game/install/ODDZITRO.DLL',
    'game/install/OSNDCLBK.DLL',
    'game/install/SOSLIBOD.DLL',
    'game/install/EGGZ/WALRET/WALRET.ODD',
    'game/install/ODDBALLZ.WAD',          # the host, last
]
WAD_SHA1 = '5331869a089b1a2beb4c59e2c7ef374ff9e2da30'
EGG_SHA256 = 'e8e4c8b07598ac29becf097b6300268e9831b160e9a6313abea6f6446b247911'
EGGS = ['DYNAROO', 'HONKER', 'LIPS', 'MODVARK', 'QUADRPUS', 'WALRET', 'ZOTT']


def run(*cmd):
    print('>', ' '.join(cmd), flush=True)
    subprocess.run(cmd, cwd=ROOT, check=True)


def sha(path, algo):
    h = hashlib.new(algo)
    with open(path, 'rb') as f:
        for block in iter(lambda: f.read(1 << 20), b''):
            h.update(block)
    return h.hexdigest()


def prepare():
    """Extract the disc and prove the WAD and egg code images are the expected
    ones. Existing generated trees are validated, never overwritten."""
    if not os.path.exists(DISC):
        os.makedirs(DISC, exist_ok=True)
        run('7z', 'x', '-y', ISO, '-o' + DISC)
    if not os.path.exists(INSTALL):
        os.makedirs(INSTALL, exist_ok=True)
        run(sys.executable, os.path.join(PC, 'tools', 'assets', 'is3extract.py'),
            os.path.join(DISC, 'ODDBALLZ.Z'), os.path.join(DISC, 'ODDLINGZ.1'),
            os.path.join(DISC, 'ODDLINGZ.2'), os.path.join(DISC, 'SYSTEM.Z'),
            '-o', INSTALL)
    for f in ('ODDZITRO.DLL', 'ODDZITRX.DLL'):
        src, dst = os.path.join(DISC, f), os.path.join(INSTALL, f)
        if not os.path.exists(dst):
            open(dst, 'wb').write(open(src, 'rb').read())
    for f in ('WING.DLL', 'CTL3DV2.DLL'):
        src = os.path.join(INSTALL, 'winsys', f)
        dst = os.path.join(INSTALL, f)
        if not os.path.exists(dst):
            open(dst, 'wb').write(open(src, 'rb').read())

    wad = os.path.join(INSTALL, 'ODDBALLZ.WAD')
    if not os.path.exists(wad) or sha(wad, 'sha1') != WAD_SHA1:
        sys.exit(f'{wad}: missing or not the expected Oddballz WAD')
    sys.path.insert(0, os.path.join(PC, 'tools', 'ne'))
    from ne_parse import parse_ne
    seen = 0
    for egg in EGGS:
        for ext in ('ODD', 'ODX'):
            path = os.path.join(INSTALL, 'EGGZ', egg, f'{egg}.{ext}')
            if not os.path.exists(path):
                continue
            ne = parse_ne(path)
            if hashlib.sha256(ne.segments[0].data).hexdigest() != EGG_SHA256:
                sys.exit(f'{path}: unexpected egg code image')
            seen += 1
    if seen != 14:
        sys.exit(f'egg census: found {seen} of 14 expected egg files')


def main():
    prepare()
    if '--prepare-only' in sys.argv:
        print('game payload verified')
        return
    os.makedirs(os.path.join(ROOT, 'work', 'ida'), exist_ok=True)
    if '--ida' in sys.argv:
        for m in MODULES:
            stem = os.path.splitext(os.path.basename(m))[0]
            run(sys.executable, os.path.join(PC, 'tools', 'ida', 'ida_export.py'),
                m, f'work/ida/{stem}.json')
    run(sys.executable, os.path.join(PC, 'tools', 'ne', 'ne_link.py'),
        '--work', 'work', '--ida-dir', 'work/ida', '--seeds', 'tools/entry_seeds.json',
        '--prefix', 'recomp',
        '--shims', 'runtime/macos', *MODULES)
    run(sys.executable, os.path.join(PC, 'tools', 'ne', 'patch_borland_eh.py'),
        '--work', 'work', *MODULES)
    patch_ball_colours()
    patch_palette_table()


def patch_ball_colours():
    """The ball painter (seg017_2608) shades draw-struct +0x8 into bp-0x9 and
    +0x9 into bp-0xA, and its pixel loop fills the body with bp-0xA while using
    bp-0x9 only for the edge blend. But the producer (seg015_872A) lands the
    breed FILL colour in +0x8 and the outline in +0x9 -- the reverse of what the
    painter's fill slot consumes. Taken literally the engine would fill every
    ball body with the outline colour (244 -> black), which is exactly the
    colourless/transparent body observed. Swap the two source offsets so the
    body fill reads the breed-fill field (+0x8) and the edge reads the outline
    (+0x9). Verified empirically by capture: this makes HONKER render purple.
    See .omc/swarm/20261227-1958/reports/."""
    path = os.path.join(ROOT, 'work', 'src', 'seg017.c')
    src = open(path).read()
    i = src.find('void seg017_2608(CPU *cpu)')
    j = src.find('\nvoid seg017_', i + 20)
    lines = src[i:j].split('\n')
    src8 = [k for k, l in enumerate(lines) if 'cpu->bx + 0x8' in l]
    src9 = [k for k, l in enumerate(lines) if 'cpu->bx + 0x9' in l]
    assert len(src8) == 1 and len(src9) == 1 and src8[0] < src9[0], 'seg017_2608 layout changed'
    lines[src8[0]] = lines[src8[0]].replace('cpu->bx + 0x8', 'cpu->bx + 0x9')
    lines[src9[0]] = lines[src9[0]].replace('cpu->bx + 0x9', 'cpu->bx + 0x8')
    open(path, 'w').write(src[:i] + '\n'.join(lines) + src[j:])
    print('> patched seg017_2608 fill/outline colour offsets')


def patch_palette_table():
    """Seed the engine's 4-byte-per-entry RGBQUAD table at ds:0x622A with the
    game's own out/pal colours after seg011_0B0E parses the script.

    The table starts at ds:0x622A (entry c is 0x622A + c*4, B,G,R,0) -- that
    exact buffer is handed to WinGCreateBitmap as the surface BITMAPINFO colour
    table, and its bytes feed seg017_158F's ball shade builder. The guest's
    out/pal parser leaves red and green zeroed, so every WinG surface and every
    ball fill collapses toward blue/grey/black instead of the breed colours.
    Write the true RGBQUAD triples back once all 256 entries are parsed, at
    seg011_0B6B's loop exit (si == 0x100)."""
    path = os.path.join(ROOT, 'work', 'src', 'seg011.c')
    src = open(path).read()
    i = src.find('void seg011_0B6B(CPU *cpu)')
    j = src.find('\nvoid seg011_', i + 20)
    body = src[i:j]
    anchor = '''L_seg011_0B6B_000B6B:;
    flags_cmp16(cpu, cpu->si, 0x100);        /* cmp si, 0x100 */'''
    assert anchor in body, 'seg011_0B6B loop layout changed'
    seed = anchor + '''
    { extern const uint8_t *recomp_game_palette_rgb(void);
      static int seeded;
      if (!seeded && cpu->si == 0x100 && cpu->ds == 0x44) {
          const uint8_t *pal = recomp_game_palette_rgb();
          if (pal) {
              for (unsigned c = 0; c < 256; c++) {
                  mem_write8(cpu, cpu->ds, (uint16_t)(0x622A + c * 4 + 0), pal[c * 3 + 2]); /* B */
                  mem_write8(cpu, cpu->ds, (uint16_t)(0x622A + c * 4 + 1), pal[c * 3 + 1]); /* G */
                  mem_write8(cpu, cpu->ds, (uint16_t)(0x622A + c * 4 + 2), pal[c * 3 + 0]); /* R */
                  mem_write8(cpu, cpu->ds, (uint16_t)(0x622A + c * 4 + 3), 0);
              }
              /* The two bytes at 0x6228..9 lead into entry 0; clear them too. */
              mem_write8(cpu, cpu->ds, 0x6228, 0);
              mem_write8(cpu, cpu->ds, 0x6229, 0);
              seeded = 1;
          }
      }
    }'''
    open(path, 'w').write(src[:i] + body.replace(anchor, seed, 1) + src[j:])
    print('> patched seg011_0B6B out/pal RGBQUAD table seed')


if __name__ == '__main__':
    main()
