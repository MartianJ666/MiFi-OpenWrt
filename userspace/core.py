"""Build OpenWrt's release-pinned services as static ARMv7-R bFLT programs."""
from pathlib import Path
import os,hashlib,subprocess as sp,shutil,sys,concurrent.futures,re,json
D=Path('/work/v54')
A=D/'owrt'
T=A/'out'
U=A/'upstream'
G=A/'generated'
S=A/'src'
W=A/'obj'
L=D/'apps-src/src'
R=A/'sysroot' if (A/'sysroot/lib/libc.a').exists() else D/'apps-work/sysroot'
assert os.getuid()!=0
os.chdir(A)
for p in (G,T,W):p.mkdir(exist_ok=True)
cc=['arm-linux-gnueabi-gcc','--sysroot='+str(R),'-isystem',str(R/'include')]
cflags='-mcpu=cortex-r5 -mfloat-abi=soft -marm -mword-relocations -Os -fno-pie -fno-pic -ffunction-sections -fdata-sections -fno-stack-protector -fno-unwind-tables -fno-asynchronous-unwind-tables -std=gnu11 -fno-strict-aliasing -Wall -Werror=implicit-function-declaration -Werror=incompatible-pointer-types'.split()
cflags+=['-ffile-prefix-map='+str(A)+'=.']
if os.environ.get('NZ_THUMB','1')=='1':
    cflags[cflags.index('-marm')]='-mthumb'
    cflags+=['-mno-unaligned-access']
if os.environ.get('NZ_LTO','1')=='1':
    cflags+=['-flto=auto','-fno-fat-lto-objects','-fno-reorder-blocks-and-partition']
includes=['-I'+str(x) for x in [G,U,U/'libnl-tiny/include',U/'ubus',U/'uci',U/'udebug',U/'json-c']]
defs=['-DUBUS_UNIX_SOCKET="/var/run/ubus/ubus.sock"','-DUBUS_MAX_MSGLEN=131072','-DUCI_PREFIX="/usr"','-DRUNSTATEDIR="/var/run"','-D_GNU_SOURCE']
def generate(p,s):
    if not p.is_file() or p.read_text()!=s:
        p.parent.mkdir(parents=True,exist_ok=True);p.write_text(s)
generate(G/'json_config.h','#define JSON_C_HAVE_INTTYPES_H 1\n')
header=(U/'json-c/json.h.cmakein').read_text().replace('@JSON_H_JSON_PATCH@','').replace('@JSON_H_JSON_POINTER@','#include "json_pointer.h"')
for target in ['json.h','json-c/json.h']:generate(G/target,header)
generate(G/'wrapcc','#!/bin/sh\nexec '+' '.join(cc)+' "$@"\n')
(G/'wrapcc').chmod(0o755)
generate(G/'ethtool-modes.h',sp.check_output(['sh',U/'netifd/make_ethtool_modes_h.sh',G/'wrapcc'],text=True))
generate(G/'uci_config.h','/* no debug */\n')
generate(G/'config.h', ''.join('#define HAVE_'+s+' 1\n' for s in
        'INTTYPES_H FTRUNCATE SNPRINTF VSNPRINTF SYS_TYPES_H SYS_STAT_H STDINT_H STDLIB_H STDARG_H STRING_H STRINGS_H STDBOOL_H UNISTD_H SYS_TIME_H SYS_PARAM_H SYS_RESOURCE_H SYSLOG_H VASPRINTF STRNCASECMP STRCASECMP STRDUP STRERROR STRERROR_R STRTOLL STRTOULL GETTIMEOFDAY DECL_INFINITY DECL_NAN DECL_ISNAN DECL_ISINF MATH_H FCNTL_H SYS_RANDOM_H'.split())+
        '#define SIZEOF_INT64_T 8\n#define SIZEOF_SSIZE_T 4\n#define HAVE_LIMITS_H 1\n#define SIZEOF_SIZE_T 4\n#define SIZEOF_INT 4\n#define SIZEOF_LONG 4\n#define SIZEOF_LONG_LONG 8\n#define STDC_HEADERS 1\n#define HAVE___BUILTIN_BSWAP32 1\n#define HAVE_GNU_STRERROR_R 1\n')
def sources(name,files):
    return [name+'/'+s+'.c' for s in files.split()]
def glob(name,pat,exclude=()):
    return sorted(str(p.relative_to(U)) for p in (U/name).glob(pat) if p.name not in exclude)
libraries=sources('json-c','arraylist debug json_c_version json_object json_object_iterator json_tokener json_util json_visit linkhash printbuf random_seed strerror_override json_pointer')+\
    glob('libnl-tiny','*.c')+sources('libubox','avl avl-cmp blob blobmsg uloop usock ustream ustream-fd vlist utils safe_list runqueue md5 kvlist ulog base64 udebug udebug-remote blobmsg_json json_script')+\
    glob('ubus','libubus*.c')+sources('uci','libuci file util delta parse blob')+sources('udebug','lib lib-pcap')
apps={'uci':['uci/cli.c'],'ubus':['ubus/cli.c'],'ubusd':glob('ubus','ubusd*.c'),'jshn':['libubox/jshn.c'],
      'netifd':glob('netifd','*.c',{'system-dummy.c'}),
      'procd':sources('procd','procd signal state hotplug-dispatch inittab rcS ubus system sysupgrade service/service service/instance service/validate service/trigger service/watch utils/utils watchdog'),
      'logd':sources('ubox','log/logd log/syslog'),'logread':sources('ubox','log/logread')}
