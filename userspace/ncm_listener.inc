/* SPDX-License-Identifier: MIT
 * One OpenSSH login at a time over the local, point-to-point NCM link.
 * Use the same dropbear inetd build and paired keys as the ACM transport. */
static int usb_tcp(void)
{
    struct sockaddr_in ip={ .sin_family=AF_INET,
        .sin_addr.s_addr=htonl(0xc0a8b401u), .sin_port=htons(22) };
    int one=1;
    int srv=socket(AF_INET,SOCK_STREAM|SOCK_CLOEXEC,0);
    if (srv<0 || setsockopt(srv,SOL_SOCKET,SO_BINDTODEVICE,"usb0",5) ||
        setsockopt(srv,SOL_SOCKET,SO_REUSEADDR,&one,sizeof(one)) ||
        bind(srv,(struct sockaddr*)&ip,sizeof(ip)) || listen(srv,1)) {
        note("NZ_TCP_BIND_FAIL");
        return 1;
    }
    note("NZ_TCP_READY usb0");
    for (;;) {
        struct sockaddr_in addr;
        socklen_t n=sizeof(addr);
        int s=accept(srv,(struct sockaddr*)&addr,&n);
        if(s<0) {
            if(errno==EINTR||errno==ECONNABORTED)continue;
            return 1;
        }
        if(n!=sizeof(addr) || addr.sin_family!=AF_INET ||
           addr.sin_addr.s_addr!=htonl(0xc0a8b402u)) {
            close(s); continue;
        }
        setsockopt(s,IPPROTO_TCP,TCP_NODELAY,&one,sizeof(one));
        char *const av[]={"dropbear","-i","-s","-r","/etc/dropbear/host","-K","20","-I","600",NULL};
        char *const env[]={"PATH=/bin:/sbin:/usr/bin:/usr/sbin","HOME=/root","TMPDIR=/tmp","TERM=xterm","LC_ALL=C",NULL};
        int pid=vfork();
        if(!pid) {
            if (dup2(s,0)!=0 || dup2(s,1)!=1 || dup2(lg,2)!=2) _exit(125);
            close(s);
            execve("/bin/dropbear",av,env);
            _exit(126);
        }
        close(s);
        if(pid<0)return 1;
        while(waitpid(pid,NULL,0)<0 && errno==EINTR){}
    }
}
