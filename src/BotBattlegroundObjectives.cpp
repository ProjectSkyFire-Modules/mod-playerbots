/* This file is part of Project SkyFire. See LICENSE.md. */
#include "BotBattlegroundObjectives.h"
#include "BotBattlegroundPackets.h"
#include "PlayerbotMgr.h"
#include "PlayerbotAI.h"
#include "Battleground.h"
#include "Battlegrounds/Zones/BattlegroundWS.h"
#include "Battlegrounds/Zones/BattlegroundTP.h"
#include "Battlegrounds/Zones/BattlegroundAB.h"
#include "Battlegrounds/Zones/BattlegroundBFG.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Opcodes.h"
#include "Player.h"
#include "SpellAuraDefines.h"
#include "SpellMgr.h"
#include "SpellInfo.h"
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
    Plan PreparationPlan(Player* bot,Battleground* bg)
    {
        Plan plan;plan.objective=Objective::Prepare;plan.radius=1.5f;
        float orientation;
        bg->GetTeamStartLoc(bot->GetBGTeam(),plan.x,plan.y,plan.z,orientation);
        unsigned const side=bot->GetBGTeam()==ALLIANCE?0:1;
        float const* gate=nullptr;
        if(bg->GetTypeID(true)==BattlegroundTypeId::BATTLEGROUND_AB)
            gate=BG_AB_DoorPositions[side];
        else if(bg->GetTypeID(true)==BattlegroundTypeId::BATTLEGROUND_BFG)
            gate=GILNEAS_BG_DoorPositions[side*2];
        if(!gate)return plan;
        unsigned slot=0;
        for(auto const& entry:bg->GetPlayers())
        {
            if(entry.first==bot->GetGUID())break;
            Player* teammate=ObjectAccessor::FindPlayer(entry.first);
            if(teammate && teammate->GetBGTeam()==bot->GetBGTeam() &&
                teammate->GetSession() && teammate->GetSession()->IsBot())++slot;
        }
        RallyPoint const rally=GateRallyPoint(plan.x,plan.y,gate[0],gate[1],slot);
        plan.x=rally.x;plan.y=rally.y;plan.z=gate[2];
        bot->UpdateAllowedPositionZ(plan.x,plan.y,plan.z);
        return plan;
    }
    template<class ResourceBattleground>
    Plan BasePlan(Player* bot,ResourceBattleground* bg,unsigned count,float const positions[][4])
    {
        Plan plan;unsigned slot=0;
        unsigned const side=bot->GetBGTeam()==ALLIANCE?0:1;
        for(auto const& entry:bg->GetPlayers())
        {
            if(entry.first==bot->GetGUID())break;
            Player* teammate=ObjectAccessor::FindPlayer(entry.first);
            if(teammate && teammate->GetBGTeam()==bot->GetBGTeam() && teammate->GetSession() && teammate->GetSession()->IsBot())++slot;
        }
        unsigned const preferred=(slot+(side==0?0:2))%count;
        float best=-1000000.0f;unsigned selected=preferred;
        for(unsigned node=0;node<count;++node)
        {
            unsigned friends=0,enemies=0;
            for(auto const& entry:bg->GetPlayers())
                if(Player* player=ObjectAccessor::FindPlayer(entry.first))
                    if(player!=bot && player->IsAlive() && player->GetMap()==bot->GetMap() &&
                        player->GetDistance(positions[node][0],positions[node][1],positions[node][2])<30.0f)
                    {
                        if(player->GetBGTeam()==bot->GetBGTeam())++friends;else ++enemies;
                    }
            float priority=NodePriority(bg->GetNodeState(uint8(node)),side,node==preferred,
                bot->GetDistance(positions[node][0],positions[node][1],positions[node][2]),friends,enemies);
            if(priority>best){best=priority;selected=node;}
        }
        plan.x=positions[selected][0];plan.y=positions[selected][1];plan.z=positions[selected][2];
        unsigned const state=bg->GetNodeState(uint8(selected));
        if(CanAssaultNode(state,side))
        {
            plan.objective=Objective::AssaultBase;plan.radius=2.0f;
            GameObject* banner=bg->GetBGObject(selected*8+state);
            if(banner && banner->isSpawned())
            {
                plan.object=banner->GetGUID();Position(plan,banner);
                LockEntry const* lock=sLockStore.LookupEntry(banner->GetGOInfo()->GetLockId());
                plan.interactionSpell=lock?BannerOpeningSpell(lock->Type,lock->Index,MAX_LOCK_CASE):21651;
            }
        }
        else
        {
            plan.objective=Objective::DefendBase;plan.radius=6.0f;
            plan.x+=float(int(slot%3)-1)*5.0f;plan.y+=float(int(slot%2)*2-1)*4.0f;
        }
        return plan;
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
    if(bg->GetStatus()==STATUS_WAIT_JOIN)return PreparationPlan(bot,bg);
    switch(bg->GetTypeID(true))
    {
        case BattlegroundTypeId::BATTLEGROUND_WS:
            return FlagPlan(bot,static_cast<BattlegroundWS*>(bg),BG_WS_OBJECT_A_FLAG,BG_WS_OBJECT_H_FLAG,3646,3647);
        case BattlegroundTypeId::BATTLEGROUND_TP:
            return FlagPlan(bot,static_cast<BattlegroundTP*>(bg),BG_TP_OBJECT_A_FLAG,BG_TP_OBJECT_H_FLAG,5904,5905);
        case BattlegroundTypeId::BATTLEGROUND_AB:
            return BasePlan(bot,static_cast<BattlegroundAB*>(bg),BG_AB_DYNAMIC_NODES_COUNT,BG_AB_NodePositions);
        case BattlegroundTypeId::BATTLEGROUND_BFG:
            return BasePlan(bot,static_cast<BattlegroundBFG*>(bg),GILNEAS_BG_DYNAMIC_NODES_COUNT,GILNEAS_BG_NodePositions);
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
            if(plan.interactionSpell)
            {
                if(bot->IsNonMeleeSpellCasted(false,false,true))return false;
                if(!sSpellMgr->GetSpellInfo(plan.interactionSpell))return false;
                bot->StopMoving();bot->CastSpell(object,plan.interactionSpell,false);
                return true; // Native cast duration, range, damage interruption, and score checks.
            }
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
