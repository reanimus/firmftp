#!/usr/bin/env python3
"""Validate FIRM hashes, section bounds, CPU entries, ELF ABI and RAM budget."""
import hashlib
import struct
from pathlib import Path

DSP_BASE, DSP_LIMIT = 0x1ff00000, 0x1ff7f000
AXI_BASE, AXI_LIMIT = 0x1ff89000, 0x1ffff000
HEAP_BASE, HEAP_SIZE = 0x20200000, 0x7d00000
FCRAM_DATA_BASE, FCRAM_DATA_LIMIT = 0x27f00000, 0x27f80000
FCRAM_IMAGE_BASE, FCRAM_IMAGE_LIMIT = 0x27c00000, 0x27e00000
FCRAM_CODE_HEAP_SIZE = 0x7a00000
APP_STACK_HEAP_SIZE = 0x7c00000
APP_STACK_BASE, APP_STACK_SIZE = 0x27e01000, 0x10000
PRE_TIMEZONE_HEAP_SIZE = 0x7e00000
LEGACY_HEAP_SIZE = 0x100000


def verify_work_arena(elf, require_heap=False, expected_heap_size=None, require_timezone=False):
    """Validate FCRAM data/NOLOAD reservations, including archived layouts."""
    shoff = struct.unpack_from('<I', elf, 32)[0]
    entsize, count, names = struct.unpack_from('<HHH', elf, 46)
    if entsize != 40 or not count or names >= count or shoff + count * 40 > len(elf):
        raise ValueError('Invalid ELF section table')
    headers = [struct.unpack_from('<10I', elf, shoff + i * 40) for i in range(count)]
    nh = headers[names]
    strings = elf[nh[4]:nh[4] + nh[5]]
    if nh[4] + nh[5] > len(elf):
        raise ValueError('Invalid ELF section names')
    found = heap_found = timezone_found = stack_found = False
    heap_size = None
    image_code = ui_code_range(elf, b".fcram_text", FCRAM_IMAGE_BASE, FCRAM_IMAGE_LIMIT)
    image_rodata = None
    for h in headers:
        name, typ, flags, address, offset, size, link, info, align, entry = h
        if name >= len(strings):
            raise ValueError('Invalid ELF section name')
        label = strings[name:].split(b'\0', 1)[0]
        if label in (b'.m4_work', b'.ftp_work'):
            if (found or typ != 8 or flags != 3 or address != 0x20000000 or
                    not 0 < size <= 0x200000 or align < 32 or size % 32):
                raise ValueError('Invalid FTP NOLOAD arena')
            found = True
        elif label == b'.newlib_heap':
            if (heap_found or not require_heap or typ != 8 or flags != 3 or
                    address != HEAP_BASE or size not in (LEGACY_HEAP_SIZE, PRE_TIMEZONE_HEAP_SIZE, HEAP_SIZE, APP_STACK_HEAP_SIZE, FCRAM_CODE_HEAP_SIZE) or
                    (expected_heap_size is not None and size != expected_heap_size) or
                    (require_timezone and size not in (HEAP_SIZE, APP_STACK_HEAP_SIZE, FCRAM_CODE_HEAP_SIZE)) or align < 32):
                raise ValueError('Invalid newlib NOLOAD heap')
            heap_found = True
            heap_size = size
        elif label == b'.app_stack':
            if (stack_found or typ != 8 or flags != 3 or address != APP_STACK_BASE or
                    size != APP_STACK_SIZE or align < 4096):
                raise ValueError('Invalid application stack reservation')
            stack_found = True
        elif label == b'.fcram_text':
            if not image_code:
                raise ValueError('Invalid FCRAM code')
        elif label in (b'.timezone', b'.fcram_rodata'):
            if (timezone_found or not require_timezone or typ != 1 or flags != 2 or
                    address != (sum(image_code) if image_code else FCRAM_DATA_BASE) or not size or
                    size % (4096 if image_code else 512) or
                    address + size > (FCRAM_IMAGE_LIMIT if image_code else FCRAM_DATA_LIMIT) or offset + size > len(elf) or align < 4096):
                raise ValueError('Invalid embedded timezone section')
            timezone_found = True
            image_rodata = (address, size)
        elif flags & 2 and address >= 0x20000000:
            raise ValueError('Unaccounted FCRAM allocation')
    if require_heap and not heap_found:
        raise ValueError('Missing newlib heap')
    if require_timezone and not timezone_found:
        raise ValueError('Missing embedded timezone section')
    if bool(image_code) != (heap_size == FCRAM_CODE_HEAP_SIZE):
        raise ValueError("FCRAM code and heap reservation disagree")
    if image_code and not image_rodata:
        raise ValueError("FCRAM image missing constants")
    if stack_found != (heap_size in (APP_STACK_HEAP_SIZE, FCRAM_CODE_HEAP_SIZE)):
        raise ValueError('Application stack and heap reservation disagree')
    return found


