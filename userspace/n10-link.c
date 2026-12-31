// SPDX-License-Identifier: MIT
/* A single-use response for the direct N10 WLAN test. No filesystem serving,
 * external resources, request logging, shell calls, DNS or forwarding. */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

static const char page[] =
"<!doctype html><html lang=zh-CN><meta charset=utf-8>"
"<meta name=viewport content='width=device-width, initial-scale=1'>"
"<title>MiFi-OpenWrt</title>"
"<style>body{margin:0 auto;max-width:32rem;padding:12vh 1.5rem;background:#10212a;color:#ecf4f1;"
"font:17px/1.6 system-ui,sans-serif}small{color:#9bccc6;letter-spacing:.08em}"
"h1{font-size:1.8rem;margin:.6em 0}b{color:#64e4bc}p{color:#cadbdc}"
"a{display:inline-block;padding:.6rem 1rem;background:#64e4bc;color:#10212a;text-decoration:none;"
"font-weight:600;border-radius:8px}</style>"
"<small>MiFi-OpenWrt &nbsp; / &nbsp; ASR1803</small><h1>手机已连到实验板</h1>"
"<b>2.4 GHz · WPA2 · 本地连接</b><p>这张页面由板上的 OpenWrt 直接发送。测试网络没有外网。</p>"
"<a href=/ok>确认已收到页面</a></html>";
static const char ok[] =
"<!doctype html><html lang=zh-CN><meta charset=utf-8>"
"<meta name=viewport content='width=device-width, initial-scale=1'>"
"<title>MiFi-OpenWrt</title><body style='margin:12vh 1.5rem;background:#10212a;color:#ecf4f1;"
"font:17px/1.6 system-ui,sans-serif'><h1 style='color:#64e4bc'>双向通信成功</h1>"
"<p>实验板已收到确认。现在可以断开这个临时 Wi-Fi。</p></html>";

static int sendall(int s, const char *p, size_t n)
{
    while (n) {
        ssize_t sent=send(s,p,n,MSG_NOSIGNAL);
        if (sent<0 && errno==EINTR)continue;
        if (sent<=0)return -1;
        p+=sent;n-=(size_t)sent;
    }
    return 0;
}
static int reply(int s,int viewed)
{
    char req[1024],hdr[512];
    struct timeval tv={.tv_sec=3};
    if (setsockopt(s,SOL_SOCKET,SO_RCVTIMEO,&tv,sizeof(tv)) ||
        setsockopt(s,SOL_SOCKET,SO_SNDTIMEO,&tv,sizeof(tv)))return 0;
    size_t used=0;
    do{
        ssize_t n=recv(s,req+used,sizeof(req)-1-used,0);
        if(n<1)return 0;
        used+=n;req[used]=0;
    }while(!strstr(req,"\r\n\r\n") && used<sizeof(req)-1);
    const int landing=!strncmp(req,"GET / HTTP/1.",13);
    const int finish=viewed && !strncmp(req,"GET /ok HTTP/1.",15);
    if(!landing && !finish)return 0;
    const char *body=finish?ok:page;
    int size=snprintf(hdr,sizeof(hdr),
        "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\n"
        "Content-Security-Policy: default-src 'none'; style-src 'unsafe-inline'; frame-ancestors 'none'\r\n"
        "Cache-Control: no-store\r\nConnection: close\r\nContent-Length: %u\r\n\r\n",(unsigned)strlen(body));
    if (size<=0 || size>=(int)sizeof(hdr) || sendall(s,hdr,(size_t)size) || sendall(s,body,strlen(body)))return 0;
    return finish?2:1;
}
static int mark(int n)
{
    FILE *f=fopen("/tmp/n10-ap/http.next","w");
    if(!f)return 1;
    int bad=fprintf(f,"%d\n",n)<0;
    if(fclose(f) || bad || rename("/tmp/n10-ap/http.next","/tmp/n10-ap/http.state")){
        unlink("/tmp/n10-ap/http.next");
        return 1;
    }
    return 0;
}
int main(void)
{
    int fd=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP),one=1,viewed=0;
    struct sockaddr_in local={.sin_family=AF_INET,.sin_port=htons(80),.sin_addr.s_addr=htonl(0xc0a8b501)};
    if(fd<0 || setsockopt(fd,SOL_SOCKET,SO_BINDTODEVICE,"wlan0",sizeof("wlan0")) ||
       setsockopt(fd,SOL_SOCKET,SO_REUSEADDR,&one,sizeof(one)) ||
       bind(fd,(void *)&local,sizeof(local)) || listen(fd,2) || mark(0))return 1;
    struct pollfd p={.fd=fd,.events=POLLIN};
    struct timespec now;
    if(clock_gettime(CLOCK_MONOTONIC,&now))return 1;
    const time_t end=now.tv_sec+960;
    for (unsigned i=0;i<80;i++) {
        struct sockaddr_in peer;
        socklen_t len=sizeof(peer);
        if(clock_gettime(CLOCK_MONOTONIC,&now) || now.tv_sec>=end)break;
        int ret=poll(&p,1,(int)(end-now.tv_sec)*1000);
        if (ret<=0)break;
        int s=accept(fd,(void *)&peer,&len);
        if(s<0)break;
        if (len==sizeof(peer) && peer.sin_family==AF_INET && peer.sin_addr.s_addr==htonl(0xc0a8b502)) {
            int state=reply(s,viewed);
            if(state>viewed && !mark(state))viewed=state;
        }
        close(s);
        if (viewed==2)break;
    }
    close(fd);
    return 0;
}
