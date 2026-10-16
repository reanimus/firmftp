#!/usr/bin/env python3
"""Validate M0 FIRM hashes, section bounds, CPU entries, ELF ABI and RAM budget."""
import hashlib
import struct
from pathlib import Path

def verify_work_arena(elf):
    """Validate the explicit ARM11 NOLOAD arena; old milestone ELFs may omit it."""
    shoff=struct.unpack_from('<I',elf,32)[0]
    entsize,count,names=struct.unpack_from('<HHH',elf,46)
    if entsize!=40 or not count or names>=count or shoff+count*40>len(elf):
        raise ValueError('Invalid ELF section table')
    headers=[struct.unpack_from('<10I',elf,shoff+i*40) for i in range(count)]
    nh=headers[names]; strings=elf[nh[4]:nh[4]+nh[5]]
    if nh[4]+nh[5]>len(elf): raise ValueError('Invalid ELF section names')
    found=False
    for h in headers:
        name,typ,flags,address,offset,size,link,info,align,entry=h
        if name>=len(strings): raise ValueError('Invalid ELF section name')
        label=strings[name:].split(b'\0',1)[0]
        if label in (b'.m4_work',b'.ftp_work'):
            if found or typ!=8 or flags!=3 or address!=0x20000000 or not 0<size<=0x200000 or align<32 or size%32:
                raise ValueError('Invalid M4 NOLOAD arena')
            found=True
        elif flags&2 and address>=0x20000000:
            raise ValueError('Unaccounted FCRAM allocation')
    return found

def verify(path, elf_dir=None):
    data = Path(path).read_bytes()
    if len(data) < 512 or data[:4] != b"FIRM": raise ValueError("Bad FIRM header")
    entry11, entry9 = struct.unpack_from("<II", data, 8)
    if (entry9, entry11) != (0x08000040, 0x1ff89034): raise ValueError("Unexpected CPU entry")
    expected = [(0x08000040, 0, 0x08100000), (0x1ff89000, 1, 0x1ffffe00)]
    ranges, sections = [], []
    for i in range(4):
        off, address, size, method = struct.unpack_from("<IIII", data, 0x40+i*0x30)
        digest = data[0x50+i*0x30:0x70+i*0x30]
        if i >= 2:
            if off or address or size or method or any(digest): raise ValueError("Unexpected extra section")
            continue
        address0, method0, end = expected[i]
        if address != address0 or method != method0 or not size or size%512 or off%512 or off<512:
            raise ValueError("Invalid section layout")
        if off+size>len(data) or address+size>end: raise ValueError("Section out of bounds")
        if any(off < b and off+size > a for a,b in ranges): raise ValueError("Overlapping sections")
        if hashlib.sha256(data[off:off+size]).digest() != digest: raise ValueError("Section hash mismatch")
        ranges.append((off,off+size))
        sections.append({"address": hex(address), "size": size, "method": method, "offset": off})
    if max(b for a,b in ranges) != len(data): raise ValueError("Trailing bytes")
    if elf_dir:
        for idx,(cpu, entry, limit, hard) in enumerate((("arm9",entry9,0x080f0000,False),("arm11",entry11,0x1ffef000,True))):
            elf=Path(elf_dir,cpu+".elf").read_bytes()
            if len(elf)<52 or elf[:7] != b"\x7fELF\x01\x01\x01": raise ValueError("Not little-endian ELF32")
            machine=struct.unpack_from("<H",elf,18)[0]
            start, phoff = struct.unpack_from("<II",elf,24)
            flags=struct.unpack_from("<I",elf,36)[0]
            entsize, count=struct.unpack_from("<HH",elf,42)
            if machine!=40 or start!=entry or (flags>>24)!=5 or bool(flags&0x400)!=hard:
                raise ValueError("ELF CPU/entry/ABI mismatch")
            if entsize!=32 or not count or phoff+count*entsize>len(elf): raise ValueError("ELF program headers invalid")
            base=int(sections[idx]["address"],16)
            entry_found=False
            for n in range(count):
                typ, offset, vaddr, paddr, filesz, memsz, perm, align=struct.unpack_from("<8I",elf,phoff+n*entsize)
                if typ!=1: continue
                if vaddr<base or vaddr+memsz>limit or filesz>memsz or offset+filesz>len(elf) or paddr!=vaddr:
                    raise ValueError("ELF exceeds CPU RAM/heap reserve")
                foff=sections[idx]["offset"]+vaddr-base
                if filesz and (vaddr-base+filesz>sections[idx]["size"] or data[foff:foff+filesz]!=elf[offset:offset+filesz]):
                    raise ValueError("ELF bytes do not match FIRM")
                if vaddr<=entry<vaddr+filesz and perm&1: entry_found=True
            if not entry_found: raise ValueError("CPU entry not in executable ELF segment")
            if cpu=="arm11":
                arena=verify_work_arena(elf)
                if (Path(path).name=="firmftp.firm" or Path(path).name.startswith(("firmftp-m4","firmftp-m5"))) and not arena: raise ValueError("Missing M4 arena")
    return {"sections":sections,"arm9_entry":hex(entry9),"arm11_entry":hex(entry11),"sha256":hashlib.sha256(data).hexdigest(),"bytes":len(data)}
