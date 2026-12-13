/* This file is part of Project SkyFire. See LICENSE.md. */
#ifndef SF_BOT_BATTLEGROUND_TACTICS_H
#define SF_BOT_BATTLEGROUND_TACTICS_H
#include <cstdint>
namespace BotBattlegroundTactics
{
    enum class Role { Attack, Defend, Support };
    enum class Objective { Advance, TakeFlag, RecoverFlag, ReturnHome, ReturnFlag, HuntCarrier, EscortCarrier, Guard };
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
            default:return "advance";
        }
    }
    struct Plan
    {
        Objective objective=Objective::Advance;
        float x=0,y=0,z=0,radius=5;
        std::uint64_t focus=0,object=0;
        unsigned captureTrigger=0;
        bool carrying=false;
    };
}
#endif
