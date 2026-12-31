"""Source transformations for OpenWrt 24.10.8 on ARMv7-R NOMMU. Inputs stay unchanged."""
import re
def change(old,new):
    global s
    if s.count(old)!=1:raise RuntimeError((path,old,s.count(old)))
    s=s.replace(old,new)
def block(start,end,new):
    global s
    a=s.index(start)
    b=s.index(end,a+len(start))
    s=s[:a]+new+s[b:]
if path=='uci/libuci.c':
    change('#include <dlfcn.h>', '/* No dynamic plugins on bFLT. */')
if path.startswith('netifd/'):
    if 'in6addr_any' in s:
        s='#include <netinet/in.h>\nstatic const struct in6_addr nz_any = IN6ADDR_ANY_INIT;\n'+s.replace('in6addr_any','nz_any')
    if path=='netifd/main.c':
        block('\tif ((pid = fork()) < 0)','\tclose(pfds[1]);\n\tproc->uloop',r'''
    /* Build envp in the parent. No putenv or exit in a shared vfork child. */
    extern char **environ;
    int extra = 0, count = 0;
    while (env && env[extra]) extra++;
    while (environ[count]) count++;
    if (extra + count > 256) goto error;
    char *ev[257];
    for (int n=0; n<extra; n++) ev[n]=env[n];
    for (int n=0; n<=count; n++) ev[extra+n]=environ[n];
    pid = vfork();
    if (pid < 0) goto error;
    if (!pid) {
        if (proc->dir_fd >= 0 && fchdir(proc->dir_fd)) _exit(126);
        close(pfds[0]);
        for(int i=0;i<3;i++) if(dup2(pfds[1],i)<0) _exit(126);
        if (pfds[1]>2) close(pfds[1]);
        execve(argv[0],(char **)argv,ev);
        _exit(127);
    }
''')
    if path=='netifd/interface-event.c':
        block('\tchar *argv[3];','\n}\n\nstatic void\ncall_hotplug',r'''
    char *av[]={ hotplug_cmd_path, "iface", NULL };
    char a[64],b[128],c[128];
    char *env[10]={"PATH=/bin:/sbin:/usr/bin:/usr/sbin",a,b};
    int n=3;
    snprintf(a,sizeof(a),"ACTION=%s",eventnames[event]);
    snprintf(b,sizeof(b),"INTERFACE=%s",ifname);
    if (device) {snprintf(c,sizeof(c),"DEVICE=%s",device);env[n++]=c;}
    if (event==IFEV_UPDATE) {
        if (updated&IUF_ADDRESS) env[n++]="IFUPDATE_ADDRESSES=1";
        if (updated&IUF_ROUTE) env[n++]="IFUPDATE_ROUTES=1";
        if (updated&IUF_PREFIX) env[n++]="IFUPDATE_PREFIXES=1";
        if (updated&IUF_DATA) env[n++]="IFUPDATE_DATA=1";
    }
    env[n]=NULL;
    int pid=vfork();
    if (!pid) {execve(av[0],av,env);_exit(127);}
    if (pid<0) {task_complete(NULL,-1);return;}
    task.pid=pid;
    uloop_process_add(&task);
''')
if path.startswith('procd/'):
    if path=='procd/procd.c':
        change('return hotplug_run(optarg);','return usage(argv[0]);')
        change('procd_udebug_set_enabled(true);','/* Do not allocate shared udebug rings on NOMMU. */')
    if path=='procd/state.c':
        change('hotplug("/etc/hotplug.json");\n\t\tprocd_coldplug();','/* devtmpfs and devpts are mounted before the PID 1 exec. */\n\t\tprocd_state_next();')
        change('set_stdio("console");','set_stdio("null");')
    if path=='procd/service/instance.c':
        block('\tpid = fork();','\tP_DEBUG(2, "Started instance',r'''
    /* Build a complete exec vector in the parent. Managed services use
     * absolute executable paths. Reject unavailable sandbox features. */
    struct blobmsg_list_node *var;
    struct blob_attr *cur;
    int rem, argc=0, ec=0;
    char *av[96],*env[96];
    char strings[4096];
    size_t used=0;
    if (!in->command || in->has_jail || in->bundle || in->seccomp ||
        in->trace || !avl_is_empty(&in->limits.avl)) goto reject;
    blobmsg_for_each_attr(cur,in->command,rem) {
        if (argc>=95) goto reject;
        av[argc++]=blobmsg_data(cur);
    }
    av[argc]=NULL;
    if (!argc || av[0][0]!='/') goto reject;
    blobmsg_list_for_each(&in->env,var) {
        if (ec>=90) goto reject;
        int len=snprintf(strings+used,sizeof(strings)-used,"%s=%s",
            blobmsg_name(var->data),(char*)blobmsg_data(var->data));
        if (len<0 || (size_t)len>=sizeof(strings)-used) goto reject;
        env[ec++]=strings+used;
        used+=len+1;
    }
    env[ec++]="PATH=/bin:/sbin:/usr/bin:/usr/sbin";
    env[ec++]="TMPDIR=/tmp";env[ec++]="HOME=/";env[ec]=NULL;
    int null=open("/dev/null",O_RDWR|O_CLOEXEC);
    if (null<0) goto reject;
    pid=vfork();
    if (!pid) {
        closefd(opipe[0]);closefd(epipe[0]);
        if (dup2(null,0)<0 || dup2(opipe[1]<0?null:opipe[1],1)<0 ||
            dup2(epipe[1]<0?null:epipe[1],2)<0) _exit(126);
        closefd(opipe[1]);closefd(epipe[1]);closefd(null);
        if (in->nice && setpriority(PRIO_PROCESS,0,in->nice)) _exit(126);
        if (in->user || in->gr_gid || in->uid) {
            if (setgroups(0,NULL)) _exit(126);
            if (setgid(in->gr_gid?in->gr_gid:in->pw_gid)) _exit(126);
            if (setuid(in->uid)) _exit(126);
        }
        execve(av[0],av,env);
        _exit(127);
    }
    close(null);
    if (pid<0) {
reject:
        closefd(opipe[0]);closefd(opipe[1]);closefd(epipe[0]);closefd(epipe[1]);
        ULOG_ERR("Unable to launch NOMMU service %s::%s\n", in->srv->name,in->name);
        return;
    }
''')
    if path=='procd/inittab.c':
        block('\ta->proc.pid = fork();','\tif (a->proc.pid > 0)',r'''
    pid_t pid = vfork();
    if (!pid) {
        int fd=open("/dev/null",O_RDWR);
        if (fd<0) _exit(126);
        setsid();
        for (int i=0;i<3;i++) if (dup2(fd,i)<0) _exit(126);
        if (fd>2) close(fd);
        execv(a->argv[0],a->argv);
        _exit(127);
    }
    a->proc.pid=pid;
''')
    if path=='procd/hotplug-dispatch.c':
        block('\tpc->process.pid = fork();','\t} else if (pc->process.pid < 0)',r'''
    pid_t child=vfork();
    if (!child) {
        execve(exec_argv[0],exec_argv,pc->envp);
        _exit(127);
    }
    pc->process.pid=child;
    if (child>0) {
        /* parent */
''')
    if path=='procd/service/trigger.c':
        start=s.index('\tblobmsg_for_each_attr(cur, cmd->data, rem)\n\t\tn++;')
        end=s.index('\tif (n > 0)',start)
        build=s[start:end].replace('n++;','if (++n>96) {trigger_command_complete(q,t); return;}')
        s=s[:start]+s[end:]
        change('\tpid = fork();',build+'\tpid = vfork();')
        change('\texit(1);','\t_exit(1);')
    if path=='procd/system.c':
        change('switch (fork())','switch (vfork())')
        change('\t\texit(errno);','\t\t_exit(errno);')
    if path=='procd/rcS.c':
        change('pid = fork();','pid = vfork();')
        change('execlp(s->file, s->file, s->param, NULL);\n\texit(1);','execl(s->file, s->file, s->param, NULL);\n\t_exit(1);')
        change('\tdup2(pipefd[1], STDERR_FILENO);','\tdup2(pipefd[1], STDERR_FILENO);\n\tif(pipefd[1]>2)close(pipefd[1]);')
