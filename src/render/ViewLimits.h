#pragma once
namespace viewLimits {
struct Region { unsigned w,h,x,y; };
struct Layout {
    Region view[2]{};
    unsigned half=0,rows=0;
    unsigned packed()const{return half*2;}
    unsigned sceneRows()const{return (rows+7)&~7u;}
    unsigned long long fp16Bytes()const{return 8ull*packed()*sceneRows();}
};
template<class System,class View>
const char* select(const System& system,const View* views,unsigned count,Layout& result,
                   unsigned maxWidth=16384,unsigned maxHeight=16384){
    if(!views || count!=2 || !system.maxSwapchainImageWidth || !system.maxSwapchainImageHeight)
        return "invalid stereo limits";
    if(system.maxLayerCount<2)return "two composition layers required";
    if(system.maxSwapchainImageWidth<2560 || system.maxSwapchainImageHeight<1440)
        return "panel extent limit";
    Layout next{};
    for(unsigned i=0;i<2;++i){
        const auto& v=views[i];
        const unsigned w=v.recommendedImageRectWidth,h=v.recommendedImageRectHeight;
        if(!w || !h || !v.recommendedSwapchainSampleCount ||
           w>v.maxImageRectWidth || h>v.maxImageRectHeight ||
           v.recommendedSwapchainSampleCount>v.maxSwapchainSampleCount)
            return "invalid stereo limits";
        if(w>system.maxSwapchainImageWidth || h>system.maxSwapchainImageHeight)
            return "swapchain extent limit";
        // Bound before adding alignment, doubling or computing byte sizes.
        if(w>8192 || h>16384)return "eye extent limit";
        next.view[i]={w,h,0,0};
        if(next.half<w)next.half=w;
        if(next.rows<h)next.rows=h;
    }
    // RealD uses equal halves. Keep the full 16:9 movie and align the
    // packed row to eight pixels. Extra optical coverage is discarded.
    // The stock 1920 x 1080 launch device need not shrink on SETRES.
    // Pad the backing viewport, never the submitted image or its FOV.
    if(next.rows<1080)next.rows=1080;
    next.rows=(next.rows+3)&~3u;
    const unsigned movie=(next.rows*8+8)/9;
    if(next.half<movie)next.half=movie;
    next.half=(next.half+3)&~3u;
    if(next.packed()>16384 || next.packed()>maxWidth || next.sceneRows()>maxHeight ||
       maxWidth<2560 || maxHeight<1440 || next.fp16Bytes()>0x7fffffffULL)
        return "eye extent limit";
    for(auto& r:next.view){r.x=(next.half-r.w)/2;r.y=(next.rows-r.h)/2;}
    result=next;
    return nullptr;
}
}