commands=['uci','ubus','jshn','logread'] if os.environ.get('NZ_MULTICALL','1')=='1' else []
remap={apps[name][0]:name for name in commands}
def prepare(path):
    f=U/path
    flags=[]
    if path in remap:flags+=['-Dmain=entry_'+remap[path]]
    if path.startswith('json-c/'):flags+=['-DHAVE_CONFIG_H']
    if path=='libubox/jshn.c':
        flags+=['-iquote',str(f.parent)]
        raw=f.read_text()
        sig='int main(int argc, char **argv)\n{'
        assert raw.count(sig)==1
        f=G/'port'/path
        generate(f,raw.replace(sig,(S/'jshn_query.inc').read_text()+'\n'+sig+
            '\n\tif (argc>1 && (!strcmp(argv[1],"--nz-iface") || !strcmp(argv[1],"--nz-service"))) return nz_query(argc,argv);'))
    if path.startswith(('uci/','procd/','netifd/')):
        source=f.read_text()
        ports={'path':path,'s':source}
        exec((S/'nommu.py').read_text(),ports)
        if source!=ports['s']:
            flags+=['-iquote',str(f.parent)]
            f=G/'port'/path
            generate(f,ports['s'])
    return f,flags
def compile_obj(path):
    f,flags=prepare(path)
    obj=W/(path.replace('/','_')+'.o')
    cmd=cc+cflags+includes+defs+flags+['-frandom-seed='+path,'-c',str(f),'-o',str(obj)]
    recipe=hashlib.sha256(f.read_bytes()+repr(cmd).encode()+(S/'core.py').read_bytes()).hexdigest()
    check=obj.with_suffix('.stamp')
    if obj.exists() and check.exists() and check.read_text()==recipe:return obj
    proc=sp.run(cmd,stdout=sp.PIPE,stderr=sp.STDOUT,text=True)
    log=obj.with_suffix('.log')
    log.write_text(proc.stdout)
    if proc.returncode:
        rows=[v for v in proc.stdout.splitlines() if 'error:' in v or 'fatal ' in v]
        print('FAILED',path,'\n'.join(rows[:3] or proc.stdout.splitlines()[-4:])[:490])
        return None
    check.write_text(recipe)
    return obj
def link(name,objects,stack=98304):
    elf=W/(name+'.elf')
    command=cc+cflags+['-nostdlib','-static','-no-pie','-Wl,--gc-sections,--build-id=none,--emit-relocs,-T,'+str(L/'flat.ld'),R/'lib/crt1.o',R/'lib/crti.o','-Wl,--start-group']+objects+[R/'lib/libc.a',R/'lib/libm.a','-lgcc','-Wl,--end-group',R/'lib/crtn.o','-o',elf]
    proc=sp.run(command,text=True,stdout=sp.PIPE,stderr=sp.STDOUT)
    (W/(name+'-link.log')).write_text(proc.stdout)
    if proc.returncode:
        print('LINK FAILED',name,proc.stdout[-1300:]);return False
    proc=sp.run(['python3',L/'flat.py',elf,T/name,str(stack)],capture_output=True,text=True)
    if proc.returncode:
        print('FLAT FAILED',name,proc.stderr[-430:]);return False
    print('BUILT',name,(T/name).stat().st_size)
    return True
allfiles=libraries+sum(apps.values(),[])
with concurrent.futures.ThreadPoolExecutor(6) as ex:
    objects=dict(zip(allfiles,ex.map(compile_obj,allfiles)))
ok=True
print('compiled',sum(v is not None for v in objects.values()),'/',len(objects))
lib=[objects[p] for p in libraries if objects[p]]
archive=W/'owrt.a'
if archive.exists():archive.unlink()
sp.run(['arm-linux-gnueabi-gcc-ar','rcsD',str(archive),*lib],check=True)
for name,files in apps.items():
    if name in commands:continue
    if not all(objects[p] for p in files):ok=False;continue
    ok=link(name,[objects[f] for f in files]+[archive]) and ok
if not ok or not all(objects.values()):sys.exit(1)
if commands:
    decl='\n'.join('extern int entry_'+k+'(int,char**);' for k in commands)
    body='\n'.join('if (!strcmp(name,"'+k+'")) return entry_'+k+'(argc,argv);' for k in commands)
    source='#include <string.h>\n'+decl+'\nint main(int argc,char **argv){if(!argc)return 127; const char *p=strrchr(argv[0],47); const char *name=p?p+1:argv[0];\n'+body+'\nreturn 127;}\n'
    generate(G/'owcli.c',source)
    sp.run(cc+cflags+['-frandom-seed=owcli','-c',G/'owcli.c','-o',W/'owcli.o'],check=True)
    if not link('owcli',[W/'owcli.o']+[objects[f] for f in remap]+[archive],131072):sys.exit(1)
    for n in commands:
        # Flat binaries cannot dynamically link. The initramfs contains just
        # one copy plus four symlinks. Keep build-time aliases for verification.
        shutil.copyfile(T/'owcli',T/n)
        (T/(n+'.layout.json')).write_text(json.dumps(dict(alias='owcli',name=n))+'\n')