def ui_code_range(elf, section_name=b".ui_text", base=DSP_BASE, limit=DSP_LIMIT):
    """Return the one page-aligned DSP UI section, if present.

    Older bundles have only DSP constants. Do not make the whole DSP region
    executable merely because a new image contains UI code.
    """
    shoff = struct.unpack_from('<I', elf, 32)[0]
    entsize, count, names = struct.unpack_from('<HHH', elf, 46)
    if entsize != 40 or names >= count or shoff + count * 40 > len(elf):
        raise ValueError('Invalid ELF section table')
    headers = [struct.unpack_from('<10I', elf, shoff + i * 40) for i in range(count)]
    table = headers[names]
    strings = elf[table[4]:table[4] + table[5]]
    result = None
    for name, typ, flags, address, offset, size, link, info, align, entry in headers:
        if strings[name:].split(b'\0', 1)[0] != section_name:
            continue
        if (result or typ != 1 or flags != 6 or address != base or
                not size or size % 4096 or address + size > limit or
                (section_name == b".fcram_text" and align < 4096)):
            raise ValueError('Invalid executable code section: ' + section_name.decode())
        result = (address, size)
    return result


def verify_elf(elf, data, sections, cpu, entry, modern_layout):
    if len(elf) < 52 or elf[:7] != b'\x7fELF\x01\x01\x01':
        raise ValueError('Not little-endian ELF32')
    machine = struct.unpack_from('<H', elf, 18)[0]
    start, phoff = struct.unpack_from('<II', elf, 24)
    flags = struct.unpack_from('<I', elf, 36)[0]
    entsize, count = struct.unpack_from('<HH', elf, 42)
    if (machine != 40 or start != entry or (flags >> 24) != 5 or
            bool(flags & 0x400) != (cpu == 'arm11')):
        raise ValueError('ELF CPU/entry/ABI mismatch')
    if entsize != 32 or not count or phoff + count * entsize > len(elf):
        raise ValueError('ELF program headers invalid')
    # DSP may contain a separately protected UI code section.
    # Heap and workspace must never become FIRM load segments.
    ui_range = ui_code_range(elf) if cpu == "arm11" else None
    image_code = ui_code_range(elf, b".fcram_text", FCRAM_IMAGE_BASE, FCRAM_IMAGE_LIMIT) if cpu == "arm11" else None
    candidates = [(sections[0], 0x080f0000)] if cpu == 'arm9' else [
        (sections[1], AXI_LIMIT if modern_layout else 0x1ffef000)]
    if cpu == 'arm11' and modern_layout:
        candidates.append((sections[2], DSP_LIMIT))
    if cpu == 'arm11' and len(sections) == 4:
        candidates.append((sections[3], FCRAM_IMAGE_LIMIT if int(sections[3]["address"], 16) == FCRAM_IMAGE_BASE else FCRAM_DATA_LIMIT))
    entry_found = dsp_found = timezone_found = False
    loaded_ranges = []
    for n in range(count):
        typ, offset, vaddr, paddr, filesz, memsz, perm, align = struct.unpack_from(
            '<8I', elf, phoff + n * entsize)
        if typ != 1:
            continue
        if filesz > memsz or offset + filesz > len(elf) or paddr != vaddr:
            raise ValueError('Invalid ELF load segment')
        matching = [(s, limit) for s, limit in candidates
                    if int(s['address'], 16) <= vaddr and vaddr + memsz <= limit]
        if not matching:
            raise ValueError('ELF exceeds CPU RAM/heap reserve')
        section, _ = matching[0]
        base = int(section['address'], 16)
        if base == DSP_BASE:
            if memsz != filesz or not filesz or perm not in (4, 5):
                raise ValueError('Invalid DSP segment permissions or initialization')
            if perm == 5 and (vaddr, filesz) != ui_range:
                raise ValueError('DSP executable segment is not the UI code section')
            if ui_range and perm == 4 and vaddr % 4096:
                raise ValueError('DSP constants must start on a protected page')
            dsp_found = True
        if base == FCRAM_IMAGE_BASE:
            if not image_code or memsz != filesz or not filesz or align < 4096:
                raise ValueError('Invalid FCRAM image segment')
            if perm == 5:
                if (vaddr, filesz) != image_code:
                    raise ValueError('FCRAM executable segment exceeds code')
            elif perm == 4:
                if timezone_found or vaddr != sum(image_code) or filesz % 4096:
                    raise ValueError('Invalid FCRAM constants segment')
                timezone_found = True
            else:
                raise ValueError('Writable FCRAM image')
        if base == FCRAM_DATA_BASE:
            if (timezone_found or vaddr != FCRAM_DATA_BASE or memsz != filesz or
                    not filesz or perm != 4 or align < 4096):
                raise ValueError('Invalid timezone segment permissions or initialization')
            timezone_found = True
        if any(vaddr < end and vaddr + memsz > begin for begin, end in loaded_ranges):
            raise ValueError('Overlapping ELF load segments')
        loaded_ranges.append((vaddr, vaddr + memsz))
        foff = section['offset'] + vaddr - base
        if filesz and (vaddr - base + filesz > section['size'] or
                       data[foff:foff + filesz] != elf[offset:offset + filesz]):
            raise ValueError('ELF bytes do not match FIRM')
        if vaddr <= entry < vaddr + filesz and perm & 1:
            entry_found = True
    if not entry_found:
        raise ValueError('CPU entry not in executable ELF segment')
    if cpu == 'arm11' and modern_layout and not dsp_found:
        raise ValueError('Missing DSP constants segment')
    if cpu == 'arm11' and len(sections) == 4 and not timezone_found:
        raise ValueError('Missing timezone load segment')


