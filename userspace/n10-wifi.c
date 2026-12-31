// SPDX-License-Identifier: MIT
/* N10H nl80211 check. Restrict to the local wlan0. No names, addresses or
 * frame contents are printed. Receive-only check on 2.4 GHz channels 1/6/11. */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <sys/socket.h>
#include <poll.h>
#include <linux/netlink.h>
#include <linux/genetlink.h>
#include <linux/nl80211.h>
#ifndef SOL_NETLINK
#define SOL_NETLINK 270
#endif
#define HDR (NLMSG_HDRLEN+GENL_HDRLEN)
#define DATA(a) ((unsigned char *)(a)+NLA_HDRLEN)
#define LEN(a) ((int)(a)->nla_len-NLA_HDRLEN)
#define VALID(a,l) ((l)>=(int)NLA_HDRLEN && (a)->nla_len>=NLA_HDRLEN && (a)->nla_len<=(l))
#define STEP(a,l) do { int sz=NLA_ALIGN((a)->nla_len); (l)-=sz; (a)=(void *)((char *)(a)+sz); } while(0)
static uint32_t msg[256],resp[4096];
static int fd, family, group, seq, event, valid_if;
static uint32_t idx;
static unsigned recent, covered;
static const uint32_t test_freq[]={2412,2437,2462};

