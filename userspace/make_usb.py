from pathlib import Path
d=Path('/work/v54')
s=(d/'ssh-src/init.c').read_text()
s=s.replace('getpid()!=1 || uname','getppid()!=1 || uname').replace('not init','not supervised')
s=s.replace('NZ3 %s pid=%d uptime=','NZ4 %s bridge=%d uptime=')
a=s.index('    mounts("devtmpfs"')
b=s.index('    for(;;) {',a)
s=s[:a]+'    note("NZ_USBSSH_READY");\n'+s[b:]
s=s[:s.index('static void mounts(')]+s[s.index('static void reap('):]
assert s.count('int main(void) {')==1
s=s.replace('int main(void) {',(d/'owrt/src/ncm_listener.inc').read_text()+'\nint main(int argc,char **argv) {')
s=s.replace('    note("NZ_USBSSH_READY");','    if (argc==2 && !strcmp(argv[1],"--ncm")) return usb_tcp();\n    if (argc!=1) return 2;\n    note("NZ_USBSSH_READY");')
(d/'owrt/obj/usbssh.c').write_text(s)
