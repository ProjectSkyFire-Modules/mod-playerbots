/* This file is part of Project SkyFire. See LICENSE.md. */
#ifndef SF_BOT_BATTLEGROUND_TACTICS_H
#define SF_BOT_BATTLEGROUND_TACTICS_H
#include <cstdint>
#include <cmath>
namespace BotBattlegroundTactics
{
    enum class Role { Attack, Defend, Support };
    enum class Objective { Advance, TakeFlag, RecoverFlag, ReturnHome, ReturnFlag, HuntCarrier, EscortCarrier, Guard, AssaultBase, DefendBase, Prepare, CaptureTower, DefendTower, DeliverFlag, ExitStart, CaptureGraveyard, DefendGraveyard, AttackCaptain, AttackGeneral, BoardSiege, BombardGate, DefendSiege, TakeRelic, RideBoat };
    enum class StormJob { HoldTower, AssaultTower, Flag };
    inline StormJob AssignStormJob(unsigned slot)
    { return slot%5==4?StormJob::Flag:slot%5<2?StormJob::HoldTower:StormJob::AssaultTower; }
    inline float StormTowerPriority(unsigned owner,unsigned team,bool preferred,bool hold,unsigned owned,
        float distance,unsigned friends,unsigned enemies)
    {
        bool const ours=owner==team;
        float value=ours?(hold?1500.0f:250.0f):owner?1600.0f:1500.0f;
        if(preferred)value+=800.0f+(!ours && owned<2?1000.0f:0.0f);
        return value-distance*0.6f-float(friends)*80.0f+float(enemies)*(ours?350.0f:40.0f);
    }
    struct RallyPoint { float x,y; };
    inline RallyPoint BubbleRallyPoint(float x,float y,unsigned slot)
    { return {x+float(int(slot%5)-2)*1.6f,y+float(int(slot/5)-1)*2.0f}; }
    inline RallyPoint GateRallyPoint(float startX,float startY,float gateX,float gateY,unsigned slot)
    {
        float const dx=gateX-startX,dy=gateY-startY;
        float const length=std::sqrt(dx*dx+dy*dy);
        if(length<1.0f)return {startX,startY};
        float const forwardX=dx/length,forwardY=dy/length;
        float depth=8.0f+float(slot/5)*3.0f;
        if(depth>length)depth=length;
        float const lateral=float(int(slot%5)-2)*2.5f;
        // Remain behind the closed gate, with space between teammates.
        return {gateX-forwardX*depth-forwardY*lateral,gateY-forwardY*depth+forwardX*lateral};
    }
    inline bool CanAssaultNode(unsigned state,unsigned side)
    {
        return state==0 || state==2-side || state==4-side;
    }
    inline float NodePriority(unsigned state,unsigned side,bool preferred,float distance,unsigned friends,unsigned enemies)
    {
        if(state>4 || side>1)return -1000000.0f;
        bool own=state==1+side || state==3+side;
        float value=state==0?1500.0f:state==2-side?2200.0f:state==4-side?1300.0f:state==1+side?700.0f:250.0f;
        return value+(preferred?900.0f:0.0f)-distance*0.6f-float(friends)*100.0f+float(enemies)*(own?400.0f:50.0f);
    }
    inline unsigned BannerOpeningSpell(unsigned const* types,unsigned const* indexes,unsigned count)
    {
        for(unsigned i=0;i<count;++i)if(types[i]==3 && indexes[i])return indexes[i]; // Native LOCK_KEY_SPELL.
        return 21651; // Normal PvP opening spell for skill-keyed banners.
    }
    inline Role AssignRole(unsigned slot, bool healer)
    {
        if(healer || slot%5==1)return Role::Support;
        return slot%5==0?Role::Defend:Role::Attack;
    }
    struct FlagState
    {
        Role role=Role::Attack;
        bool carrying=false, ownDropped=false, nearOwnDrop=false, ownStolen=false;
        bool friendlyCarrier=false, enemyDropped=false;
    };
    inline Objective Choose(FlagState const& state)
    {
        if(state.carrying)return Objective::ReturnHome;
        if(state.ownDropped && (state.nearOwnDrop || state.role==Role::Defend))return Objective::ReturnFlag;
        if(state.friendlyCarrier && state.role==Role::Support)return Objective::EscortCarrier;
        if(state.ownStolen)return Objective::HuntCarrier;
        if(state.role==Role::Defend)return Objective::Guard;
        if(state.enemyDropped)return Objective::RecoverFlag;
        if(state.friendlyCarrier)return Objective::EscortCarrier;
        return Objective::TakeFlag;
    }
    inline char const* Name(Objective objective)
    {
        switch(objective)
        {
            case Objective::TakeFlag:return "take flag";
            case Objective::RecoverFlag:return "recover flag";
            case Objective::ReturnHome:return "carry flag home";
            case Objective::ReturnFlag:return "return own flag";
            case Objective::HuntCarrier:return "intercept carrier";
            case Objective::EscortCarrier:return "escort carrier";
            case Objective::Guard:return "defend flag room";
            case Objective::AssaultBase:return "capture base";
            case Objective::DefendBase:return "defend base";
            case Objective::Prepare:return "prepare at gate";
            case Objective::CaptureTower:return "capture tower";
            case Objective::DefendTower:return "defend tower";
            case Objective::DeliverFlag:return "deliver flag to tower";
            case Objective::ExitStart:return "leave starting ledge";
            case Objective::CaptureGraveyard:return "capture graveyard";
            case Objective::DefendGraveyard:return "defend graveyard";
            case Objective::AttackCaptain:return "attack enemy captain";
            case Objective::AttackGeneral:return "attack enemy general";
            case Objective::BoardSiege:return "board siege vehicle";
            case Objective::BombardGate:return "bombard siege gate";
            case Objective::DefendSiege:return "defend siege line";
            case Objective::TakeRelic:return "capture titan relic";
            case Objective::RideBoat:return "ride landing boat";
            default:return "advance";
        }
    }
    struct Plan
    {
        Objective objective=Objective::Advance;
        float x=0,y=0,z=0,radius=5;
        std::uint64_t focus=0,object=0,vehicle=0,boat=0;
        bool holdPosition=false,crossing=false;
        unsigned captureTrigger=0;
        unsigned interactionSpell=0;
        bool carrying=false;
        bool jump=false;
    };
}
#endif
