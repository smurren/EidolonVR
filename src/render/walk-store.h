#pragma once
// Retail Win32 build 489887, final walking velocity reload. The stock branch
// already checked walking mode, teleport and its special movement exception.
// Selection happens before the existing XY store. Z and all collision work
// stay engine-owned.
extern "C" __attribute__((used,noinline,force_align_arg_pointer))
void __cdecl EidolonWalkXY(unsigned actor,unsigned frame,float dt) noexcept {
    using namespace stride;
    ++observed;
    if(GetCurrentThreadId()!=gameplay::gameThread||!actor||actor!=rain::pawnNow)return;
    ++player;
    static unsigned lastClass=0;
    const auto cls=*reinterpret_cast<const unsigned*>(actor+52);
    if(!cls)return;
    if(cls!=lastClass){
        if(!rain::kind(actor,"NMDPawn")||!rain::field(actor,"Actor","Velocity",0x138)||
           !rain::field(actor,"Actor","Location",0x54)||!rain::field(actor,"Pawn","Controller",0x1ec)){
            ++failed;lastClass=0;return;
        }
        lastClass=cls;
    }
    if(!*reinterpret_cast<const unsigned*>(actor+0x1ec))return;
    ++stride::checked;
    auto xy=[](unsigned at){Pair a;memcpy(&a,reinterpret_cast<const void*>(at),8);return a;};
    const Pair from=xy(frame+0xb0),to=xy(actor+0x54),desired=xy(frame+0xdc),velocity=xy(actor+0x138);
    const Pair rounded=xy(frame+0x24);
    if(!freeStep(from,to,desired,velocity,dt)){++depart;return;}
    ++agree;
    if(rounded.x==desired.x&&rounded.y==desired.y)return;
    if(rounded.x==0&&rounded.y==0)++onset;
    memcpy(reinterpret_cast<void*>(frame+0x24),&desired,8);
    ++retained;
}
extern "C" __attribute__((naked)) void EidolonWalkReload(){
    __asm__ volatile(
      "pushfl\n pushal\n subl $128,%esp\n"
      "movups %xmm0,0(%esp)\n movups %xmm1,16(%esp)\n movups %xmm2,32(%esp)\n movups %xmm3,48(%esp)\n"
      "movups %xmm4,64(%esp)\n movups %xmm5,80(%esp)\n movups %xmm6,96(%esp)\n movups %xmm7,112(%esp)\n"
      "leal 168(%esp),%eax\n pushl 8(%ebp)\n pushl %eax\n pushl %esi\n call _EidolonWalkXY\n addl $12,%esp\n"
      "movups 0(%esp),%xmm0\n movups 16(%esp),%xmm1\n movups 32(%esp),%xmm2\n movups 48(%esp),%xmm3\n"
      "movups 64(%esp),%xmm4\n movups 80(%esp),%xmm5\n movups 96(%esp),%xmm6\n movups 112(%esp),%xmm7\n"
      "addl $128,%esp\n popal\n popfl\n movq 0x28(%esp),%xmm0\n ret");
}
bool WalkBoundary(uintptr_t base) noexcept {
    constexpr unsigned site=0x79b781;
    if(!Code(base,site,{0xf3,0x0f,0x7e,0x44,0x24,0x24,0xf3,0x0f,0x11,0x54,0x24,0x2c,0x8b,0x44,0x24,0x2c,0x66,0x0f,0xd6,0x86,0x38,0x01,0,0})||
       !Code(base,0x79a494,{0x66,0x0f,0xd6,0x84,0x24,0xdc,0,0,0})||
       !Code(base,0x79a563,{0x66,0x0f,0xd6,0x84,0x24,0xb0,0,0,0}))return false;
    BYTE reload[]={0xe8,0,0,0,0,0x90};
    const auto at=base+site;
    const uint32_t delta=reinterpret_cast<uintptr_t>(&EidolonWalkReload)-(at+5);
    memcpy(reload+1,&delta,4);
    auto p=reinterpret_cast<void*>(at);
    DWORD old=0,unused=0;
    if(!VirtualProtect(p,sizeof(reload),PAGE_EXECUTE_READWRITE,&old))return false;
    memcpy(p,reload,sizeof(reload));
    const bool done=FlushInstructionCache(GetCurrentProcess(),p,sizeof(reload));
    return VirtualProtect(p,sizeof(reload),old,&unused)&&done;
}
