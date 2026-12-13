/* This file is part of Project SkyFire. See LICENSE.md. */
#ifndef SF_BOT_STRAND_TACTICS_H
#define SF_BOT_STRAND_TACTICS_H
#include <array>
#include <cmath>
namespace BotStrandTactics
{
    enum Gate { Green=0, Yellow=1, Blue=2, Red=3, Purple=4, Ancient=5, Relic=6 };
    enum class Job { Driver, Graveyard, Escort };
    struct DefenseStation {float x,y,z;int cannon;};
    inline DefenseStation DefenderStation(unsigned slot)
    {
        // Cannon approach/fallback points and foot posts lie on verified ground corridors.
        static DefenseStation const stations[15]={
            {1222.361816f,-192.000061f,65.790535f,6},
            {1237.333374f,-229.891388f,64.172989f,7},
            {1216.0f,102.933304f,58.445801f,8},
            {1202.661743f,63.999981f,62.033279f,9},
            {1212.266724f,-196.533417f,60.3125f,-1},
            {1229.333374f,-233.600067f,60.045837f,-1},
            {1210.666748f,98.133308f,54.712463f,-1},
            {1194.666748f,67.999977f,58.179138f,-1},
            {1180.0f,-115.0f,71.884209f,-1},
            {1175.0f,-90.0f,69.363991f,-1},
            {1175.0f,-65.0f,69.441650f,-1},
            {1175.0f,-40.0f,70.179138f,-1},
            {1200.0f,-90.0f,70.179138f,-1},
            {1200.0f,-40.0f,70.179138f,-1},
            {1215.0f,-65.0f,70.179138f,-1}
        };
        return stations[slot%15];
    }
    struct DefenseOffset {float x,y;};
    inline DefenseOffset DefenderLineOffset(unsigned slot)
    { return {float((slot%15)/3)*6.0f,float(int(slot%3)-1)*6.0f}; }
    inline bool CanUseSiegeInPhase(bool active,bool defender,bool cannon)
    { return active || (defender && cannon); }
    inline Job AttackJob(unsigned slot) { return slot<4?Job::Driver:slot<7?Job::Graveyard:Job::Escort; }
    inline bool OuterOpen(std::array<bool,6> const& broken) { return broken[Green] || broken[Blue]; }
    inline bool InnerOpen(std::array<bool,6> const& broken) { return OuterOpen(broken) && (broken[Red] || broken[Purple]); }
    inline bool RelicOpen(std::array<bool,6> const& broken) { return InnerOpen(broken) && broken[Yellow] && broken[Ancient]; }
    inline unsigned NextGate(std::array<bool,6> const& broken,unsigned lane)
    {
        if(!OuterOpen(broken))return lane%2?Green:Blue;
        if(!InnerOpen(broken))
        {
            if(!broken[Green])return Red;
            if(!broken[Blue])return Purple;
            return lane%2?Purple:Red;
        }
        if(!broken[Yellow])return Yellow;
        if(!broken[Ancient])return Ancient;
        return Relic;
    }
    inline bool GraveyardUnlocked(std::array<bool,6> const& broken,unsigned graveyard)
    { return graveyard==4?InnerOpen(broken):(graveyard==2 || graveyard==3) && OuterOpen(broken); }
    inline int Graveyard(std::array<bool,6> const& broken,std::array<bool,3> const& ours,unsigned slot)
    {
        unsigned const preferred=slot%3;
        for(unsigned step=0;step<3;++step)
        {
            unsigned const n=(preferred+step)%3;
            if(!ours[n] && GraveyardUnlocked(broken,n+2))return int(n+2);
        }
        return -1;
    }
    inline float BreachExit(unsigned gate) { return gate==Blue?36.0f:18.0f; }
    inline bool NeedsBreach(bool destroyed,unsigned gate,float botX,float gateX,float targetX,float distance)
    {
        float const threshold=gateX-BreachExit(gate)+4.0f;
        return destroyed && gate<6 && targetX<threshold && botX>threshold && distance<=38.0f;
    }
    // Native PathType values: accept only normal or incomplete ground corridors.
    inline bool GroundRouteUsable(bool calculated,unsigned type,unsigned points)
    { return calculated && points>=2 && (type&5u) && !(type&~5u); }
    inline bool GroundStepUsable(float horizontal,float vertical)
    { return std::isfinite(horizontal) && std::isfinite(vertical) && horizontal<=3.0f && std::fabs(vertical)<=3.0f; }
    inline std::array<int,4> ReplacementVehicles(std::array<bool,4> const& ready,
        std::array<bool,8> available,std::array<std::array<float,8>,4> const& distances)
    {
        std::array<int,4> result{{-1,-1,-1,-1}};
        for(unsigned driver=0;driver<4;++driver)
            if(ready[driver])
            {
                float nearest=1e9f;
                for(unsigned vehicle=0;vehicle<8;++vehicle)
                    if(available[vehicle] && std::isfinite(distances[driver][vehicle]) && distances[driver][vehicle]<nearest)
                    {nearest=distances[driver][vehicle];result[driver]=int(vehicle);}
                if(result[driver]>=0)available[unsigned(result[driver])]=false;
            }
        return result;
    }
    inline bool DriverVehicle(unsigned slot,unsigned vehicleIndex)
    { return slot<4 && vehicleIndex<8 && vehicleIndex%4==slot; }
    inline bool CanBoard(bool alive,bool friendly,bool emptyDriverSeat,bool charmed,bool blocked)
    { return alive && friendly && emptyDriverSeat && !charmed && !blocked; }
    inline float SegmentFraction(unsigned previous,unsigned next,unsigned progress,unsigned period)
    {
        if(!period || previous==next)return 0;
        unsigned const length=next>previous?next-previous:period-previous+next;
        unsigned const elapsed=progress>=previous?progress-previous:period-previous+progress;
        float const value=float(elapsed)/float(length);
        return value<1.0f?value:1.0f;
    }
    inline bool ValidBoatOffset(float x,float y,float z)
    { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z) && std::fabs(x)<50 && std::fabs(y)<50 && std::fabs(z)<30; }
}
#endif
