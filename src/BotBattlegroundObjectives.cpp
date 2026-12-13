/* This file is part of Project SkyFire. See LICENSE.md. */
#include "BotBattlegroundObjectives.h"
#include "BotBattlegroundPackets.h"
#include "BotAlteracValleyTactics.h"
#include "BotStrandTactics.h"
#include "Battlegrounds/Zones/BattlegroundSA.h"
#include "TransportMgr.h"
#include "Transport.h"
#include "Vehicle.h"
#include "Spell.h"
#include <G3D/Quat.h>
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
#include "MoveSplineInit.h"
#include "PathGenerator.h"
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

    bool SiegeBoardable(Player* bot,Creature* vehicle)
    {
        if(!vehicle || !vehicle->GetVehicleKit())return false;
        return BotStrandTactics::CanBoard(vehicle->IsAlive(),bot->IsFriendlyTo(vehicle),
            vehicle->GetVehicleKit()->HasEmptySeat(0),vehicle->GetCharmerGUID()!=0,
            vehicle->HasFlag(UNIT_FIELD_FLAGS,UNIT_FLAG_NOT_SELECTABLE|UNIT_FLAG_NON_ATTACKABLE));
    }
    Creature* ReplacementDemolisher(Player* bot,BattlegroundSA* bg)
    {
        std::array<Player*,4> drivers{{nullptr,nullptr,nullptr,nullptr}};
        std::array<Creature*,8> vehicles{};
        std::array<bool,4> ready{};std::array<bool,8> available{};
        std::array<std::array<float,8>,4> distances{};
        for(auto const& member:bg->GetPlayers())
            if(Player* player=ObjectAccessor::FindPlayer(member.first))
                if(player->GetSession() && player->GetSession()->IsBot() && player->GetBGTeam()==bot->GetBGTeam())
                {
                    unsigned const slot=TeamSlot(player,bg);
                    if(slot>=drivers.size())continue;
                    drivers[slot]=player;
                    Unit* ridden=player->GetVehicleBase();
                    ready[slot]=player->IsAlive() && !player->IsBeingTeleported() &&
                        !(ridden && ridden->IsAlive() && ridden->GetEntry()==NPC_DEMOLISHER_SA);
                }
        for(unsigned n=0;n<vehicles.size();++n)
        {
            vehicles[n]=bot->GetMap()->GetCreature(bg->BgCreatures[BG_SA_DEMOLISHER_1+n]);
            available[n]=SiegeBoardable(bot,vehicles[n]);
            for(unsigned driver=0;driver<drivers.size();++driver)
                distances[driver][n]=drivers[driver] && vehicles[n]?drivers[driver]->GetDistance(vehicles[n]):1e9f;
        }
        auto const assignments=BotStrandTactics::ReplacementVehicles(ready,available,distances);
        unsigned const slot=TeamSlot(bot,bg);
        return slot<assignments.size() && assignments[slot]>=0?vehicles[unsigned(assignments[slot])]:nullptr;
    }
    GameObject* StrandObject(Player* bot,BattlegroundSA* bg,unsigned object)
    { return object<bg->BgObjects.size()?bot->GetMap()->GetGameObject(bg->BgObjects[object]):nullptr; }
    Unit* StrandThreat(Player* bot,BattlegroundSA* bg,WorldObject* anchor,bool attacker)
    {
        Unit* best=nullptr;float nearest=100.0f;
        unsigned first=attacker?BG_SA_GUN_1:BG_SA_DEMOLISHER_1,last=attacker?BG_SA_GUN_10:BG_SA_DEMOLISHER_8;
        for(unsigned n=first;n<=last;++n)
            if(Creature* target=bot->GetMap()->GetCreature(bg->BgCreatures[n]))
                if(target->IsAlive() && bot->IsValidAttackTarget(target))
                {
                    float const distance=anchor->GetDistance(target);
                    if(distance<nearest){nearest=distance;best=target;}
                }
        if(best)return best; // Defenders concentrate on demolishers, attackers on hostile guns.
        for(auto const& member:bg->GetPlayers())
            if(Player* target=ObjectAccessor::FindPlayer(member.first))
                if(target->GetMap()==bot->GetMap() && target->IsAlive() && target->GetBGTeam()!=bot->GetBGTeam() && bot->IsValidAttackTarget(target))
                {
                    float const distance=anchor->GetDistance(target);
                    if(distance<nearest){nearest=distance;best=target;}
                }
        return best;
    }
    Plan StrandDefenseStation(Player* bot,BattlegroundSA* bg,unsigned slot,bool active)
    {
        auto const station=BotStrandTactics::DefenderStation(slot);
        Plan plan;plan.objective=active?Objective::DefendSiege:Objective::Prepare;
        plan.x=station.x;plan.y=station.y;plan.z=station.z;plan.radius=1.25f;
        if(station.cannon>=0)
            if(Creature* cannon=bot->GetMap()->GetCreature(bg->BgCreatures[unsigned(station.cannon)]))
                if(cannon==bot->GetVehicleBase() || SiegeBoardable(bot,cannon))
                {
                    plan.vehicle=cannon->GetGUID();Position(plan,cannon);plan.radius=3.0f;
                    plan.objective=cannon==bot->GetVehicleBase()?Objective::DefendSiege:Objective::BoardSiege;
                }
        // A human-occupied gun leaves this bot at its own approach post.
        if(active)
            if(Unit* threat=StrandThreat(bot,bg,bot,false))plan.focus=threat->GetGUID();
        return plan;
    }
    Plan StrandObjectivePlan(Player* bot,BattlegroundSA* bg)
    {
        namespace SA=BotStrandTactics;
        static_assert(unsigned(SA::Green)==BG_SA_GREEN_GATE && unsigned(SA::Yellow)==BG_SA_YELLOW_GATE &&
            unsigned(SA::Blue)==BG_SA_BLUE_GATE && unsigned(SA::Red)==BG_SA_RED_GATE &&
            unsigned(SA::Purple)==BG_SA_PURPLE_GATE && unsigned(SA::Ancient)==BG_SA_ANCIENT_GATE,"Native siege gate order changed");
        Plan plan;unsigned const slot=TeamSlot(bot,bg);
        bool const attacking=bot->GetNativeTeamId()==bg->Attackers;
        if(!bg->IsSiegeRoundActive())
        {
            if(!attacking)return StrandDefenseStation(bot,bg,slot,false);
            plan.objective=Objective::Prepare;plan.holdPosition=true;Position(plan,bot);
            if(attacking)
                for(unsigned n=BG_SA_BOAT_ONE;n<=BG_SA_BOAT_TWO;++n)
                    if(GameObject* boat=StrandObject(bot,bg,n))
                        if(bot->m_movementInfo.transport.guid==boat->GetGUID() ||
                            (bot->GetPositionX()>1900 && bot->GetDistance(boat)<50))
                        {plan.objective=Objective::RideBoat;plan.boat=boat->GetGUID();break;}
            return plan; // Stay on the actual boat/start point through both native warmups.
        }
        std::array<bool,6> broken;
        for(unsigned n=0;n<broken.size();++n)broken[n]=bg->GetGateState(n)==BG_SA_GATE_DESTROYED;
        unsigned const gate=SA::NextGate(broken,slot%2);
        if(!attacking && !SA::InnerOpen(broken))return StrandDefenseStation(bot,bg,slot,true);
        Creature* ridden=bot->GetVehicleBase()?bot->GetVehicleBase()->ToCreature():nullptr;
        if(attacking && gate==SA::Relic)
        {
            plan.objective=Objective::TakeRelic;plan.radius=2.0f;
            if(GameObject* relic=StrandObject(bot,bg,BG_SA_TITAN_RELIC)){Position(plan,relic);plan.object=relic->GetGUID();}
            return plan;
        }
        if(attacking && SA::AttackJob(slot)==SA::Job::Driver)
        {
            Creature* vehicle=ridden && ridden->IsAlive() && ridden->GetEntry()==NPC_DEMOLISHER_SA?ridden:nullptr;
            if(!vehicle)vehicle=ReplacementDemolisher(bot,bg);
            if(vehicle)
            {
                plan.vehicle=vehicle->GetGUID();
                if(vehicle!=ridden){plan.objective=Objective::BoardSiege;Position(plan,vehicle);plan.radius=3.0f;return plan;}
                plan.objective=Objective::BombardGate;plan.radius=2.0f;
                plan.x=BG_SA_ObjSpawnlocs[gate][0]+16.0f;plan.y=BG_SA_ObjSpawnlocs[gate][1];plan.z=BG_SA_ObjSpawnlocs[gate][2];
                vehicle->UpdateAllowedPositionZ(plan.x,plan.y,plan.z);
                if(GameObject* target=StrandObject(bot,bg,gate))plan.object=target->GetGUID();
                return plan;
            }
        }
        if(attacking && SA::AttackJob(slot)==SA::Job::Graveyard)
        {
            std::array<bool,3> ours;
            for(unsigned n=0;n<3;++n)ours[n]=bg->GetGraveyardOwner(n+2)==unsigned(bg->Attackers);
            int const graveyard=SA::Graveyard(broken,ours,slot-4);
            if(graveyard>=0)
            {
                unsigned const flag=graveyard==BG_SA_RIGHT_CAPTURABLE_GY?BG_SA_RIGHT_FLAG:
                    graveyard==BG_SA_LEFT_CAPTURABLE_GY?BG_SA_LEFT_FLAG:BG_SA_CENTRAL_FLAG;
                plan.objective=Objective::CaptureGraveyard;plan.radius=2.0f;
                if(GameObject* banner=StrandObject(bot,bg,flag))
                {
                    Position(plan,banner);plan.object=banner->GetGUID();
                    LockEntry const* lock=sLockStore.LookupEntry(banner->GetGOInfo()->GetLockId());
                    plan.interactionSpell=lock?BannerOpeningSpell(lock->Type,lock->Index,MAX_LOCK_CASE):21651;
                }
                return plan;
            }
        }
        plan.objective=Objective::DefendSiege;plan.radius=6.0f;
        unsigned const point=gate==SA::Relic?BG_SA_TITAN_RELIC:gate;
        plan.x=BG_SA_ObjSpawnlocs[point][0]+(attacking?24.0f:16.0f);
        plan.y=BG_SA_ObjSpawnlocs[point][1]+float(int(slot%3)-1)*5.0f;plan.z=BG_SA_ObjSpawnlocs[point][2];
        if(!attacking)
        {
            auto const offset=SA::DefenderLineOffset(slot);
            plan.x+=point==BG_SA_TITAN_RELIC?-offset.x:offset.x;
            plan.y=BG_SA_ObjSpawnlocs[point][1]+offset.y;plan.radius=1.25f;
        }
        bot->UpdateAllowedPositionZ(plan.x,plan.y,plan.z);
        if(Unit* target=StrandThreat(bot,bg,bot,attacking))plan.focus=target->GetGUID();
        return plan;
    }
    Plan StrandPlan(Player* bot,BattlegroundSA* bg)
    {
        Plan plan=StrandObjectivePlan(bot,bg);
        if(!bg->IsSiegeRoundActive() || plan.holdPosition || plan.boat || plan.objective==Objective::BoardSiege)return plan;
        // The static mesh retains the closed destructible gate. Walk only the
        // short breach after native destruction, with physical LOS and ground checks.
        for(unsigned gate=0;gate<6;++gate)
        {
            float const gx=BG_SA_ObjSpawnlocs[gate][0],gy=BG_SA_ObjSpawnlocs[gate][1];
            if(!BotStrandTactics::NeedsBreach(bg->GetGateState(gate)==BG_SA_GATE_DESTROYED,gate,
                bot->GetPositionX(),gx,plan.x,bot->GetExactDist2d(gx,gy)))continue;
            float const x=gx-BotStrandTactics::BreachExit(gate),y=gy;float z=BG_SA_ObjSpawnlocs[gate][2];
            bot->UpdateAllowedPositionZ(x,y,z);
            if(std::fabs(z-bot->GetPositionZ())>15.0f || !bot->IsWithinLOS(x,y,z+2.0f))continue;
            plan.x=x;plan.y=y;plan.z=z;plan.radius=2.0f;plan.crossing=true;
            plan.object=0;plan.interactionSpell=0;plan.focus=0;return plan;
        }
        return plan;
    }
    void BroadcastBoatMovement(Player* bot)
    {
        WorldPacket packet(SMSG_PLAYER_MOVE,96);bot->WriteMovementInfo(packet);
        bot->SendMessageToSet(&packet,false);
    }
    bool FollowStrandBoat(Player* bot,GameObject* object)
    {
        Transport* boat=object->ToTransport();if(!boat)return false;
        if(bot->GetTransport()!=boat)
        {
            if(bot->GetTransport())return false;
            float x,y,z,o;bot->GetPosition(x,y,z,o);boat->CalculatePassengerOffset(x,y,z,&o);
            if(!BotStrandTactics::ValidBoatOffset(x,y,z))return false;
            bot->StopMoving();bot->GetMotionMaster()->Clear();
            bot->m_movementInfo.transport.pos.Relocate(x,y,z,o);
            bot->m_movementInfo.transport.time=boat->GetTransportPathProgress();
            boat->AddPassenger(bot);
        }
        // The native transport relocates registered passengers each map tick.
        // GetTransGUID now supplies the real boat ID in movement broadcasts.
        BroadcastBoatMovement(bot);return bot->GetTransport()==boat && bot->GetTransGUID()==boat->GetGUID();
    }
    bool SiegeCast(Player* bot,Creature* vehicle,uint32 spellId,WorldObject* target)
    {
        SpellInfo const* info=sSpellMgr->GetSpellInfo(spellId);
        if(!target || !info || !vehicle->HasSpell(spellId) || vehicle->HasSpellCooldown(spellId) ||
            vehicle->IsNonMeleeSpellCasted(false) || bot->GetCharm()!=vehicle ||
            !vehicle->GetVehicleKit() || vehicle->GetVehicleKit()->GetPassenger(0)!=bot)return false;
        // Trajectory wrappers can have an unlimited DBC range, and self-area
        // rams need no explicit target for CheckPetCast to succeed. Check the
        // intended target before either case can stop the driver's approach.
        float const distance=vehicle->GetExactDist(target);
        float maxRange=info->GetMaxRange(false,vehicle);
        float const minRange=info->GetMinRange(false);
        for(auto const& effect:info->Effects)
            if(effect.TriggerSpell)
                if(SpellInfo const* payload=sSpellMgr->GetSpellInfo(effect.TriggerSpell))
                {
                    float const payloadRange=payload->GetMaxRange(false,vehicle);
                    if(payloadRange>0.0f)maxRange=std::min(maxRange,payloadRange);
                }
        if(!std::isfinite(distance) || !std::isfinite(maxRange) || maxRange<=0.0f ||
            distance>maxRange || distance<minRange || !vehicle->IsWithinLOSInMap(target))return false;
        SpellCastTargets targets;targets.SetSrc(*vehicle);targets.SetDst(*target);
        if((info->ExplicitTargetMask&TARGET_FLAG_GAMEOBJECT_MASK) && target->ToGameObject())targets.SetGOTarget(target->ToGameObject());
        if((info->ExplicitTargetMask&TARGET_FLAG_UNIT_MASK) && target->ToUnit())targets.SetUnitTarget(target->ToUnit());
        if(info->HasTargetType(TARGET_DEST_TRAJ))
        {
            float const distance=vehicle->GetExactDist2d(target);
            targets.SetElevation(std::atan2(target->GetPositionZ()-vehicle->GetPositionZ(),distance)+0.25f);
            targets.SetSpeed(30.0f);
        }
        vehicle->SetInFront(target); // Facing alone must not create a moving spline that rejects cast-time shots.
        Spell* spell=new Spell(vehicle,info,TRIGGERED_NONE);spell->m_targets=targets;
        if(spell->CheckPetCast(nullptr)!=SpellCastResult::SPELL_CAST_OK){spell->finish(false);delete spell;return false;}
        spell->prepare(&spell->m_targets);vehicle->AddCreatureSpellCooldown(spellId);return true;
    }
    bool MoveStrandGround(Unit* mover,Plan const& plan)
    {
        static_assert(PATHFIND_NORMAL==1 && PATHFIND_INCOMPLETE==4,"Native path flags changed");
        Movement::PointsArray corridor;
        if(plan.crossing)
        {
            // The planner authorizes this bounded span only after native gate destruction.
            if(mover->GetExactDist2d(plan.x,plan.y)>76.0f)return false;
            corridor.push_back(G3D::Vector3(mover->GetPositionX(),mover->GetPositionY(),mover->GetPositionZ()));
            corridor.push_back(G3D::Vector3(plan.x,plan.y,plan.z));
        }
        else
        {
            PathGenerator path(mover);path.SetUseStraightPath(true,true);
            bool const ok=path.CalculatePath(plan.x,plan.y,plan.z);
            if(!BotStrandTactics::GroundRouteUsable(ok,unsigned(path.GetPathType()),unsigned(path.GetPath().size())))return false;
            corridor=path.GetPath();
        }
        Movement::PointsArray ground;
        ground.push_back(G3D::Vector3(mover->GetPositionX(),mover->GetPositionY(),mover->GetPositionZ()));
        // Follow terrain between every polygon crossing, including short gate breaches.
        // Never let MoveTo regenerate a failed path and fall back to a straight line.
        bool blocked=false;
        for(auto const& end:corridor)
        {
            G3D::Vector3 const start=ground.back();
            float const length=(end-start).length();
            if(!std::isfinite(length) || length>1500.0f)return false;
            unsigned const steps=std::max(1u,unsigned(std::ceil(length/2.0f)));
            for(unsigned step=1;step<=steps;++step)
            {
                G3D::Vector3 next=start.lerp(end,float(step)/float(steps));
                float const expectedZ=next.z;
                mover->UpdateAllowedPositionZ(next.x,next.y,next.z);
                if(!std::isfinite(next.x) || !std::isfinite(next.y) || !std::isfinite(next.z) || std::fabs(next.z-expectedZ)>3.0f){blocked=true;break;}
                G3D::Vector3 const& previous=ground.back();
                float const dx=next.x-previous.x,dy=next.y-previous.y;
                float const horizontal=std::sqrt(dx*dx+dy*dy);
                if(!BotStrandTactics::GroundStepUsable(horizontal,next.z-previous.z)){blocked=true;break;}
                // Include dynamic gate collision and static stone walls. Check both
                // sides of the track as well as its center at chassis height.
                float const sideX=horizontal>0.01f?-dy/horizontal:0.0f;
                float const sideY=horizontal>0.01f?dx/horizontal:0.0f;
                float const clearance=mover->ToCreature()?1.0f:0.3f;
                for(int side=-1;side<=1;++side)
                {
                    float const ox=sideX*clearance*float(side),oy=sideY*clearance*float(side);
                    if(!mover->GetMap()->isInLineOfSight(previous.x+ox,previous.y+oy,previous.z+1.0f,
                        next.x+ox,next.y+oy,next.z+1.0f,mover->GetPhaseMask())){blocked=true;break;}
                }
                if(blocked)break;
                ground.push_back(next);
                if(ground.size()>2048){blocked=true;break;}
            }
            if(blocked)break;
        }
        // An obstruction later in the corridor must not cancel its safe approach.
        // Follow only the validated prefix and replan from its end.
        G3D::Vector3 const& end=ground.back();
        if(mover->GetExactDistSq(end.x,end.y,end.z)<1.0f)return false;
        mover->SetWalk(false);mover->GetMotionMaster()->Clear();
        mover->GetMotionMaster()->MovePoint(EVENT_CHARGE_PREPATH,end.x,end.y,end.z,false);
        Movement::MoveSplineInit init(mover);init.MovebyPath(ground);init.SetWalk(false);init.Launch();
        return true;
    }
    bool StrandInteract(Player* bot,Plan const& plan)
    {
        auto* bg=static_cast<BattlegroundSA*>(bot->GetBattleground());
        if(plan.boat)
        {
            if(GameObject* boat=bot->GetMap()->GetGameObject(plan.boat))return FollowStrandBoat(bot,boat);
            return false;
        }
        if(bot->GetTransport() && bg->IsSiegeRoundActive())
            for(unsigned n=BG_SA_BOAT_ONE;n<=BG_SA_BOAT_TWO;++n)
                if(bot->GetTransport()->GetGUID()==bg->BgObjects[n])
                {bot->GetTransport()->RemovePassenger(bot);BroadcastBoatMovement(bot);break;}
        Creature* ridden=bot->GetVehicleBase()?bot->GetVehicleBase()->ToCreature():nullptr;
        if(ridden)
        {
            bool const cannon=ridden->GetEntry()==NPC_ANTI_PERSONNAL_CANNON;
            bool const allowed=BotStrandTactics::CanUseSiegeInPhase(bg->IsSiegeRoundActive(),bot->GetNativeTeamId()!=bg->Attackers,cannon);
            if(!allowed || plan.vehicle!=ridden->GetGUID() || !ridden->IsAlive())
            {bot->ExitVehicle();return true;}
            if(ridden->GetEntry()==NPC_ANTI_PERSONNAL_CANNON)
            {
                if(bg->IsSiegeRoundActive())
                    if(Unit* target=ObjectAccessor::GetUnit(*bot,plan.focus))
                        if(target->IsAlive() && bot->IsValidAttackTarget(target) && ridden->IsWithinLOSInMap(target))SiegeCast(bot,ridden,96212,target);
                return true;
            }
            if(ridden->GetEntry()!=NPC_DEMOLISHER_SA)return false;
            if(ridden->IsNonMeleeSpellCasted(false))return true;
            bool const driving=ridden->GetMotionMaster()->GetCurrentMovementGeneratorType()==POINT_MOTION_TYPE && ridden->movespline && !ridden->movespline->Finalized();
            if(!driving && !plan.crossing)
                if(GameObject* gate=bot->GetMap()->GetGameObject(plan.object))
                    if(gate->GetGOValue()->Building.Health && (SiegeCast(bot,ridden,60206,gate) || SiegeCast(bot,ridden,52338,gate)))return true;
            if(ridden->GetDistance(plan.x,plan.y,plan.z)>3.0f)
            {
                // Finish the validated prefix before planning its continuation.
                if(!driving && !MoveStrandGround(ridden,plan))
                {ridden->StopMoving();ridden->GetMotionMaster()->Clear();}
                return true;
            }
            ridden->StopMoving();ridden->RemoveUnitMovementFlag(MOVEMENTFLAG_MASK_MOVING);ridden->GetMotionMaster()->Clear();
            if(GameObject* gate=bot->GetMap()->GetGameObject(plan.object))
                if(gate->GetGOValue()->Building.Health && !SiegeCast(bot,ridden,60206,gate))SiegeCast(bot,ridden,52338,gate);
            return true;
        }
        if(plan.vehicle)
            if(Creature* vehicle=bot->GetMap()->GetCreature(plan.vehicle))
                if(BotStrandTactics::CanUseSiegeInPhase(bg->IsSiegeRoundActive(),bot->GetNativeTeamId()!=bg->Attackers,
                    vehicle->GetEntry()==NPC_ANTI_PERSONNAL_CANNON) && bot->IsWithinDistInMap(vehicle,4.0f) &&
                    bot->IsWithinLOSInMap(vehicle) && SiegeBoardable(bot,vehicle))
                {
                    bot->RemoveAurasByType(SPELL_AURA_MOUNTED);bot->StopMoving();bot->GetMotionMaster()->Clear();
                    vehicle->HandleSpellClick(bot,0);return true;
                }
        if(!bg->IsSiegeRoundActive())return false;
        if(plan.crossing && !plan.vehicle && !bot->IsInCombat() && !bot->IsNonMeleeSpellCasted(false))
        {
            if(bot->GetDistance(plan.x,plan.y,plan.z)>plan.radius)
            {
                bool const moving=bot->GetMotionMaster()->GetCurrentMovementGeneratorType()==POINT_MOTION_TYPE && bot->movespline && !bot->movespline->Finalized();
                if(!moving)
                {
                    bot->RemoveAurasByType(SPELL_AURA_MOUNTED);
                    if(!MoveStrandGround(bot,plan)){bot->StopMoving();bot->GetMotionMaster()->Clear();}
                }
            }
            return true;
        }
        return false;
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
    if(bg->GetTypeID(true)==BattlegroundTypeId::BATTLEGROUND_SA)return StrandPlan(bot,static_cast<BattlegroundSA*>(bg));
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
        !bot->GetBattleground())return false;
    if(bot->GetBattleground()->GetTypeID(true)==BattlegroundTypeId::BATTLEGROUND_SA)
    {
        if(StrandInteract(bot,plan))return true;
        if(!static_cast<BattlegroundSA*>(bot->GetBattleground())->IsSiegeRoundActive())return false;
    }
    if(bot->GetBattleground()->GetStatus()!=STATUS_IN_PROGRESS)return false;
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
