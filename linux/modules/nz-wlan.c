// SPDX-License-Identifier: GPL-2.0-only
/* N10 AIC8800DW. Fixed boot-ROM SDIO interface for the owner's 8800DC_H_U02
 * normal Wi-Fi boot. No radio test, channel selection or user-selected writes. */
#include "nz-board.h"
#include <linux/firmware.h>
#include <linux/mmc/sdio_func.h>
#include <linux/mmc/sdio.h>
#include <linux/mmc/card.h>
#include <linux/mmc/host.h>
static int result=-EAGAIN;
static unsigned int seen,step,initial,final,ready,clock_hz,width,rca,blen[2],maxlen[2];
static u8 credits[2],pending[2];
#include <asm/unaligned.h>
#include <linux/slab.h>
static u32 chip,quirks,actual,fast,restored,limit,requested,post_status;
static int use_clock(struct mmc_host *h,u32 hz)
{
	if(!h->ops || !h->ops->set_ios ||
	   (hz!=400000 && hz!=13000000) || h->ios.power_mode!=MMC_POWER_ON ||
	   (h->ios.bus_width!=MMC_BUS_WIDTH_4 && h->ios.bus_width!=MMC_BUS_WIDTH_1))
		return -EINVAL;
	h->ios.clock=hz;
	h->ops->set_ios(h,&h->ios);
	usleep_range(1100,1700);
	return h->actual_clock==hz?0:-EIO;
}
static unsigned has_blocks,from_pending;
static u16 rxlen,rxid,rxsize;
static u8 kind,available;
static int tx,rx,passes;
static u32 sub_id,rom_reads,offset,checks,blocks,bstatus,consumed;
static u32 stage_id,word_count,mask_count,start_sent,start_ack,run_status,boot_word,last_addr,last_op,last_word,credits_after;
static const struct firmware *firmware;
static const char path[]="aic8800DC/n10-normal.bin";
#define FW_LENGTH 32768
#define PATCH_START 0x00180000
#define PATCH_BYTES 27400
#define PATCH_TBL PATCH_BYTES
#define LDPC (PATCH_TBL+640)
#define AGC (LDPC+1340)
#define GAIN (AGC+2048)
#define POWER (GAIN+384)
static u8 *wire;
static u8 rx_func,avail1,avail2,fail_sleep[2],fail_credit[2],switched;
static u32 via1,via2,version[6],max_sta,max_vif,confirmed;
static int fetch_reply(struct sdio_func *f, unsigned int attempts)
{
	struct sdio_func *a=f->card->sdio_func[0], *b=f->card->sdio_func[1];
	unsigned int i;
	int r;
	rx_func=0;
	for(i=0;i<attempts;i++){
		avail2=sdio_readb(b,0x12,&r);
		if(r)return r;
		avail1=sdio_readb(a,0x12,&r);
		if(r)return r;
		if(avail1 || avail2)break;
		if(i<8)udelay(45);
		else usleep_range(1000,1500);
	}
	if(!avail1 && !avail2){
		fail_sleep[0]=sdio_readb(a,5,&r);
		fail_sleep[1]=sdio_readb(b,5,&r);
		fail_credit[0]=sdio_readb(a,10,&r);
		fail_credit[1]=sdio_readb(b,10,&r);
		return -ETIMEDOUT;
	}
	if(avail1+avail2!=1)return -EMSGSIZE;
	rx_func=avail1?1:2;
	available=1;
	step=10;
	memset(wire,0,512);
	r=sdio_readsb(avail1?a:b,wire,8,512);
	if(r)return r;
	if(avail1)via1++;
	else via2++;
	rx++;
	rxlen=get_unaligned_le16(wire)&0xfff;
	rxid=get_unaligned_le16(wire+4);
	rxsize=get_unaligned_le16(wire+10);
	kind=wire[2];
	last_word=get_unaligned_le32(wire+16);
	step=11;
	if((kind&127)!=0x11 || rxlen>508 || rxlen<12+rxsize)return -EBADMSG;
	return 0;
}
static int read_version(struct sdio_func *a)
{
	int i,r;
	if(!start_ack || stage_id<12 || a->num!=1)return -EINVAL;
	last_addr=0;last_op=4;available=0;
	if(sdio_readb(a,0x12,&r) || r)return r?r:-EBUSY;
	memset(wire,0,512);
	wire[0]=12;wire[2]=0x11;wire[8]=4;wire[12]=100;
	step=14;
	r=sdio_writesb(a,7,wire,512);
	if(r)return r;
	tx++;
	step=15;
	r=fetch_reply(a,500);
	if(r)return r;
	step=16;
	if(rxid!=5 || rxsize<27 || rxsize>32)return -EPROTO;
	for(i=0;i<6;i++){
		u32 val=get_unaligned_le32(wire+16+i*4);
		if(confirmed && version[i]!=val)return -EILSEQ;
		version[i]=val;
	}
	max_sta=get_unaligned_le16(wire+40);max_vif=wire[42];
	if(!version[0] || version[0]==~0u || !max_sta || !max_vif)return -EPROTO;
	confirmed++;
	return 0;
}
/* N10_HASH_CODE */
static const volatile u32 wanted[8]={0xca182eba,0x70981511,0x322f13b8,0x678bcae7,0xb131eea3,0x3bdf7577,0xdb9a325b,0xc6ad42f7};
static int verified(void)
{
	u32 h[]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
	u32 i,tmp[64],end[16]={[0]=0x80,[15]=__builtin_bswap32(FW_LENGTH*8)};
	if(!firmware || !firmware->data || firmware->size!=FW_LENGTH || ((u32)firmware->data&3))
		return -EINVAL;
	for(i=0;i<FW_LENGTH;i+=64)sha256_transform(h,firmware->data+i,tmp);
	sha256_transform(h,(const u8*)end,tmp);
	for(i=0;i<8;i++)if(h[i]!=wanted[i])return -EBADMSG;
	return 0;
}
static u32 item(u32 n){return get_unaligned_le32(firmware->data+n);}
static int exchange(struct sdio_func *b,u16 op,u32 addr,u32 arg,u32 val,const u8 *data,u32 *answer)
{
	int r;
	u32 plen,size;
	last_addr=addr;last_op=op;last_word=0;
	switch(op){
	case 0x400: plen=4;break;
	case 0x402: plen=8;break;
	case 0x40b: plen=1032;break;
	case 0x411: plen=12;break;
	case 0x40d: if(addr!=0x120000 || arg!=5 || stage_id!=11 || start_sent)return -EINVAL;
		plen=8;break;
	default:return -EINVAL;
	}
	size=plen>500?1536:512;
	available=0;
	memset(wire,0,1536);
	put_unaligned_le16(12+plen,wire);
	wire[2]=0x11;
	put_unaligned_le16(op,wire+8);
	put_unaligned_le16(1,wire+10);
	put_unaligned_le16(100,wire+12);
	put_unaligned_le16(plen,wire+14);
	put_unaligned_le32(addr,wire+16);
	if(plen>4)put_unaligned_le32(arg,wire+20);
	if(op==0x40b){
		if(!data || !arg || arg>1024 || (arg&3) ||
		   data<firmware->data || data>firmware->data+FW_LENGTH-arg)return -EINVAL;
		memcpy(wire+24,data,arg);
	}
	if(op==0x411)put_unaligned_le32(val,wire+24);
	step=8;
	if(sdio_readb(b,0x12,&r) || r)return r?r:-EBUSY;
	r=sdio_writesb(b,7,wire,size);
	if(r)return r;
	tx++;
	if(op==0x40d)start_sent=1;
	step=9;
	r=fetch_reply(b,op==0x40d?1000:250);
	if(r)return r;
	if(rxid!=op+1)return -EBADMSG;
	if(rx_func==1 && !switched)switched=tx;
	if(op==0x40b){
		bstatus=last_word;
		if(rxsize!=4 || bstatus)return -EIO;
		blocks++;
	}else if(op==0x40d){
		run_status=last_word;
		if(rxsize!=4)return -EBADMSG;
		start_ack=1;
	}else{
		if(rxsize!=8 || last_word!=addr)return -EBADMSG;
		if(op==0x400){
			*answer=get_unaligned_le32(wire+20);
			rom_reads++;
		}else if(op==0x402)word_count++;
		else mask_count++;
	}
	return 0;
}
static int read_at(struct sdio_func *f,u32 a,u32 *v)
{
	return exchange(f,0x400,a,0,0,NULL,v);
}
static int write_at(struct sdio_func *f,u32 a,u32 v)
{
	return exchange(f,0x402,a,v,0,NULL,NULL);
}
static int send_blob(struct sdio_func *b,u32 start,u32 pos,u32 bytes,u32 stride)
{
	u32 val,n,delta[3],i;
	int r;
	for(offset=0;offset<bytes;offset+=n){
		n=min_t(u32,stride,bytes-offset);
		r=exchange(b,0x40b,start+offset,n,0,firmware->data+pos+offset,NULL);
		if(r)return r;
		delta[0]=0;delta[1]=(n/2)&~3u;delta[2]=n-4;
		for(i=0;i<3;i++){
			r=read_at(b,start+offset+delta[i],&val);
			if(r)return r;
			step=12;
			if(val!=item(pos+offset+delta[i]))return -EILSEQ;
			checks++;
		}
		consumed+=n;
	}
	return 0;
}
static int normal_boot(struct sdio_func *b)
{
	static const u32 ids[][2]={
		{0x40500000,0x0bc78818},{0x20,0x88180002},{0x40500148,4},
		{0x10164,0x11019c},{0x1016c,0x120980},{0x10170,0x120180},
		{0x10174,0x120000},{0x10178,0x120ebc},
	};
	static const u32 hdr[][2]={
		{0x40500010,4},{0x40500010,6},
		{0x40030000,0x36da4},{0x11e800,0xe7fe4070},
		{0x40030084,0x11e800},{0x40030080,1},{0x4010001c,0}
	};
	static const u32 pmic[]={0x216c,0x2138,0x213c,0x2144,0x21bc,0x2118,
		0x2104,0x210c,0x2170,0x2190,0x21cc,0x10a0,0x1038,0x1094,0x21d0,0x1000,0x1028};
	u32 i,v,p,mask,addr;
	int r;
	stage_id=1;
	for(i=0;i<ARRAY_SIZE(ids);i++){
		r=read_at(b,ids[i][0],&v);
		if(r)return r;
		if(!i)chip=v;
		if(i==1)sub_id=v;
		if(v!=ids[i][1])return -ENODEV;
	}
	for(i=0;i<64;i++){
		addr=item(PATCH_TBL+128+8*i);
		if((addr&3) || !((addr>=0x110054 && addr<=0x110f80) || addr==0x11148c ||
			addr==0x187c80 || addr==0x187c84 || (addr>=0x40030000 && addr<=0x40030084) ||
			addr==0x4010001c))return -EINVAL;
	}
	if(item(PATCH_TBL)!=0x187c00)return -EINVAL;
	stage_id=2;
	for(i=0;i<ARRAY_SIZE(hdr);i++){
		r=write_at(b,hdr[i][0],hdr[i][1]);
		if(r)return r;
	}
	stage_id=3;
	for(i=0;i<ARRAY_SIZE(pmic);i++){
		p=POWER+i*12;
		addr=item(p);mask=item(p+4);v=item(p+8);
		if(addr!=0x70000000+pmic[i] || (v&~mask))return -EINVAL;
		if(addr==0x70001000){
			if(mask!=0x500001 || v!=0x100000)return -EINVAL;
			mask|=0x8100;v|=0x8100;
		}
		r=exchange(b,0x411,addr,mask,v,NULL,NULL);if(r)return r;
	}
	stage_id=4;
	r=send_blob(b,0x180000,0,PATCH_BYTES,1024);if(r)return r;
	stage_id=5;
	for(i=0;i<3;i++){
		r=write_at(b,0x120ebc+4*i,0);if(r)return r;
	}
	/* Stock S09 0x3ff54, U02 Wi-Fi settings pair as selected by S08. */
	r=write_at(b,0x1102c0,0x01011e01);if(r)return r;
	stage_id=6;
	r=send_blob(b,0x120980,LDPC,1340,512);if(r)return r;
	stage_id=7;
	r=send_blob(b,0x120180,AGC,2048,512);if(r)return r;
	stage_id=8;
	r=send_blob(b,0x120000,GAIN,384,512);if(r)return r;
	stage_id=9;
	r=send_blob(b,0x187c00,PATCH_TBL,128,512);if(r)return r;
	stage_id=10;
	for(i=0;i<64;i++){
		p=PATCH_TBL+128+i*8;
		r=write_at(b,item(p),item(p+4));if(r)return r;
	}
	r=read_at(b,0x120000,&boot_word);
	if(r || boot_word!=item(GAIN))return r?r:-EILSEQ;
	if(blocks!=36 || checks!=108 || consumed!=31300 || word_count!=75 || mask_count!=17)
		return -EPROTO;
	stage_id=11;
	r=exchange(b,0x40d,0x120000,5,0,NULL,NULL);
	if(r)return r;
	stage_id=12;
	msleep(80);
	r=read_version(b->card->sdio_func[0]);if(r)return r;
	stage_id=13;
	msleep(220);
	r=read_version(b->card->sdio_func[0]);if(r)return r;
	stage_id=14;
	return 0;
}
static int patch_body(struct sdio_func *b)
{
	int r;
	wire=kzalloc(1536,GFP_KERNEL);if(!wire)return -ENOMEM;
	r=normal_boot(b);
	kfree(wire);wire=NULL;
	return r;
}
/* See vendor sdhci-asr.c asr_set_tx_timing_cfg. Only ever change bit
 * 30 while the card clock is stopped. No changes to rail, speed or pads. */
