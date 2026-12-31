#pragma once
#include "TitleArgument.h"
static void checkArtwork(){
    using namespace prompts;
    const unsigned char script[30]={0x1c,1,2,3,4,0,0,0,0,0x1f,'_','r','o','o','t','.','s','t','a','r','t','G','a','m','e',0,0x16,4,11,0x53};
    unsigned char copy[30];
    int index=0;
    for(Style style:{Style::authored,Style::xbox,Style::dualshock4,Style::dualsense,Style::sense}){
        memcpy(copy,script,30);
        assert(prompts::select(copy,30,style)&&copy[24]=="eX45S"[index++]);
        if(style!=Style::authored)assert(!prompts::select(copy,30,Style::sense));
        copy[24]='e';assert(!memcmp(copy,script,30));
    }
    for(int i=0;i<30;++i){
        if(i>=1&&i<=4)continue;
        memcpy(copy,script,30);copy[i]^=1;
        assert(!prompts::select(copy,30,Style::xbox));
        copy[i]^=1;assert(!memcmp(copy,script,30));
    }
    assert(!prompts::select(nullptr,30,Style::xbox)&&!prompts::select(copy,29,Style::xbox));
    puts("PASS guarded game literal, four aliases, authored fallback and malformed layouts");
}
