#!/usr/bin/env python3
"""Convert a statically linked ARM EABI image with --emit-relocs to bFLT v4.
Limited to the link script and flags in this experiment. Reject unfamiliar relocs.
"""
import struct, sys, subprocess, json, collections
from pathlib import Path
def tool(name,*args):
    return subprocess.check_output(['arm-linux-gnueabi-'+name,*args],text=True)
def convert(elf,out,stack):
    names={w[2]:int(w[0],16) for line in tool('nm',elf).splitlines() if len(w:=line.split())==3}
    start,data,ed,end,g,ge=[names[k] for k in ('_start','__d','__ed','__end','__got','__egot')]
    if not (32<=start<data<=ed<=end<0xffffff and data%32==0 and 16384<=stack<=1024*1024):
        raise ValueError((start,data,ed,end,stack))
    raw=elf.with_suffix('.raw')
    tool('objcopy','-O','binary',elf,raw)
    image=bytearray(raw.read_bytes())
    if len(image)!=ed:raise ValueError(('orphan section',len(image),ed))
    counts=collections.Counter()
    rel=set(range(g,ge,4))
    for line in tool('readelf','-Wr',elf).splitlines():
        a=line.split()
        if len(a)<3 or not a[2].startswith('R_ARM_'):continue
        kind=a[2][6:]
        counts[kind]+=1
        if kind in ('NONE','V4BX','PC24','CALL','JUMP24','THM_CALL','THM_JUMP24','THM_JUMP19',
                    'THM_JUMP11','REL32','PREL31','GOT_BREL','GOTOFF32','BASE_PREL','PLT32',
                    'GOT_PREL','TARGET2'):continue
        if kind not in ('ABS32','TARGET1'):raise ValueError('unsupported: '+line)
        rel.add(int(a[0],16))
    fix=[]
    for offset in sorted(rel):
        if offset%4 or offset+4>ed: raise ValueError(('bad pointer location',hex(offset)))
        ptr,=struct.unpack_from('<I',image,offset)
        if not ptr:continue
        if not 0<ptr<=end:raise ValueError(('non-relative pointer',hex(offset),hex(ptr),hex(end)))
        struct.pack_into('>I',image,offset,ptr)
        fix.append(offset)
    header=struct.pack('>4s15I',b'bFLT',4,64+start,64+data,64+ed,64+end,stack,64+ed,len(fix),1,0,*([0]*5))
    out.write_bytes(header+image+struct.pack('>%dI'%len(fix),*fix))
    result=dict(name=out.name,bytes=out.stat().st_size,stack=stack,entry=start+64,text=data,data=ed-data,
                bss=end-ed,fixups=len(fix),types=counts)
    out.with_suffix('.layout.json').write_text(json.dumps(result,indent=2)+'\n')
    print(result)
if __name__=='__main__':convert(Path(sys.argv[1]),Path(sys.argv[2]),int(sys.argv[3]))
