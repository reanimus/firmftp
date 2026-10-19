#!/usr/bin/env python3
"""Generate the sole compiled firmware profile from the public hash manifest."""
import json
from pathlib import Path

def generate(source,output):
    manifest=json.loads(Path(source).read_text())
    if manifest['schema']!=1 or len(manifest['profiles'])!=1:
        raise ValueError('Expected exactly one reviewed profile')
    p=manifest['profiles'][0]
    if p['id']!='ar6014-nwm-11264' or p['htc_protocol']!=2 or p['wmi_protocol']!=2 or p['mailbox_block_size']!=128:
        raise ValueError('Unsupported compiled protocol profile')
    fields={'vendor':'sdio_vendor','device':'sdio_device','chip_id':'chip_id','bmi_version':'bmi_version',
            'hi':'host_interest','ram_start':'ram_start','ram_end':'ram_end','helper_load':'helper_load',
            'helper_execute':'helper_execute','helper_parameter':'helper_parameter','main_load':'main_load',
            'dataset_load':'dataset_load'}
    lines=['/* Generated from config/firmware-profiles.json; no private blobs. */',
           'static const RadioProfile firmware_profile = {', '    .id="'+p['id']+'",',
           '    .bmi_type='+str(p['bmi_type'])+',']
    for name,key in fields.items(): lines.append('    .'+name+'=0x'+format(int(p[key],16),'x')+'u,')
    lines.append('    .blobs={')
    if [b['name'] for b in p['blobs']]!=['database.bin','main_type4.bin','stub_code.bin','stub_data.bin']:
        raise ValueError('Unexpected firmware order')
    for b in p['blobs']:
        raw=bytes.fromhex(b['sha256'])
        if len(raw)!=32 or not 0<b['size']<=43000: raise ValueError('Invalid firmware specification')
        lines.append('        {"'+b['name']+'",'+str(b['size'])+',{'+','.join('0x%02x'%v for v in raw)+'}},')
    lines+=['    }','};','']
    Path(output).parent.mkdir(parents=True,exist_ok=True)
    Path(output).write_text('\n'.join(lines))

if __name__=='__main__':
    root=Path(__file__).resolve().parents[1]
    generate(root/'config/firmware-profiles.json',root/'build/generated/firmware_profile.h')
