// No instance or graphics device. Exercise the same admission check as the worker.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <openxr/openxr.h>
#include "ViewLimits.h"

int main(){
    XrSystemGraphicsProperties system{};
    system.maxSwapchainImageWidth=8192;
    system.maxSwapchainImageHeight=8192;
    system.maxLayerCount=2;
    XrViewConfigurationView eyes[2]{};
    for(auto& v:eyes){
        v.recommendedImageRectWidth=4164;
        v.recommendedImageRectHeight=4244;
        v.maxImageRectWidth=8192;
        v.maxImageRectHeight=8192;
        v.recommendedSwapchainSampleCount=1;
        v.maxSwapchainSampleCount=4;
    }
    viewLimits::Layout l;
    auto check=[](bool ok){if(!ok)std::abort();};
    auto set=[&](unsigned w,unsigned h){
        for(auto& v:eyes){v.recommendedImageRectWidth=w;v.recommendedImageRectHeight=h;}
    };
    auto valid=[&](){return !viewLimits::select(system,eyes,2,l);};
    check(valid() && l.packed()==8328 && l.sceneRows()==4248);
    auto full=l.fp16Bytes();
    set(864,972);check(valid() && l.half==960 && l.rows==1080 && l.view[0].x==48 && l.view[1].y==54);
    set(1440,1620);check(valid() && l.packed()==2880 && l.fp16Bytes()<full);
    set(2880,3240);check(valid() && l.packed()==5760);
    set(4480,4560);check(valid() && l.fp16Bytes()>full);
    set(1733,2101);eyes[1].recommendedImageRectWidth=2011;
    eyes[1].recommendedImageRectHeight=1999;eyes[1].recommendedSwapchainSampleCount=4;
    check(valid() && l.half==2012 && l.rows==2104 && l.view[0].x==139 && l.view[1].y==52);
    check(viewLimits::select(system,eyes,2,l,4023,8192));
    check(viewLimits::select(system,eyes,1,l));
    system.maxSwapchainImageWidth=2559;check(!valid());system.maxSwapchainImageWidth=8192;
    set(0,2000);check(!valid());set(8192,8192);check(valid());
    system.maxSwapchainImageWidth=eyes[0].maxImageRectWidth=~0u;
    eyes[0].recommendedImageRectWidth=8193;check(!valid());
    eyes[0].recommendedImageRectWidth=~0u;check(!valid());
    set(3000,3000);eyes[1].maxImageRectWidth=2999;check(!valid());
    eyes[1].maxImageRectWidth=8192;system.maxSwapchainImageHeight=2999;check(!valid());
    system.maxSwapchainImageHeight=8192;eyes[0].recommendedSwapchainSampleCount=0;check(!valid());
    eyes[0].recommendedSwapchainSampleCount=5;check(!valid());
    eyes[0].recommendedSwapchainSampleCount=1;system.maxLayerCount=1;check(!valid());
    puts("PASS runtime stereo layout, sampling, panel, packing and invalid limits");
}
