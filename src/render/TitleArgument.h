#pragma once
#include "prompt-art.h"
#include <cstring>
namespace prompts {
// Entire StartGame script except the separately validated UFunction pointer.
// Only the literal's last character selects an alias. Never retarget a call.
inline bool select(unsigned char* p,unsigned size,Style style){
    const unsigned char expected[]={0,0,0,0,0x1f,'_','r','o','o','t','.','s','t','a','r','t','G','a','m','e',0,0x16,4,0x0b,0x53};
    static_assert(sizeof expected==25);
    if(!p||size!=30||p[0]!=0x1c||memcmp(p+5,expected,25))return false;
    const char value=suffix(style);
    if(value!='e')p[24]=value;
    return true;
}
}
