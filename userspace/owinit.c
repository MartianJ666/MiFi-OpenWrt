/* SPDX-License-Identifier: MIT
 * Early setup for the ASR1803 R5 initramfs. The PID 1 execs OpenWrt procd.
 * The board's USB serial console is a separate supervised process. */
#define _GNU_SOURCE
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <netinet/in.h>
#include <net/if.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <signal.h>
#include <stdio.h>
#include <errno.h>
static int logfd;
static void report(const char *s) {
    if(logfd<0) return;
    write(logfd,s,strlen(s));
    write(logfd,"\n",1);
}
static void failed(const char *s) {
    report("NZ_EARLY_FAIL");
    report(s);
    for (;;) sleep(600);
}
static void fs(const char *name,const char* path,unsigned long flags) {
    if(mount(name,path,name,flags,0) && errno!=EBUSY)failed(path);
}
static void loopback(void) {
    int s=socket(AF_INET,SOCK_DGRAM,0);
    struct ifreq ifr;
    struct sockaddr_in ip={.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    memset(&ifr,0,sizeof(ifr));
    strcpy(ifr.ifr_name,"lo");
    memcpy(&ifr.ifr_addr,&ip,sizeof(ip));
    if(s<0||ioctl(s,SIOCSIFADDR,&ifr)<0 || ioctl(s,SIOCGIFFLAGS,&ifr)<0)failed("lo addr");
    ifr.ifr_flags|=IFF_UP;
    if(ioctl(s,SIOCSIFFLAGS,&ifr)<0)failed("lo up");
    close(s);
}
int main(void) {
    int null=open("/dev/null",O_RDWR);
    if (null<0 || getpid()!=1) return 1;
    for(int i=0;i<3;i++) if(null!=i)dup2(null,i);
    if(null>2)close(null);
    logfd=open("/dev/kmsg",O_WRONLY|O_CLOEXEC);
    report("NZ_EARLY");
    fs("devtmpfs","/dev",MS_NOSUID);
    mkdir("/dev/pts",0755);
    fs("devpts","/dev/pts",MS_NOSUID|MS_NOEXEC);
    fs("proc","/proc",MS_NOSUID|MS_NODEV|MS_NOEXEC);
    fs("sysfs","/sys",MS_NOSUID|MS_NODEV|MS_NOEXEC);
    sethostname("asr1803",7);
    loopback();
    umask(022);
    report("NZ_PROCD_EXEC");
    char *av[]={"/sbin/procd","-d","3",NULL};
    char *ev[]={"PATH=/bin:/sbin:/usr/bin:/usr/sbin","HOME=/root","USER=root","TMPDIR=/tmp","TERM=xterm","LC_ALL=C",NULL};
    execve(av[0],av,ev);
    failed("exec procd");
    return 1;
}
