/* SPDX-License-Identifier: MIT
 * ASR1803 NOMMU. CDC carries framed SSH and fixed liveness replies.
 * No unauthenticated shell. The connected TCP pair only exists on loopback.
 */
#define _GNU_SOURCE
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/mount.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <sys/utsname.h>
#include <sys/sysinfo.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <net/if.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <time.h>
#include <signal.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <termios.h>
typedef unsigned char byte;
static int fd=-1,net=-1,child=-1,lg=-1;
static unsigned connects;
static struct utsname uts;
static void note(const char *s) {
    if(lg!=-1) {write(lg,s,strlen(s));write(lg,"\n",1);}
}
static void halt(const char *s) {
    note("NZ_INIT_FAIL");note(s);
    for(;;)sleep(3600);
}
static void mounts(const char *type,const char *where,unsigned long flags) {
    if(mount(type,where,type,flags,NULL))halt(type);
}
static void loopback(void) {
    int sock=socket(AF_INET,SOCK_DGRAM,0);
    struct ifreq req;
    memset(&req,0,sizeof(req));
    strcpy(req.ifr_name,"lo");
    struct sockaddr_in ip={.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    memcpy(&req.ifr_addr,&ip,sizeof(ip));
    if(sock<0||ioctl(sock,SIOCSIFADDR,&req)<0 || ioctl(sock,SIOCGIFFLAGS,&req)<0)halt("loopback address");
    req.ifr_flags|=IFF_UP;
    if(ioctl(sock,SIOCSIFFLAGS,&req)<0)halt("loopback up");
    close(sock);
}
static void reap(void) {
    int st,p;
    while((p=waitpid(-1,&st,WNOHANG))>0) {
        if(p==child)child=-1;
        if(WIFSIGNALED(st)){
            char msg[80];
            snprintf(msg,sizeof(msg),"NZ_CHILD pid=%d signal=%d",p,WTERMSIG(st));note(msg);
        }
    }
}
static void pause_ms(int n) {
    struct timespec tm={0,n*1000000L};
    nanosleep(&tm,NULL);
}
static void end_session(void) {
    if(net!=-1) {shutdown(net,SHUT_RDWR);close(net);net=-1;}
    reap();
    if(child>1) {
        for(int i=0;i<15 && child>1;i++){pause_ms(10);reap();}
        if(child>1)kill(child,SIGTERM);
        for(int i=0;i<10 && child>1;i++){pause_ms(10);reap();}
        if(child>1)kill(child,SIGKILL);
        reap();
    }
}
static void clo(int n){fcntl(n,F_SETFD,FD_CLOEXEC);}
static int launch(void) {
    struct sockaddr_in ip={.sin_family=AF_INET,.sin_addr.s_addr=htonl(INADDR_LOOPBACK)};
    socklen_t len=sizeof(ip);
    int one=1;
    volatile int ls=-1,c=-1,s=-1;
    if(child>1)return -1;
    ls=socket(AF_INET,SOCK_STREAM,0);
    if(ls<0||bind(ls,(struct sockaddr*)&ip,len)<0||getsockname(ls,(struct sockaddr*)&ip,&len)<0||listen(ls,1)<0)goto fail;
    c=socket(AF_INET,SOCK_STREAM,0);
    if(c<0||connect(c,(struct sockaddr*)&ip,len)<0)goto fail;
    s=accept(ls,NULL,NULL);
    close(ls);ls=-1;
    if(s<0)goto fail;
    struct sockaddr_in client,peer;
    len=sizeof(peer);
    if(getsockname(c,(struct sockaddr*)&client,&len)||getpeername(s,(struct sockaddr*)&peer,&len)||
        client.sin_port!=peer.sin_port||peer.sin_addr.s_addr!=htonl(INADDR_LOOPBACK))goto fail;
    setsockopt(c,IPPROTO_TCP,TCP_NODELAY,&one,sizeof(one));
    setsockopt(s,IPPROTO_TCP,TCP_NODELAY,&one,sizeof(one));
    clo(c);
    child=vfork();
    if(!child) {
        if(dup2(s,0)!=0||dup2(s,1)!=1||dup2(lg,2)!=2)_exit(125);
        close(s);
        char *const av[]={"dropbear","-i","-s","-r","/etc/dropbear/host","-K","20","-I","1800",NULL};
        char *const env[]={"PATH=/bin:/sbin:/usr/bin","HOME=/root","TMPDIR=/tmp","TERM=xterm","LC_ALL=C",NULL};
        execve("/bin/dropbear",av,env);
        _exit(126);
    }
    if(child<0)goto fail;
    close(s);
    fcntl(c,F_SETFL,O_NONBLOCK);
    net=c;
    ++connects;
    return 0;
fail:
    if(ls!=-1)close(ls);
    if(c!=-1)close(c);
    if(s!=-1)close(s);
    note("NZ_SSH no loopback pair");
    return -1;
}
static int sendall(int dest,const byte *p,int n) {
    for(int retry=0;n && retry<180;retry++) {
        int v=dest==fd?write(fd,p,n):send(dest,p,n,MSG_NOSIGNAL);
        if(v>0){n-=v;p+=v;continue;}
        if(v<0 && errno==EINTR)continue;
        if(v<0 && (errno==EAGAIN||errno==EWOULDBLOCK)){pause_ms(15);continue;}
        return -1;
    }
    return n?-1:0;
}
#define MAX_FRAME 2048
static int frame(byte type,const void *src,int n) {
    byte out[2*MAX_FRAME+4];
    int i=0;
    if(n<0||n>MAX_FRAME)return -1;
    out[i++]=0x7e;out[i++]=type;
    for(int j=0;j<n;j++){
        byte v=((const byte*)src)[j];
        if(v==0x7e||v==0x7d){out[i++]=0x7d;v^=0x20;}
        out[i++]=v;
    }
    out[i++]=0x7e;
    return sendall(fd,out,i);
}
static byte nonce[16];
static int ready;
static int command(byte *buf,int n) {
    if(buf[0]=='H' && n==17){
        end_session();
        byte resp[224];struct timespec tm;struct sysinfo m;
        if(clock_gettime(CLOCK_MONOTONIC,&tm)||sysinfo(&m))return -1;
        memcpy(nonce,buf+1,16);memcpy(resp,nonce,16);ready=1;
        int k=snprintf((char*)resp+16,sizeof(resp)-16,"NZ3 %s pid=%d uptime=%lu.%03lu free=%lu sessions=%u",
            uts.release,getpid(),(unsigned long)tm.tv_sec,(unsigned long)(tm.tv_nsec/1000000),
            (unsigned long)(m.freeram*m.mem_unit/1024),connects);
        if(k<0||k>=(int)sizeof(resp)-16)return -1;
        return frame('H',resp,16+k);
    }
    if(buf[0]=='O' && n==49 && ready && !memcmp(buf+1,nonce,16) && net<0) {
        ready=0;
        /* Mix supplemental host randomness. Never credit external data as entropy. */
        int rnd=open("/dev/urandom",O_WRONLY);
        if(rnd>=0){write(rnd,buf+17,32);close(rnd);}
        if(launch())return frame('E',"session",7);
        return frame('O',nonce,16);
    }
    if(buf[0]=='C' && n==1){ready=0;end_session();return frame('C',NULL,0);}
    if(buf[0]=='D' && n>1 && net>=0) {
        if(sendall(net,buf+1,n-1)){end_session();return frame('C',NULL,0);}
        return frame('A',NULL,0);
    }
    return 0;
}
static void service(void){
    struct termios term;
    if(tcgetattr(fd,&term))return;
    cfmakeraw(&term);
    term.c_cflag=CS8|CLOCAL|CREAD;
    cfsetispeed(&term,B115200);cfsetospeed(&term,B115200);
    term.c_cc[VMIN]=1;term.c_cc[VTIME]=0;
    if(tcsetattr(fd,TCSANOW,&term))return;
    int escaped=0,used=0,bad=1;
    byte in[MAX_FRAME],msg[MAX_FRAME+1];
    ready=0;
    for(;;){
        reap();
        struct pollfd p[2]={{fd,POLLIN,0},{net,POLLIN,0}};
        int rc=poll(p,2,400);
        if(rc<0){if(errno==EINTR)continue;break;}
        if(!rc)continue;
        if(p[0].revents&(POLLHUP|POLLERR|POLLNVAL))break;
        if(p[0].revents&POLLIN) {
            int n=read(fd,in,sizeof(in));
            if(n<0 && (errno==EINTR || errno==EAGAIN))continue;
            if(n<=0)break;
            for(int i=0;i<n;i++) {
                byte v=in[i];
                if(v==0x7e) {
                    if(!bad && !escaped && used && command(msg,used))return;
                    bad=used=escaped=0;continue;
                }
                if(bad)continue;
                if(escaped){v^=0x20;escaped=0;}
                else if(v==0x7d){escaped=1;continue;}
                if(used<(int)sizeof(msg))msg[used++]=v;else bad=1;
            }
        }
        if(net!=-1 && net==p[1].fd && p[1].revents){
            int k=read(net,in,sizeof(in));
            if(k<0 && (errno==EAGAIN||errno==EINTR))continue;
            if(k<=0){end_session();if(frame('C',NULL,0))break;}
            else if(frame('D',in,k))break;
        }
    }
}
int main(void) {
    int null=open("/dev/null",O_RDWR);
    if(null<0)for(;;)sleep(1);
    for(int k=0;k<3;k++)if(k!=null)dup2(null,k);
    if(null>2)close(null);
    lg=open("/dev/kmsg",O_WRONLY|O_CLOEXEC);
    if(lg<0 || getpid()!=1 || uname(&uts))halt("not init");
    umask(022);
    mounts("devtmpfs","/dev",MS_NOSUID);
    mounts("proc","/proc",MS_NOSUID|MS_NODEV|MS_NOEXEC);
    mounts("sysfs","/sys",MS_NOSUID|MS_NODEV|MS_NOEXEC);
    mkdir("/dev/pts",0755);
    mounts("devpts","/dev/pts",MS_NOSUID|MS_NOEXEC);
    sethostname("asr1803",7);
    loopback();
    note("NZ_SSH_READY pid=1");
    for(;;) {
        fd=open("/dev/ttyGS0",O_RDWR|O_NOCTTY|O_NONBLOCK|O_CLOEXEC);
        if(fd>=0) {
            service();end_session();close(fd);fd=-1;
        }
        reap();pause_ms(90);
    }
}
