#define NOMINMAX
#include <windows.h>
#include <cstdio>
#include <cstdlib>
#include "display-grid.h"
using namespace displayGrid;
#define REQUIRE(x) do{if(!(x)){fprintf(stderr,"Grid failure at %d\n",__LINE__);exit(1);}}while(0)
int main(){
    for(const double rate:{72.,80.,90.,120.,144.,89.91}){
        for(const LONGLONG hz:{10000000LL,24000000LL}){
            Calibration c;
            c.reset();
            Gate g;
            const LONGLONG ns=LONGLONG(1e9/rate+.5), p=(ns*hz+500000000)/1000000000;
            LONGLONG display=hz,step=p+p/1000;
            auto send=[&](LONGLONG ticks,LONGLONG reported){
                display+=ticks;
                c.publish(display,display-hz/50,reported,hz);
            };
            for(int i=0;i<31;i++)send(step,ns);
            REQUIRE(c.lead==hz/50 && read().period==p);
            auto s=read();
            auto wake=g.schedule(s,s.origin+p/2);
            REQUIRE(wake==s.origin+p);
            for(int i=0;i<2000;++i){
                send(step,ns);
                s=read();
                // The last wake overshot by 3%. The next goal tracks
                // the new origin even though nominal P differs from spacing.
                wake=g.schedule(s,wake+p*3/100+p/2);
                REQUIRE(wake==s.origin+p);
            }
            const auto epoch=c.epoch;
            send(2*p,ns);send(p,ns);send(2*p,2*ns);send(p,ns);
            REQUIRE(c.epoch==epoch && read().period==p);
            REQUIRE(!g.schedule(read(),read().origin+5*p));
            for(int i=0;i<40;i++)send(2*p,ns);
            REQUIRE(read().period==2*p && c.epoch>epoch);
            for(int i=0;i<40;i++)send(p,ns);
            REQUIRE(read().period==p);
            for(int i=0;i<40;i++)send(p*3/2,ns*3/2);
            REQUIRE(Calibration::similar(read().period,p*3/2));
            c.reset();
            REQUIRE(!read().origin && !g.schedule(read(),display));
            for(int i=0;i<31;i++)send(p,ns);
            REQUIRE(read().period==p && g.schedule(read(),read().origin+p/2)==read().origin+p);
            send(hz,ns);
            REQUIRE(!read().origin && !c.lead);
            c.publish(display,display,ns,hz);
            REQUIRE(!read().origin && !c.count);
            printf("PASS %.2f Hz QPC=%lld ticks=%lld drift, misses, throttle, recovery, interruption\n",rate,hz,p);
        }
    }
}
