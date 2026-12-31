"""Build experimental, full-function roData sharing variants apart from the verified image."""
from pathlib import Path
import os,subprocess as sp,sys,shutil
D=Path('/work/v54')
B=D/'owrt'
S=B/'src'
R=D/'owrt-lean'
variant=sys.argv[1]
groups={'six':['ubusd','logd'],'seven':['ubusd','logd','procd'],'eight':['ubusd','logd','procd','netifd'],'split':[],'paired':['ubusd','logd']}
thumb=variant.startswith('t')
mode=variant.removesuffix('oz').removeprefix('t')
groups['base']=[]
primary=['uci','ubus','jshn','logread']+groups[mode]
secondary={'split':['ubusd','logd','procd','netifd'],'paired':['procd','netifd']}.get(mode,[])
commands=primary+secondary
A=R/('app-'+variant)
A.mkdir(exist_ok=True)
T=A/'out'
K=A/'kbuild'
for d in [T,K,A/'obj',A/'src']:d.mkdir(exist_ok=True)
for key in ['sysroot','small','upstream','release']:
    dest=A/key
    source=(R/'tlib' if thumb and key in ('sysroot','small') else B)/key
    if not dest.exists():dest.symlink_to(source)
    assert dest.resolve()==source.resolve()
for key in ['nommu.py','jshn_query.inc','aic-prepare.sh','board-status.sh','board-enable.sh','usb.sh','rcboot.sh']:
    shutil.copyfile(S/key,A/'src'/key)
for key in ['owinit','usbssh','kernel.config']:
    shutil.copyfile((A/'small' if thumb and key in ('owinit','usbssh') else B/'out')/key,T/key)
shutil.copyfile(B/'out/kernel.config',K/'.config')
def edit(data,key,val):
    assert data.count(key)==1,key
    return data.replace(key,val)
source=edit((S/'core.py').read_text(),"A=D/'owrt'","A=Path("+repr(str(A))+")")
source=edit(source,"commands=['uci','ubus','jshn','logread']","commands="+repr(commands))
source=edit(source,'remap={apps[name][0]:name for name in commands}',"""remap={dict(ubusd='ubus/ubusd_main.c',netifd='netifd/main.c').get(name,apps[name][0]):name for name in commands}""")
source=edit(source,'[objects[f] for f in remap]','[objects[f] for name in commands for f in apps[name]]')
source=edit(source,'    flags=[]',"""    flags=[]
    if path in apps['ubusd']:
        flags+=['-D'+n+'=nz_ubusd_'+n for n in ('ubus_subscribe','ubus_unsubscribe','ubus_parse_msg','b')]
    if path in apps['procd']:
        flags+=['-D'+n+'=nz_procd_'+n for n in ('prioritynames','facilitynames')]
    if path in apps['logd']:
        flags+=['-D'+n+'=nz_logd_'+n for n in ('prioritynames','facilitynames','debug')]""")
source=edit(source,"proc.stdout[-1300:]","proc.stdout[-4500:]")
if variant.endswith('oz'):source=edit(source,' -Os ',' -Oz ')
if thumb:source=edit(source,'-Wl,--gc-sections,','-Wl,--pic-veneer,--gc-sections,')
if secondary:
    linkblock=source[source.index('if commands:\n'):]
    # Compile each entry once. Emit one dispatcher per independent ELF.
    source=source[:source.index('if commands:\n')]
    source+='commands='+repr(primary)+'\n'+linkblock
    source+='\ncommands='+repr(secondary)+'\n'+linkblock.replace("owcli","owdaemon").replace("131072","98304")
(A/'src/core.py').write_text(source)
sp.run(['python3','-B','-u',A/'src/core.py'],check=True)
linklog=(A/'obj/owcli-link.log').read_text()
if 'type-mismatch' in linklog or 'multiple definition' in linklog:raise ValueError('multicall symbol conflict')
root=edit((S/'rootfs.py').read_text(),"A=D/'owrt'","A=Path("+repr(str(A))+")")
root=edit(root,"if multicall and pkg in ('ubus','uci','jshn','logread'):",'if multicall and pkg in '+repr(primary)+':')
if secondary:
    other=(A/'obj/owdaemon-link.log').read_text()
    if 'type-mismatch' in other or 'multiple definition' in other:raise ValueError('daemon conflict')
    root=edit(root,"if multicall:add('bin/owcli',T/'owcli')","if multicall:add('bin/owcli',T/'owcli');add('bin/owdaemon',T/'owdaemon')")
    root=edit(root,'    else:add(name,T/pkg)',"""    elif multicall and pkg in """+repr(secondary)+""":
        assert (T/pkg).read_bytes()==(T/'owdaemon').read_bytes()
        link(name,'bin/owdaemon')
    else:add(name,T/pkg)""")
(A/'src/rootfs.py').write_text(root)
sp.run(['python3','-B','-u',A/'src/rootfs.py'],check=True)
