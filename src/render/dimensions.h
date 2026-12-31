#pragma once
#include <atomic>
#include <windows.h>
#include <cwchar>
#include "ViewLimits.h"
namespace extent {
inline std::atomic<unsigned> overrides{0}, windowCreates{0}, windowFits{0}, outerW{0},outerH{0},clientW{0},clientH{0};
// Written once before viewport creation. The initial values are only for
// the stock bootstrap window and device-free cursor tests.
inline viewLimits::Layout layout{};
inline unsigned packed=1920,rows=1080,eye=960,sceneRows=1080,inset=0,panelWidth=960;
inline float scale=1,scaleY=1,panelAspect=2;
inline wchar_t preset[32]=L"1920x1080w";
inline void configure(const viewLimits::Layout& l){
    layout=l;
    packed=l.packed();eye=l.half;rows=l.rows;sceneRows=l.sceneRows();
    inset=(eye-(rows*8+4)/9+1)/2;
    panelWidth=eye-2*inset;
    scale=panelWidth/960.f;scaleY=rows/1080.f;
    panelAspect=16.f*rows/(9.f*panelWidth);
    swprintf(preset,32,L"%ux%uw",packed,rows);
}
inline bool smallPanel(){return true;}
constexpr unsigned outW(){return 2560;}
constexpr unsigned outH(){return 1440;}
constexpr unsigned transferW(){return outW();}
constexpr float aspect(){return 1.f;}
inline int py(int base){return int(base*scaleY+.5f);}
inline int px(int base){return int(base*scale+.5f);}
}
