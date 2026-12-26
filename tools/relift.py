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


def patch_ball_colours():
    """seg017_2608 reads the draw-struct bytes +0x8 (fill colour) and +0x9
    (outline colour) into bp-0x9/bp-0xA, but seg017_2A37 fills with bp-0xA.
    The builder stores fill in +0x8, so the lifted order fills every ball
    with the outline colour (244 -> 247, black) instead of its real colour
    (e.g. HONKER 95, purple). Swap the two source offsets in 2608 so the
    fill colour reaches the rasteriser. Verified: pet renders purple."""
    path = os.path.join(ROOT, 'work', 'src', 'seg017.c')
    src = open(path).read()
    i = src.find('void seg017_2608(CPU *cpu)')
    j = src.find('\nvoid seg017_', i + 20)
    lines = src[i:j].split('\n')
    assert 'cpu->bx + 0x8' in lines[16] and 'cpu->bx + 0x9' in lines[27], 'seg017_2608 layout changed'
    lines[16] = lines[16].replace('cpu->bx + 0x8', 'cpu->bx + 0x9')
    lines[27] = lines[27].replace('cpu->bx + 0x9', 'cpu->bx + 0x8')
    open(path, 'w').write(src[:i] + '\n'.join(lines) + src[j:])
    print('> patched seg017_2608 fill/outline colour offsets')


if __name__ == '__main__':
    main()