def verify(path, elf_dir=None, expected_heap_size=None, require_timezone=False):
    data = Path(path).read_bytes()
    if len(data) < 512 or data[:4] != b'FIRM':
        raise ValueError('Bad FIRM header')
    entry11, entry9 = struct.unpack_from('<II', data, 8)
    if (entry9, entry11) != (0x08000040, 0x1ff89034):
        raise ValueError('Unexpected CPU entry')
    # Deployed two-section rollback bundles remain valid. An occupied third
    # header opts into the new DSP layout and its stricter AXI reserved page.
    modern_layout = any(data[0xa0:0xd0])
    expected = [(0x08000040, 0, 0x08100000),
                (AXI_BASE, 1, AXI_LIMIT if modern_layout else 0x1ffffe00)]
    if modern_layout:
        expected.append((DSP_BASE, 1, DSP_LIMIT))
    embedded_timezone = any(data[0xd0:0x100])
    if require_timezone and not embedded_timezone:
        raise ValueError('Missing embedded timezone load section')
    if embedded_timezone and modern_layout:
        image_base = struct.unpack_from('<I', data, 0xd4)[0]
        expected.append((FCRAM_IMAGE_BASE, 1, FCRAM_IMAGE_LIMIT) if image_base == FCRAM_IMAGE_BASE
                        else (FCRAM_DATA_BASE, 1, FCRAM_DATA_LIMIT))
    ranges, destinations, sections = [], [], []
    for i in range(4):
        off, address, size, method = struct.unpack_from('<IIII', data, 0x40 + i * 0x30)
        digest = data[0x50 + i * 0x30:0x70 + i * 0x30]
        if i >= len(expected):
            if off or address or size or method or any(digest):
                raise ValueError('Unexpected extra section')
            continue
        address0, method0, end = expected[i]
        if (address != address0 or method != method0 or not size or
                size % 512 or off % 512 or off < 512):
            raise ValueError('Invalid section layout')
        if off + size > len(data) or address + size > end:
            raise ValueError('Section out of bounds')
        if (any(off < b and off + size > a for a, b in ranges) or
                any(address < b and address + size > a for a, b in destinations)):
            raise ValueError('Overlapping sections')
        if hashlib.sha256(data[off:off + size]).digest() != digest:
            raise ValueError('Section hash mismatch')
        ranges.append((off, off + size))
        destinations.append((address, address + size))
        sections.append({'address': hex(address), 'size': size, 'method': method, 'offset': off})
    if max(b for a, b in ranges) != len(data):
        raise ValueError('Trailing bytes')
    if embedded_timezone and 0x20001000 + len(data) >= min(int(s["address"], 16) for s in sections if int(s["address"], 16) >= 0x20000000):
        raise ValueError('Timezone overlaps chainloader staging image')
    if elf_dir:
        for cpu, entry in (('arm9', entry9), ('arm11', entry11)):
            elf = Path(elf_dir, cpu + '.elf').read_bytes()
            verify_elf(elf, data, sections, cpu, entry, modern_layout)
            if cpu == 'arm11':
                arena = verify_work_arena(elf, require_heap=modern_layout,
                                          expected_heap_size=expected_heap_size,
                                          require_timezone=embedded_timezone)
                if (modern_layout or Path(path).name == 'firmftp.firm' or
                        Path(path).name.startswith(('firmftp-m4', 'firmftp-m5'))) and not arena:
                    raise ValueError('Missing FTP arena')
    return {'sections': sections, 'arm9_entry': hex(entry9), 'arm11_entry': hex(entry11),
            'sha256': hashlib.sha256(data).hexdigest(), 'bytes': len(data)}
