"""Independent synthetic DISA/SAVE fixtures; no console saves or secrets."""
import hashlib
import struct
import subprocess
import unittest
from build import ROOT


def put(buffer, offset, fmt, *values):
    struct.pack_into('<'+fmt, buffer, offset, *values)


def hashes(data, block=512):
    return b''.join(hashlib.sha256(data[i:i+block].ljust(block,b'\0')).digest()
                    for i in range(0,len(data),block))


def partition(payload, *, external=False, alternate=False, realistic=False):
    shifts=(9,9,12,12) if realistic else (9,9,9,9)
    levels=[payload]
    for index in range(3,0,-1):
        levels.insert(0,hashes(levels[0],1<<shifts[index]))
    master=hashes(levels[0],1<<shifts[0])
    logical=bytearray()
    offsets=[]
    for index,level in enumerate(levels):
        alignment=8 if realistic and len(level)<4*(1<<shifts[index]) else 1<<shifts[index]
        logical.extend(b'\0'*(-len(logical)%alignment))
        offsets.append(len(logical))
        if index<3 or not external:
            logical.extend(level)
    logical.extend(b'\0'*(-len(logical)%512))
    bits=(len(logical)+511)//512
    selectors=bytearray(((bits+31)//32)*4)
    if alternate:
        for bit in range(bits):
            if bit%2:put(selectors,(bit//32)*4,'I',struct.unpack_from('<I',selectors,(bit//32)*4)[0]|(1<<(31-bit%32)))
    level1=bytearray(4)
    if alternate:put(level1,0,'I',0xffffffff)
    dpfs2=8
    dpfs3=(dpfs2+2*len(selectors)+511)&~511
    data=bytearray(dpfs3+2*len(logical))
    data[0:4]=level1
    data[4:8]=level1
    # The selected level-2 copy is copy1 when alternating; poison the other.
    data[dpfs2:dpfs2+len(selectors)]=selectors if not alternate else b'\xff'*len(selectors)
    data[dpfs2+len(selectors):dpfs2+2*len(selectors)]=selectors
    for i in range(0,len(logical),512):
        chosen=(i//512)%2 if alternate else 0
        for copy in range(2):
            begin=dpfs3+copy*len(logical)+i
            data[begin:begin+512]=logical[i:i+512] if copy==chosen else b'\xa5'*512
    external_offset=len(data)
    if external:data.extend(payload)
    desc=bytearray(0x10c+len(master))
    put(desc,0,'4sI',b'DIFI',0x10000)
    put(desc,8,'QQQQQQ',0x44,0x78,0xbc,0x50,0x10c,len(master))
    put(desc,0x38,'BBHQ',int(external),int(alternate),0,external_offset)
    put(desc,0x44,'4sII',b'IVFC',0x20000,len(master))
    for i,level in enumerate(levels):put(desc,0x54+24*i,'QQII',offsets[i],len(level),shifts[i],0)
    put(desc,0xb4,'II',0x78,0)
    put(desc,0xbc,'4sI',b'DPFS',0x10000)
    for i,(offset,size,shift) in enumerate(((0,4,0),(dpfs2,len(selectors),2),(dpfs3,len(logical),9))):
        put(desc,0xc4+i*24,'QQII',offset,size,shift,0)
    desc[0x10c:]=master
    return desc,data


def filesystem(config, *, two=False, fragmented=False):
    blocks=64 if two else 66
    fat_offset=0x90
    data_offset=0 if two else 0x400
    metadata=bytearray(0x600 if two else data_offset+blocks*512)
    data=bytearray(blocks*512) if two else metadata
    put(metadata,0,'4sIQQI',b'SAVE',0x40000,0x20,len(metadata)//512,512)
    put(metadata,0x24,'I',512)
    put(metadata,0x28,'QI',0x88,1)
    put(metadata,0x38,'QI',0x8c,1)
    put(metadata,0x48,'QI',fat_offset,blocks)
    put(metadata,0x58,'QI',data_offset,blocks)
    if two:
        directory_offset,file_offset=0x400,0x480
        put(metadata,0x68,'QI',directory_offset,1)
        put(metadata,0x78,'QI',file_offset,1)
    else:
        directory_offset,file_offset=data_offset,data_offset+512
        put(metadata,0x68,'III',0,1,2)
        put(metadata,0x78,'III',1,1,2)
        put(metadata,fat_offset+8,'II',0x80000000,0)
        put(metadata,fat_offset+16,'II',0x80000000,0)
    # Root directory entry 1 and one live file entry (also index1).
    put(metadata,directory_offset+40+28,'I',1)
    order=list(range(0 if two else 2,blocks))
    if fragmented:order=order[::2]+order[1::2]
    put(metadata,file_offset+48,'I16sIIIQ',1,b'config',0,0,order[0],len(config))
    for index,block in enumerate(order):
        data[data_offset+block*512:data_offset+(block+1)*512]=config[index*512:(index+1)*512]
        previous=order[index-1]+1 if index else 0x80000000
        following=order[index+1]+1 if index+1<len(order) else 0
        put(metadata,fat_offset+(block+1)*8,'II',previous,following)
    if not fragmented:
        first=order[0]+1
        put(metadata,fat_offset+first*8,'II',0x80000000,0x80000000)
        put(metadata,fat_offset+(first+1)*8,'II',0x80000000|first,order[-1]+1)
    return [metadata,data] if two else [metadata]


def archive(config, *, two=False, fragmented=False, external=False, alternate=False, realistic=False):
    payloads=filesystem(config,two=two,fragmented=fragmented)
    parts=[partition(p,external=external,alternate=alternate,realistic=realistic) for p in payloads]
    table=b''.join(bytes(d) for d,_ in parts)
    image=bytearray(0x200+len(table)*2)
    put(image,0x100,'4sII',b'DISA',0x40000,len(parts))
    put(image,0x110,'QQQ',0x200,0x200+len(table),len(table))
    image[0x168]=int(alternate)
    active=0x200 if alternate else 0x200+len(table)
    image[active:active+len(table)]=table
    image[0x16c:0x18c]=hashlib.sha256(table).digest()
    descriptor_offset=0
    for i,(descriptor,data) in enumerate(parts):
        put(image,0x128+i*16,'QQ',descriptor_offset,len(descriptor))
        put(image,0x148+i*16,'QQ',len(image),len(data))
        descriptor_offset+=len(descriptor)
        image.extend(data)
    return image


class SystemSave(unittest.TestCase):
    def run_parser(self,data,cancel=False):
        result=subprocess.check_output([str(ROOT/'build/host/test-system-save'),
                                        '--cancel' if cancel else '--extract'],input=data)
        code,_,output=result.partition(b'\n')
        return int(code),output

    def test_active_copies_fragmentation_and_partition_layouts(self):
        config=bytes((i*13+7)%256 for i in range(0x8000))
        for two in (False,True):
            for fragmented in (False,True):
                for external in (False,True):
                    for alternate in (False,True):
                        with self.subTest(two=two,fragmented=fragmented,external=external,alternate=alternate):
                            self.assertEqual(self.run_parser(archive(config,two=two,fragmented=fragmented,
                                                                    external=external,alternate=alternate)),(0,config))

    def test_mixed_hash_block_sizes_and_compact_offsets(self):
        config=b'X'*0x8000
        for two in (False,True):
            for external in (False,True):
                self.assertEqual(self.run_parser(archive(config,two=two,external=external,
                                                        realistic=True,alternate=True)),(0,config))

    def test_bounded_descriptor_mutations(self):
        import random
        rng=random.Random(17)
        original=archive(b'X'*0x8000,realistic=True)
        table=struct.unpack_from('<Q',original,0x118)[0]
        size=struct.unpack_from('<Q',original,0x120)[0]
        for _ in range(128):
            damaged=bytearray(original)
            offset=table+rng.randrange(size)
            damaged[offset]^=1<<rng.randrange(8)
            damaged[0x16c:0x18c]=hashlib.sha256(damaged[table:table+size]).digest()
            code,output=self.run_parser(damaged)
            self.assertEqual(output,b'' if code else b'X'*0x8000)

    def test_corruption_truncation_cancellation(self):
        original=archive(b'X'*0x8000)
        for size in (0,1,255,511,512,len(original)//2,len(original)-1):
            self.assertNotEqual(self.run_parser(original[:size])[0],0)
        self.assertEqual(self.run_parser(original,True),(402,b''))
        # Active descriptor corruption, master hash mismatch and live data block
        # corruption must be rejected (not repaired or read from stale copies).
        table=struct.unpack_from('<Q',original,0x118)[0]
        partition_offset=struct.unpack_from('<Q',original,0x148)[0]
        for offset in (0x168,table,table+0x10c,partition_offset+512+3584+0x800):
            damaged=bytearray(original);damaged[offset]^=0xff
            self.assertNotEqual(self.run_parser(damaged)[0],0)

    def test_bad_filesystem_with_valid_hash_tree(self):
        config=b'X'*0x8000
        for case in ('cycle','missing','size','extent','parent','table'):
            # Mutate filesystem, then regenerate all container hashes so this
            # tests filesystem validation rather than just hash rejection.
            payload=filesystem(config,fragmented=True)[0]
            if case=='cycle':put(payload,0x90+3*8+4,'I',3)
            elif case=='missing':payload[0x400+512+48+4]=ord('x')
            elif case=='size':put(payload,0x400+512+48+32,'Q',0x8001)
            elif case=='extent':put(payload,0x58,'Q',0xffffffffffffffff)
            elif case=='parent':put(payload,0x400+512+48,'I',2)
            else:put(payload,0x78,'I',0xffffffff)
            from unittest.mock import patch
            with patch(__name__+'.filesystem',return_value=[payload]):
                self.assertNotEqual(self.run_parser(archive(config))[0],0,case)
