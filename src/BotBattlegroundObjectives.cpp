/* This file is part of Project SkyFire. See LICENSE.md. */
#include "BotBattlegroundObjectives.h"
#include "BotBattlegroundPackets.h"
#include "PlayerbotMgr.h"
#include "PlayerbotAI.h"
#include "Battleground.h"
#include "Battlegrounds/Zones/BattlegroundWS.h"
#include "Battlegrounds/Zones/BattlegroundTP.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Opcodes.h"
#include "Player.h"
#include "SpellAuraDefines.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <cmath>

namespace
{
    using namespace BotBattlegroundTactics;
    void Position(Plan& plan,WorldObject const* object)
    {
        if(object){plan.x=object->GetPositionX();plan.y=object->GetPositionY();plan.z=object->GetPositionZ();}
    }
    template<class CaptureTheFlag>
    Plan FlagPlan(Player* bot,CaptureTheFlag* bg,unsigned allianceFlag,unsigned hordeFlag,unsigned allianceTrigger,unsigned hordeTrigger)
    {
        Plan plan;
        bool const alliance=bot->GetBGTeam()==ALLIANCE;
        unsigned const own=alliance?ALLIANCE:HORDE,enemy=alliance?HORDE:ALLIANCE;
        unsigned const ownIndex=alliance?TEAM_ALLIANCE:TEAM_HORDE,enemyIndex=alliance?TEAM_HORDE:TEAM_ALLIANCE;
        GameObject* home=bg->GetBGObject(alliance?allianceFlag:hordeFlag);
        GameObject* away=bg->GetBGObject(alliance?hordeFlag:allianceFlag);
        GameObject* ownDrop=bot->GetMap()->GetGameObject(bg->GetDroppedFlagGUID(own));
        GameObject* enemyDrop=bot->GetMap()->GetGameObject(bg->GetDroppedFlagGUID(enemy));
        Player* enemyCarrier=ObjectAccessor::FindPlayer(bg->GetFlagPickerGUID(ownIndex));
        Player* friendlyCarrier=ObjectAccessor::FindPlayer(bg->GetFlagPickerGUID(enemyIndex));
        if(enemyCarrier && enemyCarrier->GetMap()!=bot->GetMap())enemyCarrier=nullptr;
        if(friendlyCarrier && friendlyCarrier->GetMap()!=bot->GetMap())friendlyCarrier=nullptr;
        unsigned slot=0;
        for(auto const& entry:bg->GetPlayers())
        {
            if(entry.first==bot->GetGUID())break;
            Player* teammate=ObjectAccessor::FindPlayer(entry.first);
            if(teammate && teammate->GetBGTeam()==own && teammate->GetSession() && teammate->GetSession()->IsBot())++slot;
        }
        PlayerbotAI* ai=sPlayerbotMgr->GetBotAI(bot);
        FlagState state;
        state.role=AssignRole(slot,ai && ai->GetCombatRolePublic()==1);
        state.carrying=bg->GetFlagPickerGUID(enemyIndex)==bot->GetGUID();
        state.ownDropped=bg->GetFlagState(own)==BG_WS_FLAG_STATE_ON_GROUND && ownDrop;
        state.nearOwnDrop=ownDrop && bot->GetDistance(ownDrop)<30.0f;
        state.ownStolen=enemyCarrier!=nullptr;
        state.friendlyCarrier=friendlyCarrier && friendlyCarrier!=bot;
        state.enemyDropped=bg->GetFlagState(enemy)==BG_WS_FLAG_STATE_ON_GROUND && enemyDrop;
        plan.objective=Choose(state);plan.carrying=state.carrying;
        switch(plan.objective)
        {
            case Objective::ReturnHome:
            {
                plan.captureTrigger=alliance?allianceTrigger:hordeTrigger;
                AreaTriggerEntry const* trigger=sAreaTriggerStore.LookupEntry(plan.captureTrigger);
                if(trigger){plan.x=trigger->x;plan.y=trigger->y;plan.z=trigger->z;}
                else Position(plan,home);
                plan.radius=2.0f;
                break;
            }
            case Objective::ReturnFlag:Position(plan,ownDrop);plan.object=ownDrop->GetGUID();plan.radius=2.0f;break;
            case Objective::RecoverFlag:Position(plan,enemyDrop);plan.object=enemyDrop->GetGUID();plan.radius=2.0f;break;
            case Objective::HuntCarrier:Position(plan,enemyCarrier);plan.focus=enemyCarrier->GetGUID();plan.radius=5.0f;break;
            case Objective::EscortCarrier:
                Position(plan,friendlyCarrier);plan.focus=friendlyCarrier->GetGUID();plan.radius=7.0f;break;
            case Objective::Guard:
                Position(plan,home);plan.x+=float(int(slot%3)-1)*7.0f;plan.y+=float(int(slot%2)*2-1)*6.0f;plan.radius=5.0f;break;
            default:
                Position(plan,away);plan.radius=2.0f;
                if(away && bg->GetFlagState(enemy)==BG_WS_FLAG_STATE_ON_BASE)plan.object=away->GetGUID();
                break;
        }
        return plan;
    }
}
BotBattlegroundTactics::Plan BotBattlegroundObjectives::Build(Player* bot)
{
    using namespace BotBattlegroundTactics;
    Battleground* bg=bot->GetBattleground();
    switch(bg->GetTypeID(true))
    {
        case BattlegroundTypeId::BATTLEGROUND_WS:
            return FlagPlan(bot,static_cast<BattlegroundWS*>(bg),BG_WS_OBJECT_A_FLAG,BG_WS_OBJECT_H_FLAG,3646,3647);
        case BattlegroundTypeId::BATTLEGROUND_TP:
            return FlagPlan(bot,static_cast<BattlegroundTP*>(bg),BG_TP_OBJECT_A_FLAG,BG_TP_OBJECT_H_FLAG,5904,5905);
        default:break;
    }
    Plan plan;
    // Unsupported objective families still advance against the other team;
    // never make every friendly bot wait for a human to leave the spawn room.
    float ax,ay,az,ao,hx,hy,hz,ho;
    bg->GetTeamStartLoc(ALLIANCE,ax,ay,az,ao);bg->GetTeamStartLoc(HORDE,hx,hy,hz,ho);
    plan.x=(ax+hx)*0.5f;plan.y=(ay+hy)*0.5f;plan.z=(az+hz)*0.5f;
    bot->UpdateAllowedPositionZ(plan.x,plan.y,plan.z);
    return plan;
}
bool BotBattlegroundObjectives::Interact(Player* bot,BotBattlegroundTactics::Plan const& plan)
{
    if(!bot || !bot->IsInWorld() || !bot->IsAlive() || bot->IsBeingTeleported() ||
        !bot->GetBattleground() || bot->GetBattleground()->GetStatus()!=STATUS_IN_PROGRESS)return false;
    if(plan.object)
    {
        GameObject* object=bot->GetMap()->GetGameObject(plan.object);
        if(object && object->isSpawned() && bot->IsWithinDistInMap(object,4.0f) &&
            bot->IsWithinLOSInMap(object) && bot->CanUseBattlegroundObject(object))
        {
            bot->RemoveAurasByType(SPELL_AURA_MOUNTED);
            object->Use(bot); // Native flag state, aura, drop/return and score rules.
            return true;
        }
    }
    if(plan.captureTrigger && bot->GetDistance(plan.x,plan.y,plan.z)<3.0f)
    {
        WorldPacket packet(CMSG_AREATRIGGER,5);BotBattlegroundPackets::AreaTrigger(packet,plan.captureTrigger);
        bot->GetSession()->HandleAreaTriggerOpcode(packet); // Native map/radius and capture checks.
        return true;
    }
    return false;
}
