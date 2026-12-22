/* SPDX-License-Identifier: GPL-2.0-only
 * H1 1S, 10 mohm. Estimate usable charge to the board's shutdown point.
 * Never use corrected voltage to decide shutdown. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <stdio.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <errno.h>
#include <string.h>
#define CELL_CUTOFF_UV 3320000
#define USABLE_UAH 1096857
#define SNAPSHOT "/run/g2-soc"
#define CHECKPOINT "/userdata/.g2-soc-v2"
#define RESISTANCE_MOHM 191
struct meter {
    double q;
    pid_t writer;
    int last_ua, pct, full, saved, reserve, initialized;
    int64_t last, tail, publish, save, low;
};
static int64_t meter_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (int64_t)t.tv_sec*1000+t.tv_nsec/1000000;
}
static int clip(int v,int lo,int hi){return v<lo?lo:v>hi?hi:v;}
/* Use the same load reference across readings. */
static int meter_mv(int uv,int ua){
    return (uv + (-clip(ua,-800000,800000)-260000)*RESISTANCE_MOHM/1000 + 500)/1000;
}
static double meter_curve(int mv){
    static const int points[][2]={
        {3309,0},{3334,1},{3350,2},{3363,3},{3383,5},
        {3403,7},{3430,10},{3465,15},{3491,20},{3513,25},
        {3531,30},{3549,35},{3565,40},{3584,45},{3605,50},
        {3631,55},{3665,60},{3703,65},{3747,70},{3794,75},
        {3843,80},{3895,85},{3951,90},{4011,95},{4054,98},
        {4120,100}
    };
    if(mv<=points[0][0])return 0;
    for(unsigned j=1;j<sizeof points/sizeof *points;j++){
        const int *p=points[j-1],*n=points[j];
        if(mv<=n[0])return p[1]+(double)(mv-p[0])*(n[1]-p[1])/(n[0]-p[0]);
    }
    return 100;
}
static bool meter_valid(int uv,int ua){
    return uv>=2800000 && uv<=4350000 && ua>-3000000 && ua<3000000;
}
static void meter_begin(struct meter *m,int64_t now,int uv,int ua,int persisted,int full){
    int est=(int)(meter_curve(meter_mv(uv,ua))*USABLE_UAH/100);
    bool resume=persisted>=0 && persisted<=USABLE_UAH &&
        abs(persisted-est)<USABLE_UAH/4;
    if(resume && full && uv>=4100000)persisted=USABLE_UAH;
    *m=(struct meter){.initialized=1,.q=resume?persisted:est,.last=now,.last_ua=ua,
        .saved=resume?persisted:-1,.save=now,.full=resume && full && persisted==USABLE_UAH && uv>=4100000};
    if(!resume && uv>=4120000 && ua>=-10000 && ua<=20000)m->q=USABLE_UAH;
}
static void meter_tick(struct meter *m,int64_t now,int uv,int ua){
    int64_t dt=now-m->last;
    bool continuous=dt>0 && dt<=3000 && m->last>=0;
    if(!continuous){dt=0;m->low=0;}
    m->q+=(double)(m->last_ua+ua)*dt/7200000.;
    m->last=now;m->last_ua=ua;
    if(ua>=-10000 && ua<=30000 && uv>=4120000){
        m->tail=continuous?m->tail+dt:0;
        if(m->tail>=60000){m->full=1;m->q=USABLE_UAH;}
    }else m->tail=0;
    if(ua<=-20000 || ua>50000 || uv<4100000)m->full=0;
    if(m->full)m->q=USABLE_UAH;
    if(m->q<0)m->q=0;
    if(m->q>USABLE_UAH)m->q=USABLE_UAH;
    /* Correct drift gradually during stable discharge. Avoid SOC increases
     * during discharge and ignore recovery, cold-start and load spikes. */
    if(ua<=-150000 && ua>=-450000 && dt){
        double err=meter_curve(meter_mv(uv,ua))*USABLE_UAH/100-m->q;
        double band=USABLE_UAH*.02;
        if(err>band || err< -band){
            double correction=(err>0?err-band:err+band)*dt/900000.;
            double max=0.025*dt; /* 90 mA, lower than minimum draw here */
            m->q+=correction>max?max:correction< -max?-max:correction;
        }
    }
    int pct=(int)(m->q*100/USABLE_UAH+.5);
    if(ua<=-20000 && uv<=CELL_CUTOFF_UV+20000)m->low+=dt;
    else m->low=0;
    if(m->low>=3000 && pct>2){m->q=USABLE_UAH*.02;pct=2;}
    /* The shutdown guard alone publishes 0%. */
    if(pct<1)pct=1;
    if(!m->full && ua>=-10000 && pct>=100)pct=99;
    m->pct=clip(pct,0,100);
}
static bool meter_write(const char *path,const char *data,bool persist){
    char tmp[128];snprintf(tmp,sizeof tmp,"%s.tmp",path);
    int fd=open(tmp,O_WRONLY|O_CREAT|O_TRUNC|O_NOFOLLOW|O_CLOEXEC,0600);
    if(fd<0)return false;
    size_t n=strlen(data);
    bool ok=write(fd,data,n)==(ssize_t)n && (!persist || !fsync(fd));
    if(close(fd))ok=false;
    if(ok && !rename(tmp,path))return true;
    unlink(tmp);return false;
}
static unsigned meter_sum(int q,int full){return 0x271614abU^(unsigned)q*2654435761U^(unsigned)full;}
static void meter_save(int q,int full){
    char data[100];
    snprintf(data,sizeof data,"V2 %d %d %u\n",q,full,meter_sum(q,full));
    if(!meter_write(CHECKPOINT,data,true))return;
    int dir=open("/userdata",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    if(dir>=0){fsync(dir);close(dir);}
}
/* Serialize the final save with any periodic writer. */
static void meter_flush(struct meter *m,int shutdown){
    if(!m->initialized || access("/userdata/GlassApps",F_OK))return;
    if(m->writer>0){
        while(waitpid(m->writer,NULL,0)<0 && errno==EINTR){}
        m->writer=0;
    }
    meter_save(shutdown?0:(int)(m->q+.5),shutdown?0:m->full);
}
static void meter_restore(struct meter *m,int64_t now,int uv,int ua){
    int q=-1,full=0;
    unsigned sum;
    FILE *fp=fopen(CHECKPOINT,"r");
    if(fp){
        if(fscanf(fp,"V2 %d %d %u",&q,&full,&sum)!=3 || (full!=0 && full!=1) ||
           sum!=meter_sum(q,full)){q=-1;full=0;}
        fclose(fp);
    }
    meter_begin(m,now,uv,ua,q,full);
}
static void meter_output(struct meter *m,int64_t now,bool reserve,bool shutdown){
    if(now<m->publish && reserve==m->reserve && !shutdown)return;
    m->publish=now+1000;
    m->reserve=reserve;
    int q=shutdown?0:(int)(m->q+.5);
    char line[160];
    snprintf(line,sizeof line,"V2 %lld %d %d %d %d %d\n",(long long)now,shutdown?0:m->pct,q,USABLE_UAH,m->full,reserve);
    meter_write(SNAPSHOT,line,false);
    /* Avoid NAND writes in the polling path. A lost checkpoint costs at
     * most a small correction on the next restart. */
    if(shutdown){meter_flush(m,1);return;}
    if(m->writer>0)return;
    if((m->saved<0 || (now-m->save>=120000 && abs(q-m->saved)>=USABLE_UAH/50) ||
        (m->full && m->saved!=USABLE_UAH)) && !access("/userdata/GlassApps",F_OK)){
        int pid=fork();
        if(!pid){meter_save(q,m->full);_exit(0);}
        if(pid>0){m->writer=pid;m->save=now;m->saved=q;}
    }
}
