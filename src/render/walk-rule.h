#pragma once
// Match the two float operations UE uses for a free horizontal step.
// A different resolved endpoint is authoritative (collision, slide, teleport,
// external forces, or an unrecognized integrator). Never change an endpoint.
namespace stride {
struct Pair{float x,y;};
inline bool freeStep(Pair start,Pair pos,Pair desired,Pair velocity,float dt){
    if(!(dt>0.f&&dt<.025f)||velocity.x!=desired.x||velocity.y!=desired.y||
       !(fabsf(desired.x)<1000.f&&fabsf(desired.y)<1000.f))return false;
    volatile float dx=desired.x*dt,dy=desired.y*dt;
    return fabsf(start.x)<1.e8f && fabsf(start.y)<1.e8f && pos.x==start.x+dx && pos.y==start.y+dy;
}
inline std::atomic<unsigned> observed{},player{},checked{},agree{},retained{},onset{},failed{},depart{};
}
