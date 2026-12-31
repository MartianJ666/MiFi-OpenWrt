/* SPDX-License-Identifier: MIT
 * Private helpers used by the bundled IPv4 network.sh and procd.sh.
 * Restrict this to their queries. Do not manufacture shell code. */
static json_object *nz_field(json_object *o, const char *k) {
    json_object *v=NULL;
    if(o && json_object_is_type(o,json_type_object))
        json_object_object_get_ex(o,k,&v);
    return v;
}
static const char *nz_string(json_object *o,const char *k) {
    json_object *v=nz_field(o,k);
    return v?json_object_get_string(v):NULL;
}
static int nz_net_query(json_object *o, const char *name,const char *q) {
    json_object *array=nz_field(o,"interface");
    int n=0;
    if(!json_object_is_type(array,json_type_array)) return 1;
    for(size_t i=0;i<json_object_array_length(array);i++) {
        json_object *row=json_object_array_get_idx(array,i);
        const char *id=nz_string(row,"interface");
        if(!id||(*name&&strcmp(name,id)))continue;
        if (strstr(q,"ipv6")||strstr(q,"'::'"))continue;
        if (strstr(q,"inactive"))row=nz_field(row,"inactive");
        const char *table=NULL;
        if (strstr(q,"['ipv4-address']"))table="ipv4-address";
        else if (strstr(q,"['dns-server']"))table="dns-server";
        else if (strstr(q,"['dns-search']"))table="dns-search";
        else if (strstr(q,".route[") && strstr(q,"'0.0.0.0'"))table="route";
        if (!table) {
            if (q[0]!='.')return 1;
            json_object *v=nz_field(row,q+1);
            if(!v)return 1;
            if(json_object_is_type(v,json_type_boolean))printf("%d\n",json_object_get_boolean(v));
            else puts(json_object_get_string(v));
            return 0;
        }
        json_object *a=nz_field(row,table);
        if(!json_object_is_type(a,json_type_array))continue;
        for (size_t j=0;j<json_object_array_length(a);j++) {
            json_object *v=json_object_array_get_idx(a,j);
            const char *s=NULL,*mask=NULL;
            if(!strcmp(table,"route")) {
                const char *target=nz_string(v,"target");
                if(!target||strcmp(target,"0.0.0.0")||nz_field(v,"table"))continue;
                s=*name?nz_string(v,"nexthop"):id;
                if(s) { puts(s);return 0; }
                continue;
            } else if(!strcmp(table,"ipv4-address")) {
                s=nz_string(v,"address");
                if(strstr(q,"'mask'"))mask=nz_string(v,"mask");
            } else if(v) s=json_object_get_string(v);
            if(!s||!*s)continue;
            if(n++)putchar(' ');
            fputs(s,stdout);
            if(mask)printf("/%s",mask);
            if(strstr(q,"[0]"))break;
        }
    }
    if(n)putchar('\n');
    return !n;
}
static int nz_srv_query(json_object *o,const char *svc,const char *inst) {
    o=nz_field(o,svc);
    if(!o)return 3;
    o=nz_field(o,"instances");
    if(!json_object_is_type(o,json_type_object))return *inst?4:0;
    json_object_object_foreach(o,key,v) {
        if(*inst && strcmp(inst,"*") && strcmp(inst,key)) continue;
        puts(json_object_get_boolean(nz_field(v,"running"))?"true":"false");
    }
    return 0;
}
static int nz_query(int argc, char **argv) {
    if (argc!=4) return 2;
    json_object *root=json_object_from_fd(0);
    if(!root)return 2;
    int r=!strcmp(argv[1],"--nz-iface")?
        nz_net_query(root,argv[2],argv[3]):nz_srv_query(root,argv[2],argv[3]);
    json_object_put(root);
    return r;
}
