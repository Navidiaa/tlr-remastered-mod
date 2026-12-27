"""Check or restore the build-bound startup cut without replacing other mods."""
import argparse
import os
from pathlib import Path

BUILD = '3a8d0f8ee79cf08a48e975dbcb8de5ff'
OFFSET = 0x2CB54B8
ORIGINAL = bytes.fromhex('28028052')
PATCHED = bytes.fromhex('48008052')


def ensure(directory, apply=False):
    directory = Path(directory)
    fixes = (directory / 'main.fixups.tsv').read_text()
    if f'# BUILD_ID\t{BUILD}' not in fixes:
        raise ValueError('Unsupported TLR build; refusing fixed-offset patch')
    path = directory / 'main.patched.bin'
    data = path.read_bytes()
    before = data[OFFSET:OFFSET+4]
    if before not in (ORIGINAL, PATCHED):
        raise ValueError(f'Unexpected startup instruction: {before.hex()}')
    if before == ORIGINAL:
        if not apply: raise ValueError('Startup skip missing from packaged guest')
        changed = bytearray(data); changed[OFFSET:OFFSET+4] = PATCHED
        temp = path.with_name(path.name + '.startup-next')
        temp.write_bytes(changed); os.replace(temp, path)
    cuts = directory / 'main.cuts.tsv'
    text = cuts.read_text()
    if not any(line.startswith(f'{OFFSET:#x}\t') for line in text.splitlines()):
        if not apply: raise ValueError('Startup cut missing from package manifest')
        text += ('' if text.endswith('\n') else '\n') + f'{OFFSET:#x}\t{ORIGINAL.hex()}\t{PATCHED.hex()}\tStartup: bypass branding panels after native title initialization\n'
        temp = cuts.with_name(cuts.name + '.startup-next')
        temp.write_text(text); os.replace(temp, cuts)
    print('Startup skip present in guest and cut manifest:', directory)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('directory', type=Path)
    parser.add_argument('--apply', action='store_true')
    args = parser.parse_args()
    ensure(args.directory, args.apply)
