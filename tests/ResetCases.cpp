#include "ResetObservers.h"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do { if(!(x)){std::fprintf(stderr,"reset case failed at %d\n",__LINE__);std::exit(1);} } while(0)
int main(){
    int marker[10]{};
    void* t[119]{},*original[119]{},*replacement[119]{};
    original[94]=marker+6; original[109]=marker+7;
    t[16]=marker; t[17]=marker+1; t[37]=marker+2; t[84]=marker+3;
    t[94]=marker+4; t[109]=marker+5;
    resetObservers::Binding b{t,t[17],t[37],t[84],t[94],t[109]};
    using resetObservers::Snapshot;
    for(unsigned mask=0;mask<8;++mask){
        Snapshot s(b,t);
        t[16]=marker+8; // foreign Reset wrapper
        if(mask&1)t[94]=original[94];
        if(mask&2)t[109]=original[109];
        CHECK(!s.finish(t,original) && !s.finish(t,original));
        CHECK(t[16]==marker+8 && t[94]==b.vertex && t[109]==b.pixel);
    }
    Snapshot s(b,t);
    t[94]=marker+9; t[109]=original[109];
    CHECK(s.finish(t,original) && t[94]==marker+9 && t[109]==b.pixel);
    Snapshot other(b,t);
    t[94]=original[94]; t[109]=marker+9;
    CHECK(other.finish(t,original) && t[94]==original[94] && t[109]==marker+9);
    CHECK(s.finish(t,original) && t[94]==b.vertex && t[109]==marker+9);
    t[109]=original[109];
    CHECK(s.finish(nullptr,original) && s.finish(replacement,original));
    CHECK(Snapshot(b,nullptr).finish(t,original) && t[109]==original[109]);
    t[37]=marker+8;
    CHECK(s.finish(t,original) && t[109]==original[109]);
    t[37]=b.target;
    b.pixel=nullptr;
    CHECK(!Snapshot(b,t).finish(t,original) && t[109]==original[109]);
    std::puts("Reset observers passed");
}
