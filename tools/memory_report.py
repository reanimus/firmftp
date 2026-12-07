#!/usr/bin/env python3
"""Report static regional headroom from ELF files after native verification.

This is a link-time budget, including BSS and alignment holes. It does not
measure live heap use, stack high-water marks, or allocation fragmentation.
"""
import argparse
import json
from pathlib import Path
import struct

from verify_firm import AXI_BASE, AXI_LIMIT, DSP_BASE, DSP_LIMIT, FCRAM_DATA_BASE, FCRAM_DATA_LIMIT, FCRAM_IMAGE_BASE, FCRAM_IMAGE_LIMIT

ROOT = Path(__file__).resolve().parents[1]


def measure(arm9, arm11):
    """Consume already-verified ELF32 images; return byte counts per region."""
    code_image = b".fcram_text\0" in arm11
    regions = {
        'ARM9 AHB': (0x08000040, 0x080f0000, 1),
        'ARM11 AXI': (AXI_BASE, AXI_LIMIT, 1),
        'DSP': (DSP_BASE, DSP_LIMIT, 4096),
        'FCRAM constants': (FCRAM_IMAGE_BASE if code_image else FCRAM_DATA_BASE, FCRAM_IMAGE_LIMIT if code_image else FCRAM_DATA_LIMIT, 1),
        'FCRAM workspace': (0x20000000, 0x20200000, 1),
    }
    ends = {name: bounds[0] for name, bounds in regions.items()}
    heap_bytes = 0
    for cpu, elf in (('arm9', arm9), ('arm11', arm11)):
        phoff = struct.unpack_from('<I', elf, 28)[0]
        entsize, count = struct.unpack_from('<HH', elf, 42)
        for index in range(count):
            typ, offset, address, physical, size, memory, flags, align = struct.unpack_from(
                '<8I', elf, phoff + index * entsize)
            if typ != 1:
                continue
            for name in (('ARM9 AHB',) if cpu == 'arm9' else
                         ('ARM11 AXI', 'DSP', 'FCRAM constants')):
                base, limit, page = regions[name]
                if base <= address < limit:
                    ends[name] = max(ends[name], address + memory)
        if cpu == 'arm11':
            shoff = struct.unpack_from('<I', elf, 32)[0]
            entsize, count, names = struct.unpack_from('<HHH', elf, 46)
            headers = [struct.unpack_from('<10I', elf, shoff + i * entsize) for i in range(count)]
            table = headers[names]
            strings = elf[table[4]:table[4] + table[5]]
            for name, typ, flags, address, offset, size, link, info, align, entry in headers:
                label = strings[name:].split(b'\0', 1)[0]
                if label in (b'.ftp_work', b'.m4_work'):
                    ends['FCRAM workspace'] = address + size
                elif label == b'.newlib_heap':
                    heap_bytes = size
    result = {}
    for name, (base, limit, page) in regions.items():
        end = (ends[name] + page - 1) // page * page
        used = end - base
        if not 0 <= used <= limit - base:
            raise ValueError('Memory budget exceeded: ' + name)
        result[name] = {'used': used, 'capacity': limit - base, 'free': limit - end}
    return {'regions': result, 'heap_capacity': heap_bytes}


def render(manifests):
    """Format both variants without treating reserved heap bytes as free RAM."""
    lines = ['## Static memory budgets', '',
             '| Region | Debug used / free (KiB) | Release used / free (KiB) |',
             '| --- | ---: | ---: |']
    for region in manifests[0]['memory']['regions']:
        values = [m['memory']['regions'][region] for m in manifests]
        cells = ['{:.1f} / {:.1f}'.format(v['used'] / 1024, v['free'] / 1024) for v in values]
        lines.append('| ' + region + ' | ' + ' | '.join(cells) + ' |')
    lines += ['', 'The FCRAM constants row includes executable code in the map-picker layout.',
              'Includes BSS, alignment holes and DSP page rounding; excludes reserved guard pages.',
              'Heap values are capacity, not measured runtime availability.', '']
    for manifest in manifests:
        lines.append('- {}: FIRM {:,} bytes; heap capacity {:g} MiB ({}).'.format(
            manifest['mode'], manifest['validation']['bytes'],
            manifest['memory']['heap_capacity'] / (1024 * 1024), manifest['build_id']))
    return '\n'.join(lines) + '\n'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--build-dir', type=Path, default=ROOT / 'build')
    parser.add_argument('--output', type=Path, help='Append Markdown to a CI summary file')
    args = parser.parse_args()
    manifests = [json.loads((args.build_dir / mode / 'verified.json').read_text())
                 for mode in ('debug', 'release')]
    if manifests[0]['build_input_sha256'] != manifests[1]['build_input_sha256']:
        parser.error('Debug and release must have matching source inputs')
    report = render(manifests)
    print(report, end='')
    if args.output:
        with args.output.open('a') as stream:
            stream.write(report)


if __name__ == '__main__':
    main()
