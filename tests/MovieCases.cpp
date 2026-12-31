// Exercise the exact movieRole and toolSelector functions from menu-transfer.h.
#ifndef EIDOLON_MENU
#error Menu classification must be compiled
#endif
#include <cstdio>
#include <initializer_list>
using UINT=unsigned;
namespace rain { enum Screen : unsigned { unknown,fieldView,tooltip,tutorial,inventory,startMenu,sleeping }; }
UINT triangles[512]{},right=0,shaderBits=0;
#include "movie-role.inc"

int main(){
    using namespace rain;
    int failures=0;
    auto check=[&](const char* name,unsigned context,unsigned expected,std::initializer_list<UINT> batch){
        right=0;
        for(auto n:batch)triangles[right++]=n;
        // Keep stale tail data to catch reads beyond the current batch.
        if(movieRole(context)!=expected){std::printf("FAIL %s\n",name);++failures;}
    };
    for(auto c:{fieldView,tooltip}){
        check("pause opening",c,startMenu,{1109,1066,1129,274,72});
        check("partial pause",c,c,{1109,1066,1129,274});
        check("other menu",c,c,{1109,1066,1129,274,73});
        check("extra draw",c,c,{1109,1066,1129,274,72,48});
        check("pickup + book",c,inventory,{48,26,2010,232,1998,126,40,733,362,394});
        check("second pickup + book",c,inventory,{48,26,1926,232,1998,126,40,733,362,394});
        check("second pickup alone",c,c,{48,26,1926,232});
        check("ignored empty draw",c,c,{48,26,0,232,1998,126,40,733});
        check("other prefix",c,c,{48,27,1926,232,1998,126,40,733});
        check("other suffix",c,c,{48,26,1926,232,1998,126,40,734});
        check("pickup + truncated book",c,c,{48,26,2010,232,1998,126,40});
        check("pickup alone",c,c,{48,26,2010,232});
        check("wrong notification",c,c,{48,26,2010,231,1998,126,40,733});
        check("short + book",c,inventory,{48,1998,126,40,733,362,394});
        check("short + truncated book",c,c,{48,1998,126,40});
        check("short + other",c,c,{48,1998,126,40,732});
        check("clear",c,c,{48});
        check("empty",c,c,{});
        check("interaction",c,c,{24,1962,696});
        check("book",c,inventory,{1998,126,40,733});
        check("selector",c,inventory,{1824,432,30,1152,336,1998,126,40,733});
        check("status",c,inventory,{48,190,666,136,1998,126,40,733});
        check("progressed opening",c,inventory,{48,190,732,190,1174,337,1998,126,40,733,362,394});
        check("selector and progressed status",c,inventory,{1824,432,30,1152,336,48,190,732,190,1174,337,1998,126,40,733});
        check("status alone",c,c,{48,190,732,190,1174,337});
        check("partial status",c,c,{48,190,732,190,1174});
        check("other status",c,c,{48,190,732,190,1174,338,1998,126,40,733});
        check("incomplete book",c,c,{48,190,732,190,1174,337,1998,126,40});
        check("other backing",c,c,{48,190,732,190,1174,337,1998,126,40,734});
        check("unrecognized prefix",c,c,{47,1998,126,40,733});
    }
    for(auto c:{unknown,tutorial,sleeping,startMenu})
        check("unrelated context",c,c,{48,26,2010,232,1998,126,40,733});
    for(auto c:{unknown,tutorial,sleeping,inventory,startMenu})
        check("preserve menu",c,c,{1109,1066,1129,274,72});
    check("resume notice",startMenu,fieldView,{48,26,1926,232});
    check("resume variant",startMenu,fieldView,{48,26,1902,232});
    check("partial notice",startMenu,startMenu,{48,26,1926});
    check("empty text",startMenu,startMenu,{48,26,0,232});
    check("other batch",startMenu,startMenu,{48,26,1926,231});
    check("mixed pause",startMenu,startMenu,{1109,1066,1129,274,72,48,26,1926,232});
    check("ordinary close",startMenu,startMenu,{1109,1066,1129,274,72,48});
    check("extra notice draw",startMenu,startMenu,{48,26,1926,232,48});
    check("terminal",startMenu,startMenu,{48});
    check("reverse status",inventory,fieldView,{48,190,666,136});
    check("reverse selector",inventory,fieldView,{2007,963,318,1152,336});
    check("inventory clear",inventory,inventory,{48});
    check("progressed return",inventory,fieldView,{48,190,732,190,1174,337});
    check("selector status return",inventory,fieldView,{2007,963,318,1152,336,48,190,732,190,1174,337});
    check("mixed status",inventory,inventory,{48,190,732,190,1174,337,1998,126,40,733});
    check("inventory notification",inventory,fieldView,{48,26,1902,232});
    check("inventory variant",inventory,fieldView,{48,26,1781,232});
    check("mixed inventory",inventory,inventory,{48,26,1902,232,1998,126,40,733});
    check("extra draw",inventory,inventory,{48,26,1902,232,48});
    check("invalid notice",inventory,inventory,{48,26,0,232});
    check("partial notice",inventory,inventory,{48,26,1902});
    // Captured progressed-save controls. The prompt replaces 48 and the
    // floating text follows the status drawings. Neither owns the book.
    check("prompt book",tooltip,inventory,{24,1938,696,190,732,190,1174,337,1998,126,40,733,362,394,330,1398});
    check("notice book",fieldView,inventory,{48,190,732,190,1174,337,26,1763,232,1998,126,40,733,362,394,330,1398});
    check("both book",tooltip,inventory,{24,1938,696,190,732,190,1174,337,26,1992,232,1998,126,40,733,362,394,330,1398});
    check("short unanchored",tooltip,tooltip,{24,1938,696,1998,126,40,733,362,394,330});
    check("wrong continuation",fieldView,fieldView,{47,1998,126,40,733,362,394,330,1399});
    check("reading",sleeping,sleeping,{47,1998,126,40,733,362,394,330,1398});
    for(auto c:{inventory,startMenu}){
        check("return prompt",c,tooltip,{24,1938,696,190,732,190,1174,337});
        check("return notice",c,fieldView,{48,190,732,190,1174,337,26,1763,232});
        check("return both",c,tooltip,{24,1938,696,190,732,190,1174,337,26,1992,232});
        check("mixed outgoing",c,c,{24,1938,696,190,732,190,1174,337,26,1992,232,1998,126,40,733});
        check("partial return",c,c,{48,190,732,190,1174,337,26,1763});
        check("invalid prompt",c,c,{24,0,696,190,732,190,1174,337});
    }
    // Cross-scale captures. Vary the field prefix independently of the book.
    check("reduced prompt book",tooltip,inventory,{24,1746,684,190,732,190,1072,277,1998,126,40,715,362,394,258,1356,465,745,791,202,202});
    check("atlas book",fieldView,inventory,{48,190,630,190,877,214,26,26,1650,90,40,563,266,202,258,972,256,607,407,106,106});
    check("partial variable book",fieldView,fieldView,{48,1998,126,40,715,362,394,258,1356});
    check("different trailing pair",tooltip,tooltip,{1998,126,40,715,362,394,258,1356,465,745,791,202,201});
    check("pause without labels",tooltip,tooltip,{902,904,1012,262,72});
    shaderBits=12;
    check("vector pause",tooltip,startMenu,{902,904,1012,262,72});
    check("mixed exit",startMenu,startMenu,{902,904,1012,262,72,24,1746,684,190,732,190,1072,277});
    for(auto c:{inventory,startMenu}){
        check("single status",c,fieldView,{48,190,606,82});
        check("two indicators",c,fieldView,{48,190,732,190,1072,277});
        check("variable notice",c,fieldView,{48,26,1616,193});
        check("prompt and notice",c,tooltip,{24,1746,684,190,732,190,1072,277,26,1737,193});
        check("partial text",c,c,{48,190,732,190,1072,277,26,1737});
        check("mixed book",c,c,{24,1746,684,190,732,190,1072,277,1998,126,40,715});
    }
    shaderBits=3;
    check("atlas pause",fieldView,startMenu,{62,520,72});
    check("mixed glyph pause",fieldView,startMenu,{30,437,834,72});
    check("atlas field",inventory,tooltip,{24,24,300,190,630,190,877,214,26,26});
    check("atlas notice",startMenu,fieldView,{48,26,26});
    if(!failures)std::puts("PASS movie roles, full and short prefixes, boundaries and other contexts");
    return failures?1:0;
}