static void die(const char *s)
{
	fprintf(stderr, "n10-wifi: %s errno=%d\n",s,errno);
	exit(1);
}
static struct nlattr *find(void *data,int len,int key)
{
	struct nlattr *a=data;
	while(VALID(a,len)){
		if((a->nla_type & NLA_TYPE_MASK)==key)return a;
		STEP(a,len);
	}
	return NULL;
}
static unsigned num(struct nlattr *a)
{
	uint32_t n=0;
	if(a && (LEN(a)==2 || LEN(a)==4))memcpy(&n,DATA(a),LEN(a));
	return n;
}
static int named(struct nlattr *a,const char *s)
{
	return a && (size_t)LEN(a)==strlen(s)+1 && !memcmp(DATA(a),s,LEN(a));
}
static struct nlmsghdr *start(int type,int cmd,int flags)
{
	struct nlmsghdr *h=(void *)msg;
	memset(msg,0,sizeof(msg));
	h->nlmsg_len=HDR;
	h->nlmsg_type=type;
	h->nlmsg_flags=NLM_F_REQUEST|flags;
	h->nlmsg_seq=++seq;
	struct genlmsghdr *g=NLMSG_DATA(h);
	g->cmd=cmd;
	g->version=1;
	return h;
}
static struct nlattr *put(int type,const void *p,int n)
{
	struct nlmsghdr *h=(void *)msg;
	int len=NLA_HDRLEN+n;
	if(h->nlmsg_len+NLA_ALIGN(len)>sizeof(msg))die("request overflow");
	struct nlattr *a=(void *)((char *)h+h->nlmsg_len);
	a->nla_type=type;
	a->nla_len=len;
	if(n)memcpy(DATA(a),p,n);
	h->nlmsg_len+=NLA_ALIGN(len);
	return a;
}
static void ctrl(void *data,int len)
{
	family=num(find(data,len,CTRL_ATTR_FAMILY_ID));
	struct nlattr *groups=find(data,len,CTRL_ATTR_MCAST_GROUPS);
	if(!groups)return;
	int n=LEN(groups);
	struct nlattr *g=(void *)DATA(groups);
	while(VALID(g,n)){
		if(named(find(DATA(g),LEN(g),CTRL_ATTR_MCAST_GRP_NAME),"scan"))
			group=num(find(DATA(g),LEN(g),CTRL_ATTR_MCAST_GRP_ID));
		STEP(g,n);
	}
}
static void count(struct nlattr *bss)
{
	if(!bss)return;
	struct nlattr *age=find(DATA(bss),LEN(bss),NL80211_BSS_SEEN_MS_AGO);
	unsigned f=num(find(DATA(bss),LEN(bss),NL80211_BSS_FREQUENCY));
	if(!age || LEN(age)!=4 || num(age)>4000)return;
	for(int i=0;i<3;i++)
		if(f==test_freq[i]){recent++;covered|=1u<<i;}
}
static void transact(struct nlmsghdr *h,int wait_event)
{
	struct sockaddr_nl peer={.nl_family=AF_NETLINK};
	struct pollfd pfd={.fd=fd,.events=POLLIN};
	int done=0;
	if(sendto(fd,h,h->nlmsg_len,0,(void *)&peer,sizeof(peer))!=(int)h->nlmsg_len)die("send");
	for(int turn=0;turn<128;turn++){
		if(poll(&pfd,1,12500)<=0)die("reply timeout");
		socklen_t plen=sizeof(peer);
		int n=recvfrom(fd,resp,sizeof(resp),MSG_TRUNC,(void *)&peer,&plen);
		if(n<=0 || n>(int)sizeof(resp) || peer.nl_pid!=0)die("reply size/source");
		for(struct nlmsghdr *r=(void *)resp;NLMSG_OK(r,n);r=NLMSG_NEXT(r,n)){
			if(r->nlmsg_type==NLMSG_ERROR){
				if(r->nlmsg_seq!=h->nlmsg_seq)continue;
				if(r->nlmsg_len<NLMSG_LENGTH(sizeof(struct nlmsgerr)))die("short error");
				struct nlmsgerr *e=NLMSG_DATA(r);
				if(e->error){errno=-e->error;die("kernel response");}
				done=1;
				continue;
			}
			if(r->nlmsg_type==NLMSG_DONE && r->nlmsg_seq==h->nlmsg_seq){
				if(r->nlmsg_flags&NLM_F_DUMP_INTR)die("dump interrupted");
				done=1;continue;
			}
			if(r->nlmsg_type!=h->nlmsg_type || r->nlmsg_len<HDR)continue;
			struct genlmsghdr *g=NLMSG_DATA(r);
			void *data=(unsigned char *)r+HDR;
			int l=r->nlmsg_len-HDR;
			if(r->nlmsg_type==GENL_ID_CTRL){
				if(r->nlmsg_seq==h->nlmsg_seq)ctrl(data,l);
				continue;
			}
			if(num(find(data,l,NL80211_ATTR_IFINDEX))!=idx)continue;
			if(!r->nlmsg_seq && wait_event){
				if(g->cmd==NL80211_CMD_SCAN_ABORTED)die("scan aborted");
				if(g->cmd==NL80211_CMD_NEW_SCAN_RESULTS)event=1;
			}else if(r->nlmsg_seq==h->nlmsg_seq){
				if(g->cmd==NL80211_CMD_NEW_INTERFACE &&
				   named(find(data,l,NL80211_ATTR_IFNAME),"wlan0") &&
				   num(find(data,l,NL80211_ATTR_IFTYPE))==NL80211_IFTYPE_STATION)valid_if=1;
				if(g->cmd==NL80211_CMD_NEW_SCAN_RESULTS)count(find(data,l,NL80211_ATTR_BSS));
			}
		}
		if(done && (!wait_event || event))return;
	}
	die("response count");
}
int main(int argc,char **argv)
{
	if(argc!=2 || (strcmp(argv[1],"status") && strcmp(argv[1],"receive")))return 2;
	FILE *f=fopen("/sys/class/net/wlan0/ifindex","r");
	if(!f || fscanf(f,"%u",&idx)!=1 || !idx)die("interface");
	fclose(f);
	fd=socket(AF_NETLINK,SOCK_RAW,NETLINK_GENERIC);
	struct sockaddr_nl addr={.nl_family=AF_NETLINK};
	if(fd<0 || bind(fd,(void *)&addr,sizeof(addr)))die("bind");
	struct nlmsghdr *h=start(GENL_ID_CTRL,CTRL_CMD_GETFAMILY,NLM_F_ACK);
	put(CTRL_ATTR_FAMILY_NAME,"nl80211",sizeof("nl80211"));
	transact(h,0);
	if(family<GENL_MIN_ID || !group)die("family");
	h=start(family,NL80211_CMD_GET_INTERFACE,NLM_F_ACK);
	put(NL80211_ATTR_IFINDEX,&idx,4);
	transact(h,0);
	if(!valid_if)die("wlan0 station required");
	printf("N10_IF wlan0 index=%u station=1 family=%d group=%d\n",idx,family,group);
	if(!strcmp(argv[1],"status"))return 0;
	if(setsockopt(fd,SOL_NETLINK,NETLINK_ADD_MEMBERSHIP,&group,sizeof(group)))die("subscribe");
	/* Deliberately omit NL80211_ATTR_SCAN_SSIDS. No wildcard probe either. */
	h=start(family,NL80211_CMD_TRIGGER_SCAN,NLM_F_ACK);
	put(NL80211_ATTR_IFINDEX,&idx,4);
	struct nlattr *freq=put(NL80211_ATTR_SCAN_FREQUENCIES|NLA_F_NESTED,NULL,0);
	for(int i=0;i<3;i++)put(i+1,&test_freq[i],4);
	freq->nla_len=(unsigned char *)h+h->nlmsg_len-(unsigned char *)freq;
	transact(h,1);
	h=start(family,NL80211_CMD_GET_SCAN,NLM_F_DUMP);
	put(NL80211_ATTR_IFINDEX,&idx,4);
	transact(h,0);
	printf("N10_RX completed=%d fresh=%u channel_mask=%u\n",event,recent,covered);
	close(fd);
	return 0;
}
