/* This file is part of Project SkyFire. See LICENSE.md. */
#include "BotBattlegroundObjectives.h"
#include "BotBattlegroundPackets.h"
#include "BotAlteracValleyTactics.h"
#include "Battlegrounds/Zones/BattlegroundAV.h"
#include "Creature.h"
#include "engine/BotMovement.h"
#include "PlayerbotMgr.h"
#include "PlayerbotAI.h"
#include "Battleground.h"
#include "Battlegrounds/Zones/BattlegroundWS.h"
#include "Battlegrounds/Zones/BattlegroundTP.h"
#include "Battlegrounds/Zones/BattlegroundAB.h"
#include "Battlegrounds/Zones/BattlegroundBFG.h"
#include "Battlegrounds/Zones/BattlegroundEY.h"
#include "DBCStores.h"
#include "GameObject.h"
#include "Map.h"
#include "MotionMaster.h"
#include "MoveSpline.h"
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
    unsigned TeamSlot(Player* bot,Battleground* bg)
    {
        unsigned slot=0;
        for(auto const& entry:bg->GetPlayers())
        {
            if(entry.first==bot->GetGUID())break;
            Player* teammate=ObjectAccessor::FindPlayer(entry.first);
            if(teammate && teammate->GetBGTeam()==bot->GetBGTeam() &&
                teammate->GetSession() && teammate->GetSession()->IsBot())++slot;
        }
        return slot;
    }
    void Position(Plan& plan,WorldObject const* object)
    {
        if(object){plan.x=object->GetPositionX();plan.y=object->GetPositionY();plan.z=object->GetPositionZ();}
    }
    Plan PreparationPlan(Player* bot,Battleground* bg)
    {
        Plan plan;plan.objective=Objective::Prepare;plan.radius=1.5f;
        float orientation;
        bg->GetTeamStartLoc(bot->GetBGTeam(),plan.x,plan.y,plan.z,orientation);
        if(bg->GetTypeID(true)==BattlegroundTypeId::BATTLEGROUND_EY)
        {
            RallyPoint const point=BubbleRallyPoint(plan.x,plan.y,TeamSlot(bot,bg));
            plan.x=point.x;plan.y=point.y;plan.radius=0.8f;
            bot->UpdateAllowedPositionZ(plan.x,plan.y,plan.z);
            return plan;
        }
        unsigned const side=bot->GetBGTeam()==ALLIANCE?0:1;
        float const* gate=nullptr;
        if(bg->GetTypeID(true)==BattlegroundTypeId::BATTLEGROUND_AB)
            gate=BG_AB_DoorPositions[side];
        else if(bg->GetTypeID(true)==BattlegroundTypeId::BATTLEGROUND_BFG)
            gate=GILNEAS_BG_DoorPositions[side*2];
        else if(bg->GetTypeID(true)==BattlegroundTypeId::BATTLEGROUND_AV)
            gate=BG_AV_DoorPositons[side];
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
    Plan StormPlan(Player* bot,BattlegroundEY* bg)
    {
        Plan plan;
        bool const alliance=bot->GetBGTeam()==ALLIANCE;
        unsigned const slot=TeamSlot(bot,bg),team=bot->GetBGTeam();
        float sx,sy,sz,orientation;bg->GetTeamStartLoc(team,sx,sy,sz,orientation);
        if(bot->GetPositionZ()>1225.0f && bot->GetDistance2d(sx,sy)<100.0f)
        {
            // The spawn island's navmesh ends at this lip. Both landing points
            // were checked against the map's walkable mesh and tower corridors.
            plan.objective=Objective::ExitStart;plan.radius=1.0f;
            plan.x=alliance?2490.93f:1840.0f;plan.y=alliance?1597.07f:1540.0f;plan.z=alliance?1230.81f:1231.11f;
            if(bot->GetDistance(plan.x,plan.y,plan.z)<3.0f)
            {
                plan.x=alliance?2480.0f:1850.0f;plan.y=alliance?1597.0f:1540.0f;plan.z=alliance?1220.14f:1220.58f;
                bot->UpdateAllowedPositionZ(plan.x,plan.y,plan.z);plan.jump=true;
            }
            return plan;
        }
        unsigned owned=0;
        for(unsigned point=0;point<EY_POINTS_MAX;++point)if(bg->GetPointOwner(uint8(point))==team)++owned;
        Player* carrier=ObjectAccessor::FindPlayer(bg->GetFlagPickerGUID());
        if(carrier && carrier->GetMap()!=bot->GetMap())carrier=nullptr;
        if(carrier==bot)
        {
            plan.carrying=true;plan.objective=Objective::DeliverFlag;
            float nearest=1e9f;unsigned selected=alliance?DRAENEI_RUINS:BLOOD_ELF;
            unsigned const triggers[EY_POINTS_MAX]={TR_FEL_REAVER_POINT,TR_BLOOD_ELF_POINT,TR_DRAENEI_RUINS_POINT,TR_MAGE_TOWER_POINT};
            for(unsigned point=0;point<EY_POINTS_MAX;++point)
                if(bg->GetPointOwner(uint8(point))==team)
                    if(auto const* trigger=sAreaTriggerStore.LookupEntry(triggers[point]))
                    {
                        float distance=bot->GetDistance(trigger->x,trigger->y,trigger->z);
                        if(distance<nearest){nearest=distance;selected=point;}
                    }
            if(owned)
                if(auto const* trigger=sAreaTriggerStore.LookupEntry(triggers[selected]))
                {
                    plan.x=trigger->x;plan.y=trigger->y;plan.z=trigger->z;
                    plan.captureTrigger=triggers[selected];plan.radius=1.5f;return plan;
                }
            // Keep the flag while helping take a home tower if none are owned.
            plan.objective=Objective::CaptureTower;
            plan.x=BG_EY_TriggerPositions[selected][0];plan.y=BG_EY_TriggerPositions[selected][1];
            plan.z=BG_EY_TriggerPositions[selected][2];plan.radius=8.0f;return plan;
        }
        StormJob const job=AssignStormJob(slot);
        if(job==StormJob::Flag)
        {
            if(carrier)
            {
                plan.objective=carrier->GetBGTeam()==team?Objective::EscortCarrier:Objective::HuntCarrier;
                plan.focus=carrier->GetGUID();Position(plan,carrier);plan.radius=6.0f;return plan;
            }
            GameObject* flag=bg->GetFlagState()==BG_EY_FLAG_STATE_ON_GROUND?
                bot->GetMap()->GetGameObject(bg->GetDroppedFlagGUID()):bg->GetBGObject(BG_EY_OBJECT_FLAG_NETHERSTORM);
            if(flag && flag->isSpawned() && (bg->GetFlagState()==BG_EY_FLAG_STATE_ON_BASE || bg->GetFlagState()==BG_EY_FLAG_STATE_ON_GROUND))
            {
                plan.objective=bg->GetFlagState()==BG_EY_FLAG_STATE_ON_GROUND?Objective::RecoverFlag:Objective::TakeFlag;
                plan.object=flag->GetGUID();Position(plan,flag);plan.radius=2.0f;return plan;
            }
        }
        bool const hold=job==StormJob::HoldTower;
        unsigned const home=(alliance?2:0)+(slot%2);
        unsigned const preferred=!hold && owned>=2?(home+2)%EY_POINTS_MAX:home;
        float best=-1e9f;unsigned selected=preferred;
        for(unsigned point=0;point<EY_POINTS_MAX;++point)
        {
            unsigned friends=0,enemies=0;
            for(auto const& member:bg->GetPlayers())
                if(Player* other=ObjectAccessor::FindPlayer(member.first))
                    if(other!=bot && other->IsAlive() && other->GetMap()==bot->GetMap() &&
                        other->GetDistance(BG_EY_TriggerPositions[point][0],BG_EY_TriggerPositions[point][1],BG_EY_TriggerPositions[point][2])<35.0f)
                    {if(other->GetBGTeam()==team)++friends;else ++enemies;}
            float priority=StormTowerPriority(bg->GetPointOwner(uint8(point)),team,point==preferred,hold,owned,
                bot->GetDistance(BG_EY_TriggerPositions[point][0],BG_EY_TriggerPositions[point][1],BG_EY_TriggerPositions[point][2]),friends,enemies);
            if(priority>best){best=priority;selected=point;}
        }
        plan.objective=bg->GetPointOwner(uint8(selected))==team?Objective::DefendTower:Objective::CaptureTower;
        plan.x=BG_EY_TriggerPositions[selected][0]+float(int(slot%3)-1)*3.0f;
        plan.y=BG_EY_TriggerPositions[selected][1]+float(int(slot%2)*2-1)*3.0f;
        plan.z=BG_EY_TriggerPositions[selected][2];plan.radius=5.0f;
        return plan; // Presence drives the native tower capture bar; no banner click.
    }
    Plan AlteracPlan(Player* bot,BattlegroundAV* bg)
    {
        namespace AV=BotAlteracValleyTactics;
        static_assert(unsigned(POINT_NEUTRAL)==unsigned(AV::State::Neutral) &&
            unsigned(POINT_ASSAULTED)==unsigned(AV::State::Assaulted) &&
            unsigned(POINT_DESTROYED)==unsigned(AV::State::Destroyed) &&
            unsigned(POINT_CONTROLED)==unsigned(AV::State::Controlled),"Native AV node states changed");
        std::array<AV::Node,15> nodes;
        bool const alliance=bot->GetBGTeam()==ALLIANCE;
        unsigned const team=bot->GetBGTeam(),slot=TeamSlot(bot,bg);
        TeamId const enemy=alliance?TEAM_HORDE:TEAM_ALLIANCE;
        for(unsigned n=0;n<nodes.size();++n)
        {
            auto const* info=bg->GetNodeInfo(n);
            nodes[n].state=AV::State(info->State);nodes[n].owner=info->Owner;
            nodes[n].totalOwner=info->TotalOwner;nodes[n].previousOwner=info->PrevOwner;
            nodes[n].distance=bot->GetDistance(BG_AV_ObjectPos[n][0],BG_AV_ObjectPos[n][1],BG_AV_ObjectPos[n][2]);
        }
        int const selected=AV::Select(nodes,team,alliance,slot,bg->IsCaptainAlive(enemy));
        Plan plan;
        if(selected<0)
        {
            bool const captain=selected==-1;
            unsigned const location=alliance?(captain?AV_CPLACE_TRIGGER18:AV_CPLACE_TRIGGER19):
                (captain?AV_CPLACE_TRIGGER16:AV_CPLACE_TRIGGER17);
            plan.objective=captain?Objective::AttackCaptain:Objective::AttackGeneral;
            plan.x=BG_AV_CreaturePos[location][0];plan.y=BG_AV_CreaturePos[location][1];plan.z=BG_AV_CreaturePos[location][2];
            plan.focus=bg->GetLeaderGuid(enemy,captain);plan.radius=4.0f;
            if(Creature* leader=bot->GetMap()->GetCreature(plan.focus))Position(plan,leader);
            return plan;
        }
        AV::Action const action=AV::Read(nodes[selected],team);
        bool const tower=selected>=7;
        plan.objective=AV::CanOpen(action)?(tower?Objective::CaptureTower:Objective::CaptureGraveyard):
            (tower?Objective::DefendTower:Objective::DefendGraveyard);
        plan.x=BG_AV_ObjectPos[selected][0];plan.y=BG_AV_ObjectPos[selected][1];plan.z=BG_AV_ObjectPos[selected][2];
        plan.radius=tower?3.0f:6.0f;
        if(AV::CanOpen(action))
            if(GameObject* banner=bg->GetNodeBanner(BG_AV_Nodes(selected)))
                if(banner->isSpawned())
                {
                    plan.object=banner->GetGUID();Position(plan,banner);plan.radius=2.0f;
                    LockEntry const* lock=sLockStore.LookupEntry(banner->GetGOInfo()->GetLockId());
                    plan.interactionSpell=lock?BannerOpeningSpell(lock->Type,lock->Index,MAX_LOCK_CASE):21651;
                }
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
        case BattlegroundTypeId::BATTLEGROUND_EY:
            return StormPlan(bot,static_cast<BattlegroundEY*>(bg));
        case BattlegroundTypeId::BATTLEGROUND_AV:
            return AlteracPlan(bot,static_cast<BattlegroundAV*>(bg));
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
    if(plan.jump)
    {
        if(!BotMovement::CanMove(bot))return false;
        if(bot->GetMotionMaster()->GetCurrentMovementGeneratorType()==EFFECT_MOTION_TYPE &&
            bot->movespline && !bot->movespline->Finalized())return false;
        float const distance=bot->GetDistance2d(plan.x,plan.y),drop=bot->GetPositionZ()-plan.z;
        if(!std::isfinite(plan.z) || distance<2.0f || distance>20.0f || drop<2.0f || drop>20.0f)return false;
        bot->StopMoving();bot->GetMotionMaster()->Clear();
        bot->GetMotionMaster()->MoveJump(plan.x,plan.y,plan.z,12.0f,5.0f);
        return true;
    }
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