static u32 rx_cfg,tx_cfg,tx_used,tx_end,regs,raw;
static u8 cccr_if,after_if,mode,host_mode,sleep_state,phase;
static int width_back,cleanup;
static unsigned trials;
static int set_hold(void __iomem *sd,u32 value)
{
	u16 c=readw(sd+0x2c);
	if ((readl(sd+0x24)&7) || (c&7)!=7 || readb(sd+0x29)!=11 ||
	    ((value^readl(sd+0x11c))&~BIT(30))) return -EBUSY;
	writew(c&~4,sd+0x2c);
	udelay(5);
	if (readw(sd+0x2c)&4) {
		writew(c,sd+0x2c);
		return -EIO;
	}
	writel(value,sd+0x11c);
	udelay(5);
	writew(c,sd+0x2c);
	usleep_range(1100,1600);
	return readl(sd+0x11c)==value && readw(sd+0x2c)==c?0:-EIO;
}
static int run_lanes(struct sdio_func *a,struct sdio_func *b)
{
	void __iomem *sd=ioremap(0xd4280800,0x200);
	int e=0,r=0;
	bool changed=false;
	if(!sd)return -ENOMEM;
	rx_cfg=readl(sd+0x118);tx_cfg=readl(sd+0x11c);
	regs=readl(sd+0x28);
	if ((readl(sd+0x24)&7) || readl(sd+0xfc)!=0x20000 ||
	    readl(sd+0x40)!=0x25fc0080 || (regs&0xff02)!=0x0b02 ||
	    readw(sd+0x2c)!=0x0807 || tx_cfg==0xffffffff) {e=-ENODEV;goto out;}
	cccr_if=sdio_f0_readb(a,SDIO_CCCR_IF,&e);
	if(e || (cccr_if&3)!=2){if(!e)e=-EINVAL;goto out;}
	phase=sdio_f0_readb(a,SDIO_CCCR_SPEED,&e);
	if(e)goto out;
	sleep_state=sdio_readb(a,5,&e);
	if(e)goto out;
	mode=sdio_f0_readb(a,SDIO_CCCR_IF,&e);
	host_mode=readb(sd+0x28);
	if(e || (mode&3)!=2 || (host_mode&2)!=(mode&2)) {
		if(!e)e=-EIO;
		goto undo;
	}
	if (!(tx_cfg&BIT(30))){
		changed=true;
		e=set_hold(sd,tx_cfg|BIT(30));
		if(e)goto undo;
	}
	tx_used=readl(sd+0x11c);
	a->card->quirks=quirks|MMC_QUIRK_BROKEN_BYTE_MODE_512;
	e=patch_body(b);
	if(!e){credits_after=sdio_readb(a,10,&r);if(r)e=r;}
	a->card->quirks=quirks;
	raw=readl(sd+0x24);
undo:
	if(changed) r=set_hold(sd,tx_cfg);

	width_back=a->card->host->ios.bus_width;
	tx_end=readl(sd+0x11c);
	after_if=sdio_f0_readb(a,SDIO_CCCR_IF,&cleanup);
	if (!cleanup && (after_if!=cccr_if || width_back!=width ||
	     readl(sd+0x28)!=regs || tx_end!=tx_cfg || r))cleanup=-EIO;
	if(cleanup)e=cleanup;
out:
	iounmap(sd);
	return e;
}
static int measure_funcs(struct sdio_func *a,struct sdio_func *b)
{
	struct sdio_func *f[2]={a,b};
	int i,e=0,z;
	bool started[2]={false,false},intr[2]={false,false};
	sdio_claim_host(a);
	step=1;
	actual=a->card->host->actual_clock;
	has_blocks=a->card->cccr.multi_block;
	quirks=a->card->quirks;
	if(!has_blocks){e=-EOPNOTSUPP;goto out;}
	z=sdio_f0_readb(a,SDIO_CCCR_IF,&e);
	if(e || (z&3)!=(width==MMC_BUS_WIDTH_4?2:0)){
		e=e?e:-EIO;
		goto out;
	}
	initial=sdio_f0_readb(a,SDIO_CCCR_IOEx,&e);
	if(e)
		goto out;
	if(initial&6){
		e=-EBUSY;
		goto out;
	}
	for(i=0;i<2;i++){
		step=2+i;
		if(f[i]->cur_blksize!=512){
			e=sdio_set_block_size(f[i],512);
			if(e)goto undo;
		}
		blen[i]=f[i]->cur_blksize;
		started[i]=true;
		e=sdio_enable_func(f[i]);
		if(e)goto undo;
	}
	step=4;
	ready=sdio_f0_readb(a,SDIO_CCCR_IORx,&e);
	if(e || (ready&6)!=6){
		e=e?e:-EIO;
		goto undo;
	}
	step=5;
	limit=a->card->cis.max_dtr;
	if(limit<13000000 || actual!=400000 || a->card->host->ios.clock!=400000){
		e=-ERANGE;
		goto undo;
	}
	requested=13000000;
	e=use_clock(a->card->host,requested);
	fast=a->card->host->actual_clock;
	if(e)goto undo;
	for(i=0;i<2;i++){
		pending[i]=sdio_readb(f[i],0x12,&e);
		if(e)goto undo;
		if((i==0 && pending[i]) || pending[i]>1){e=-EBUSY;goto undo;}
	}
	step=6;
	for(i=1;i>=0;i--){
		sdio_writeb(f[i],1,0xb,&e);
		if(e)goto undo;
		sdio_writeb(f[i],1,0x11,&e);
		if(e)goto undo;
	}
	step=7;
	for(i=0;i<2;i++){
		intr[i]=true;
		sdio_writeb(f[i],7,4,&e);
		if(e)goto undo;
	}
	msleep(5);
	credits[0]=sdio_readb(a,10,&e);
	if(e)goto undo;
	e=run_lanes(a,b);
undo:
	if(requested){
		z=use_clock(a->card->host,400000);
		restored=a->card->host->actual_clock;
		if(z && !e)e=z;
		if(!z)post_status=sdio_readb(b,0x12,&z);
		if(z && !e)e=z;
	}
	for(i=1;i>=0;i--){
		if(intr[i]){
			sdio_writeb(f[i],0,4,&z);
			if(z&&!e)e=z;
		}
	}
	for(i=1;i>=0;i--){
		if(started[i]){
			z=sdio_disable_func(f[i]);
			if(z && !e)e=z;
		}
	}
	final=sdio_f0_readb(a,SDIO_CCCR_IOEx,&z);
	if(z && !e)e=z;
	if(final!=initial && !e)e=-EIO;
	if(!e){step=13;passes++;}
out:
	sdio_release_host(a);
	return e;
}
static int bind_func(struct sdio_func *f,const struct sdio_device_id *id)
{
	struct mmc_card *card=f->card;
	struct sdio_func *a=card->sdio_func[0],*b=card->sdio_func[1];
	if(!a || !b || card->sdio_funcs!=2 || a->card!=b->card || a->num!=1 ||
	   b->num!=2 || a->class!=7 || b->class!=7 || a->vendor!=0xc8a1 ||
	   b->vendor!=0xc8a1 || a->device!=0xc08d || b->device!=0xc18d ||
	   !mmc_dev(card->host) || strcmp(dev_name(mmc_dev(card->host)),"d4280800.mmc"))
		return -ENODEV;
	maxlen[0]=a->max_blksize;maxlen[1]=b->max_blksize;
	rca=card->rca;
	clock_hz=card->host->ios.clock;
	width=card->host->ios.bus_width;
	if(maxlen[0]<512 || maxlen[1]<512 || !clock_hz || clock_hz>400000 ||
	   (width!=MMC_BUS_WIDTH_1 && width!=MMC_BUS_WIDTH_4))
		return -EINVAL;
	if(f==a && seen==0){
		seen=1;
		return 0;
	}
	if(f!=b || seen!=1)
		return -ENODEV;
	seen=3;
	result=request_firmware(&firmware,path,&b->dev);
	if(!result){
		result=verified();
		if(!result)result=measure_funcs(a,b);
		release_firmware(firmware);
		firmware=NULL;
	}
	return 0;
}
static void unbind_func(struct sdio_func *f){}
static const struct sdio_device_id n10_ids[]={
	{ SDIO_DEVICE(0xc8a1,0xc08d) },{ SDIO_DEVICE(0xc8a1,0xc18d) },{}
};
static struct sdio_driver observe_driver={
	.name="n10-fmac",.id_table=n10_ids,.probe=bind_func,.remove=unbind_func,
};
static ssize_t n10_fmac_store(struct device *dev,struct device_attribute *attr,const char *buf,size_t len)
{
	int r;
	if (len!=6 || memcmp(buf,"check\n",len))return -EINVAL;
	mutex_lock(&n10_lock);
	if(trials)r=-EALREADY;
	else{
		trials++;
		result=-ENODEV;
		r=sdio_register_driver(&observe_driver);
		if(!r){
			sdio_unregister_driver(&observe_driver);
			r=result;
		}else result=r;
	}
	mutex_unlock(&n10_lock);
	return r?r:len;
}
static ssize_t n10_fmac_show(struct device *dev,struct device_attribute *attr,char *buf)
{
	int n;
	mutex_lock(&n10_lock);
	n=sysfs_emit(buf,"result=%d step=%u seen=%u rca=%04x clock=%u width=%u max=%u,%u block=%u,%u initial=%02x ready=%02x final=%02x credits=%02x pending=%02x,%02x\n",result,step,seen,rca,clock_hz,width,maxlen[0],maxlen[1],blen[0],blen[1],initial,ready,final,credits[0],pending[0],pending[1]);
	n+=sysfs_emit_at(buf,n,"limit=%u request=%u running=%u restored=%u pending_after=%02x\n",limit,requested,fast,restored,post_status);
	n+=sysfs_emit_at(buf,n,"actual=%u blocks=%u prev=%08x pending_reply=%u\n",actual,has_blocks,quirks,from_pending);
	n+=sysfs_emit_at(buf,n,"tx=%d rx=%d available=%02x length=%u type=%02x msg=%04x bytes=%u count=%d id=%08x rev=%u h=%u bt=%u\n",tx,rx,available,rxlen,kind,rxid,rxsize,passes,chip,(chip>>16)&63,((chip>>16)&192)==192,(chip>>26)&1);
	n+=sysfs_emit_at(buf,n,"reads=%u sub=%08x revision=%u speed=%02x sleep=%02x host=%08x,%02x rx_cfg=%08x tx_cfg=%08x,%08x,%08x back=%d cleanup=%d state=%08x\n",rom_reads,sub_id,sub_id&255,phase,sleep_state,regs,host_mode,rx_cfg,tx_cfg,tx_used,tx_end,width_back,cleanup,raw);
	n+=sysfs_emit_at(buf,n,"offset=%u blocks_written=%u consumed=%u checked=%u reply=%08x\n",offset,blocks,consumed,checks,bstatus);
	n+=sysfs_emit_at(buf,n,"stage=%u op=%04x addr=%08x first=%08x writes=%u masks=%u sent=%u ack=%u boot=%08x credits_after=%02x\n",stage_id,last_op,last_addr,last_word,word_count,mask_count,start_sent,start_ack,run_status,credits_after);
	n+=sysfs_emit_at(buf,n,"rx_fn=%u avail=%02x,%02x via=%u,%u first_f1=%u sleep_fail=%02x,%02x credits_fail=%02x,%02x\n",rx_func,avail1,avail2,via1,via2,switched,fail_sleep[0],fail_sleep[1],fail_credit[0],fail_credit[1]);
	n+=sysfs_emit_at(buf,n,"version=%08x mac=%08x,%08x phy=%08x,%08x features=%08x stations=%u vifs=%u confirmed=%u\n",version[0],version[1],version[2],version[3],version[4],version[5],max_sta,max_vif,confirmed);
	mutex_unlock(&n10_lock);
	return n;
}
static DEVICE_ATTR_RW(n10_fmac);
static struct attribute *chip_attrs[]={&dev_attr_n10_fmac.attr,NULL};
NZ_DRIVER(chip,"N10 AIC SDIO fixed normal-mode firmware startup");
