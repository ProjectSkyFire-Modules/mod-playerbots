/* This file is part of Project SkyFire. See LICENSE.md. */
#include "BotBattlegroundMgr.h"
#include "BotBattlegroundPackets.h"
#include "BotBattlegroundObjectives.h"
#include "BotSocialMgr.h"
#include "PlayerbotMgr.h"
#include "PlayerbotAI.h"
#include "Battleground.h"
#include "BattlegroundMgr.h"
#include "Battlegrounds/Zones/BattlegroundEY.h"
#include "Battlegrounds/Zones/BattlegroundAV.h"
#include "Battlegrounds/Zones/BattlegroundSA.h"
#include "Vehicle.h"
#include "BattlegroundQueue.h"
#include "BattlegroundBotPolicy.h"
#include "Config.h"
#include "Creature.h"
#include "PathGenerator.h"
#include "DBCStores.h"
#include "Group.h"
#include "LFGMgr.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Opcodes.h"
#include "Player.h"
#include "SpellAuraDefines.h"
#include "WorldPacket.h"
#include "World.h"
#include "WorldSession.h"
#include "Timer.h"
#include <algorithm>
#include <map>
#include <sstream>
#include <vector>

namespace
{
    struct Seed
    {
        BattlegroundQueueTypeId queue;
        BattlegroundTypeId type;
        PvPDifficultyEntry const* bracket;
        uint32 maximum;
    };
    using Key=std::pair<uint32,uint32>; // Queue type and native level bracket.
    bool Human(Player* player)
    {
        return player && player->IsInWorld() && player->GetSession() && !player->GetSession()->IsBot();
    }
    bool HumanIn(Battleground* bg)
    {
        if (!bg) return false;
        for (auto const& member:bg->GetPlayers())
            if (Human(ObjectAccessor::FindPlayer(member.first))) return true;
        return false;
    }
    bool HumanInvited(BattlegroundQueue& queue, uint32 instance)
    {
        if(!instance)return false;
        for(auto const& entry:queue.m_QueuedPlayers)
            if(entry.second.GroupInfo && entry.second.GroupInfo->IsInvitedToBGInstanceGUID==instance &&
                Human(ObjectAccessor::FindPlayer(entry.first)))return true;
        return false;
    }
    bool HumanEntering(Battleground* bg)
    {
        if(!bg)return false;
        // Accepting an invitation removes the human from the queue before
        // worldport ACK adds them to the instance. The in-world snapshot and
        // FindPlayer both omit that player during the loading screen.
        for(auto const& entry:sWorld->GetAllSessions())
        {
            WorldSession* session=entry.second;
            Player* player=session && !session->IsBot()?session->GetPlayer():nullptr;
            if(player && player->IsBeingTeleported() &&
                player->GetBattlegroundId()==bg->GetInstanceID())return true;
        }
        return false;
    }
    void Respond(Player* bot, BattlegroundQueueTypeId queue, bool enter)
    {
        uint32 slot=bot->GetBattlegroundQueueIndex(queue);
        if (slot>=PLAYER_MAX_BATTLEGROUND_QUEUES) return;
        WorldPacket packet(CMSG_BATTLEFIELD_PORT,24);
        BotBattlegroundPackets::Port(packet,slot,enter);
        bot->GetSession()->HandleBattleFieldPortOpcode(packet);
    }
}

BotBattlegroundMgr* BotBattlegroundMgr::instance() { static BotBattlegroundMgr value;return &value; }
void BotBattlegroundMgr::LoadConfig()
{
    _enabled=sConfigMgr->GetBoolDefault("Playerbots.Battlegrounds.Enable",false);
    _createMissing=sConfigMgr->GetBoolDefault("Playerbots.Battlegrounds.CreateMissingBots",false);
    _interval=uint32(std::max(1000,sConfigMgr->GetIntDefault("Playerbots.Battlegrounds.CheckInterval",1000)));
    _maximum=uint32(std::max(0,std::min(160,sConfigMgr->GetIntDefault("Playerbots.Battlegrounds.MaxBots",160))));
    _humanQueueDelay=uint32(std::max(0,std::min(86400,sConfigMgr->GetIntDefault("Playerbots.Battlegrounds.HumanQueueDelay",180))))*1000;
    _timer=_interval;
}
bool BotBattlegroundMgr::Owns(uint64 guid) const { return _queued.count(guid)||_matches.count(guid); }
bool BotBattlegroundMgr::NeedsFullActivity(uint64 guid) const { return Owns(guid)||_reserves.count(guid); }
BotBattlegroundTactics::Plan const* BotBattlegroundMgr::GetPlan(uint64 guid) const
{
    auto it=_plans.find(guid);return it==_plans.end()?nullptr:&it->second;
}
bool BotBattlegroundMgr::Eligible(Player* bot) const
{
    return bot && bot->IsInWorld() && bot->IsAlive() && bot->GetSession() && bot->GetSession()->IsBot() &&
        (sPlayerbotMgr->IsRandomBot(bot->GetGUID()) || _reserves.count(bot->GetGUID())) &&
        sPlayerbotMgr->IsBotAccount(bot->GetSession()->GetAccountId()) &&
        sPlayerbotMgr->IsBattlegroundInitReady(bot->GetGUID()) &&
        !sBotSocialMgr->IsCharterParticipant(bot->GetGUID()) && !Owns(bot->GetGUID()) &&
        !bot->GetGroup() && !bot->GetGroupInvite() && !bot->IsInCombat() && !bot->InBattleground() &&
        !bot->InBattlegroundQueue() && !bot->IsBeingTeleported() && !bot->IsInFlight() && !bot->GetTransport() &&
        !bot->GetMap()->Instanceable() && sLFGMgr->GetState(bot->GetGUID())==lfg::LFG_STATE_NONE;
}
std::string BotBattlegroundMgr::Status() const
{
    std::ostringstream out;out<<"enabled="<<_enabled<<", requires human=1, full teams=1, normal factions=1, create missing="<<_createMissing
        <<", human queues="<<_humanQueues<<", queued bots="<<_queued.size()<<", in matches="<<_matches.size()
        <<", reserve logins="<<_reserves.size()<<", joins/entries/withdrawals="<<_joins<<'/'<<_entries<<'/'<<_withdrawals
        <<", human queue delay="<<_humanQueueDelay/1000<<"s, delayed queues="<<_delayedQueues
        <<", next fill in="<<(_nextFillDelay+999)/1000<<"s";
    std::unordered_set<uint32> instances;
    for(auto const& entry:_matches)
        if(Player* bot=ObjectAccessor::FindPlayer(entry.first))
            if(Battleground* bg=bot->GetBattleground())
                if(instances.insert(bg->GetInstanceID()).second)
                {
                    out<<"\nBG objectives: instance="<<bg->GetInstanceID()<<", type="<<uint32(bg->GetTypeID(true))
                        <<", plans="<<_plans.size()<<", players A/H="<<bg->GetPlayersCountByTeam(ALLIANCE)<<'/'<<bg->GetPlayersCountByTeam(HORDE)
                        <<", minimum="<<bg->GetMinPlayersPerTeam()<<", client close ms="<<bg->GetClientCloseTime()
                        <<", score A/H="<<bg->GetTeamScore(TEAM_ALLIANCE)<<'/'<<bg->GetTeamScore(TEAM_HORDE);
                    unsigned alive=0,dead=0,ghosts=0,waiting=0,queued=0;
                    for(auto const& member:bg->GetPlayers())
                        if(Player* player=ObjectAccessor::FindPlayer(member.first))
                            if(player->GetSession() && player->GetSession()->IsBot())
                            {
                                if(player->IsAlive())++alive;else ++dead;
                                ghosts+=player->HasFlag(PLAYER_FIELD_PLAYER_FLAGS,PLAYER_FLAGS_GHOST);
                                waiting+=player->HasAura(SPELL_WAITING_FOR_RESURRECT);
                                queued+=bg->IsPlayerInResurrectQueue(player->GetGUID());
                            }
                    out<<", bot resurrection alive/dead/ghost/waiting/queued="<<alive<<'/'<<dead<<'/'<<ghosts<<'/'<<waiting<<'/'<<queued;
                    if(bg->GetTypeID(true)==BattlegroundTypeId::BATTLEGROUND_EY)
                    {
                        auto* eye=static_cast<BattlegroundEY*>(bg);unsigned a=0,h=0;
                        for(unsigned point=0;point<EY_POINTS_MAX;++point)
                        {a+=eye->GetPointOwner(uint8(point))==ALLIANCE;h+=eye->GetPointOwner(uint8(point))==HORDE;}
                        out<<", towers A/H="<<a<<'/'<<h<<", flag state="<<unsigned(eye->GetFlagState())
                            <<", flag carrier="<<eye->GetFlagPickerGUID();
                    }
                    else if(bg->GetTypeID(true)==BattlegroundTypeId::BATTLEGROUND_AV)
                    {
                        auto* av=static_cast<BattlegroundAV*>(bg);unsigned a=0,h=0,burnA=0,burnH=0,assaults=0;
                        for(unsigned node=0;node<BG_AV_NODES_MAX;++node)
                        {
                            auto const* info=av->GetNodeInfo(node);
                            if(node<7 && info->State==POINT_CONTROLED){a+=info->Owner==ALLIANCE;h+=info->Owner==HORDE;}
                            if(node>=7 && info->State==POINT_DESTROYED){burnA+=node<11;burnH+=node>=11;}
                            assaults+=info->State==POINT_ASSAULTED;
                        }
                        out<<", AV reinforcements A/H="<<av->GetReinforcements(TEAM_ALLIANCE)<<'/'<<av->GetReinforcements(TEAM_HORDE)
                            <<", graveyards A/H="<<a<<'/'<<h<<", towers destroyed A/H="<<burnA<<'/'<<burnH
                            <<", assaults="<<assaults<<", captains alive A/H="<<av->IsCaptainAlive(TEAM_ALLIANCE)<<'/'<<av->IsCaptainAlive(TEAM_HORDE);
                    }
                    else if(bg->GetTypeID(true)==BattlegroundTypeId::BATTLEGROUND_SA)
                    {
                        auto* strand=static_cast<BattlegroundSA*>(bg);
                        out<<", SA attacker="<<(strand->Attackers==TEAM_ALLIANCE?"A":"H")
                            <<", round state="<<unsigned(strand->GetSiegeStatus())<<", elapsed ms="<<strand->GetSiegeElapsed()
                            <<", remaining ms="<<strand->GetSiegeRemaining()<<", gates=";
                        for(unsigned n=0;n<6;++n)out<<unsigned(strand->GetGateState(n))<<(n==5?';':',');
                        out<<" graveyards R/L/C="<<strand->GetGraveyardOwner(2)<<'/'<<strand->GetGraveyardOwner(3)<<'/'<<strand->GetGraveyardOwner(4)
                            <<", "<<strand->GetBoatDebugStatus();
                    }
                    else out<<", carriers A/H="<<bg->GetFlagPickerGUID(TEAM_ALLIANCE)<<'/'<<bg->GetFlagPickerGUID(TEAM_HORDE);
                }
    for(auto const& item:_plans)
        if(item.second.vehicle)
            if(Player* bot=ObjectAccessor::FindPlayer(item.first))
                if(Creature* vehicle=bot->GetMap()->GetCreature(item.second.vehicle))
                    if(vehicle->GetEntry()==NPC_DEMOLISHER_SA)
                    {
                        PathGenerator path(vehicle);path.SetUseStraightPath(true,true);
                        bool const ok=path.CalculatePath(item.second.x,item.second.y,item.second.z);
                        out<<"\nSiege path: driver="<<bot->GetName()<<", vehicle="<<vehicle->GetGUIDLow()
                            <<", position="<<vehicle->GetPositionX()<<','<<vehicle->GetPositionY()<<','<<vehicle->GetPositionZ()
                            <<", path="<<ok<<'/'<<unsigned(path.GetPathType())<<'/'<<path.GetPath().size()
                            <<", ignore pathfinding="<<vehicle->HasUnitState(UNIT_STATE_IGNORE_PATHFINDING);
                    }
    return out.str();
}
void BotBattlegroundMgr::Update(uint32 diff)
{
    _timer+=diff;if(_timer<_interval)return;_timer=0;
    bool const enabled=_enabled && _maximum && sPlayerbotMgr->IsRandomBotsEnabled();
    std::map<Key,Seed> seeds;
    uint32 const now=getMSTime();
    _queueDelay.BeginScan();
    if (enabled)
        for (uint64 guid:sPlayerbotMgr->GetRealPlayerGuids())
        {
            Player* player=ObjectAccessor::FindPlayer(guid);if(!Human(player)||player->InBattleground())continue;
            for (uint32 slot=0;slot<PLAYER_MAX_BATTLEGROUND_QUEUES;++slot)
            {
                auto queueId=player->GetBattlegroundQueueTypeId(slot);if(queueId==BATTLEGROUND_QUEUE_NONE)continue;
                GroupQueueInfo info;
                if(!sBattlegroundMgr->GetBattlegroundQueue(queueId).GetPlayerGroupInfoData(guid,&info) ||
                    info.IsRated || info.ArenaType || info.IsInvitedToBGInstanceGUID)continue;
                auto type=BattlegroundMgr::BGTemplateId(queueId);Battleground* bg=sBattlegroundMgr->GetBattlegroundTemplate(type);
                if(!bg||bg->isArena()||player->getLevel()<bg->GetMinLevel()||player->getLevel()>bg->GetMaxLevel())continue;
                auto bracket=GetBattlegroundBracketByLevel(bg->GetMapId(),player->getLevel());if(!bracket)continue;
                Key const key{uint32(queueId),uint32(bracket->GetBracketId())};
                _queueDelay.Observe(key,info.JoinTime,now);
                seeds.emplace(key,Seed{queueId,type,bracket,bg->GetMaxPlayersPerTeam()});
            }
        }
    _queueDelay.EndScan();
    _humanQueues=uint32(seeds.size());
    _delayedQueues=0;_nextFillDelay=0;
    for(auto const& seed:seeds)
        if(uint32 const remaining=_queueDelay.Remaining(seed.first,now,_humanQueueDelay))
        {
            ++_delayedQueues;
            if(!_nextFillDelay || remaining<_nextFillDelay)_nextFillDelay=remaining;
        }
    for (auto it=_queued.begin();it!=_queued.end();)
    {
        Player* bot=ObjectAccessor::FindPlayerInOrOutOfWorld(it->first);auto queueId=BattlegroundQueueTypeId(it->second);
        if(!bot||!bot->GetSession()||!bot->GetSession()->IsBot()){it=_queued.erase(it);continue;}
        if(bot->IsBeingTeleported()){++it;continue;}
        GroupQueueInfo info;auto& queue=sBattlegroundMgr->GetBattlegroundQueue(queueId);
        if(!queue.GetPlayerGroupInfoData(bot->GetGUID(),&info))
        {bot->RemoveBattlegroundQueueId(queueId);it=_queued.erase(it);continue;}
        auto type=BattlegroundMgr::BGTemplateId(queueId);
        Battleground* invited=info.IsInvitedToBGInstanceGUID?sBattlegroundMgr->GetBattleground(info.IsInvitedToBGInstanceGUID,type):nullptr;
        if(BattlegroundBotPolicy::CanEnter(enabled,invited!=nullptr,HumanIn(invited)))
        {
            uint32 instance=invited->GetInstanceID();Respond(bot,queueId,true);
            // Socketless sessions cannot send a worldport ACK. Complete the
            // same native teleport handler used by other bot instance joins.
            if(bot->IsBeingTeleported())bot->GetSession()->FinalizeBotTeleport();
            if(bot->GetBattlegroundId()==instance){_matches[bot->GetGUID()]=instance;++_entries;it=_queued.erase(it);continue;}
        }
        Battleground* bg=sBattlegroundMgr->GetBattlegroundTemplate(type);
        auto bracket=bg?GetBattlegroundBracketByLevel(bg->GetMapId(),bot->getLevel()):nullptr;
        bool waiting=bracket && seeds.count(Key{uint32(queueId),uint32(bracket->GetBracketId())});
        // An invitation alone is insufficient: bots wait for a real entrant.
        // If that human leaves the queue instead, withdraw the owned bots.
        if(BattlegroundBotPolicy::ShouldWithdraw(enabled,waiting,HumanIn(invited),
            HumanInvited(queue,info.IsInvitedToBGInstanceGUID),HumanEntering(invited)))
        {Respond(bot,queueId,false);++_withdrawals;it=_queued.erase(it);continue;}
        ++it;
    }
    for(auto it=_matches.begin();it!=_matches.end();)
    {
        // A bot can still be between maps after accepting the invitation.
        // Do not discard ownership just because it is not in-world yet.
        Player* bot=ObjectAccessor::FindPlayerInOrOutOfWorld(it->first);
        if(!bot){it=_matches.erase(it);continue;}
        if(bot->IsBeingTeleported())
        {
            bot->GetSession()->FinalizeBotTeleport(); // Native round swaps also need the socketless ACK.
            if(bot->IsBeingTeleported()){++it;continue;}
        }
        Battleground* bg=bot->GetBattleground();
        if(!bg){it=_matches.erase(it);continue;}
        if(!enabled||!HumanIn(bg))
        {bot->LeaveBattleground();it=_matches.erase(it);continue;}
        // Preserve the roster while humans review the native results screen.
        // The BG countdown or the last human leaving will release these bots.
        if(bg->GetStatus()==STATUS_WAIT_LEAVE){++it;continue;}
        if(!bot->IsAlive())
        {
            // Mirror normal spirit release, then use the BG's own healer wave.
            // Never grant an instant resurrection or reset a cooldown here.
            if(!bot->HasFlag(PLAYER_FIELD_PLAYER_FLAGS,PLAYER_FLAGS_GHOST) &&
                !bot->HasAuraType(SPELL_AURA_PREVENT_RESURRECTION))
            {
                if(bot->getDeathState()==DeathState::JUST_DIED)bot->KillPlayer();
                bot->BuildPlayerRepop();bot->RepopAtGraveyard();
                if(bot->IsBeingTeleported())bot->GetSession()->FinalizeBotTeleport();
            }
            if(bot->HasFlag(PLAYER_FIELD_PLAYER_FLAGS,PLAYER_FLAGS_GHOST) && !bg->IsPlayerInResurrectQueue(bot->GetGUID()))
            {
                // Resolve the BG's registered guides like the native queue handler.
                // Their death state can change during respawn; it is not eligibility.
                Creature* nearest=nullptr;float range=20.0f;
                unsigned const entry=bot->GetBGTeam()==ALLIANCE?13116:13117;
                for(uint64 guid:bg->BgCreatures)
                    if(Creature* guide=bot->GetMap()->GetCreature(guid))
                        if(guide->GetEntry()==entry && guide->IsSpiritService())
                            if(bot->GetDistance(guide)<=range)
                            {nearest=guide;range=bot->GetDistance(guide);}
                if(nearest)bg->AddPlayerToResurrectQueue(nearest->GetGUID(),bot->GetGUID());
            }
        }
        ++it;
    }
    _plans.clear();
    for(auto const& entry:_matches)
        if(Player* bot=ObjectAccessor::FindPlayer(entry.first))
            if(bot->IsAlive() && !bot->IsBeingTeleported() && bot->GetBattleground() &&
                (bot->GetBattleground()->GetStatus()==STATUS_WAIT_JOIN ||
                 bot->GetBattleground()->GetStatus()==STATUS_IN_PROGRESS))
            {
                auto plan=BotBattlegroundObjectives::Build(bot);
                if(BotBattlegroundObjectives::Interact(bot,plan))
                {
                    // Strand's relic can end the round and teleport every entrant.
                    if(bot->IsBeingTeleported() || !bot->GetBattleground())continue;
                    plan=BotBattlegroundObjectives::Build(bot);
                }
                _plans.emplace(entry.first,plan);
            }
    std::vector<uint64> bots;sPlayerbotMgr->GetBotGuids(bots);
    bool requestedReserve=false;
    for(auto const& entry:seeds)
    {
        // Keep queue ownership/invitation handling above active during the wait,
        // but neither queue bots nor provision reserves before the human window expires.
        if(_queueDelay.Remaining(entry.first,now,_humanQueueDelay))continue;
        Seed const& seed=entry.second;auto& queue=sBattlegroundMgr->GetBattlegroundQueue(seed.queue);
        unsigned count[2]={};
        for(auto const& queued:queue.m_QueuedPlayers)
        {
            GroupQueueInfo const* info=queued.second.GroupInfo;Player* player=ObjectAccessor::FindPlayer(queued.first);
            if(!info||info->IsRated||info->ArenaType||info->IsInvitedToBGInstanceGUID||!player||!player->IsInWorld())continue;
            Battleground* bg=sBattlegroundMgr->GetBattlegroundTemplate(seed.type);
            auto bracket=GetBattlegroundBracketByLevel(bg->GetMapId(),player->getLevel());
            if(bracket && bracket->GetBracketId()==seed.bracket->GetBracketId())++count[player->GetNativeTeamId()];
        }
        for(uint32 side=0;side<2;++side)
        {
            unsigned need=BattlegroundBotPolicy::Missing(seed.maximum,count[side],true);
            for(uint64 guid:bots)
            {
                if(!need||_queued.size()+_matches.size()>=_maximum)break;
                Player* bot=ObjectAccessor::FindPlayer(guid);
                if(!Eligible(bot)||uint32(bot->GetNativeTeamId())!=side||bot->getLevel()<seed.bracket->minLevel||bot->getLevel()>seed.bracket->maxLevel)continue;
                Battleground* bg=sBattlegroundMgr->GetBattlegroundTemplate(seed.type);
                if(bot->getLevel()<bg->GetMinLevel()||bot->getLevel()>bg->GetMaxLevel()||!bot->CanJoinToBattleground(bg))continue;
                _queued[guid]=uint32(seed.queue);
                WorldPacket packet(CMSG_BATTLEMASTER_JOIN,24);BotBattlegroundPackets::Join(packet,uint32(seed.type));
                bot->GetSession()->HandleBattlemasterJoinOpcode(packet);
                GroupQueueInfo joined;
                if(queue.GetPlayerGroupInfoData(guid,&joined)){--need;++_joins;}
                else _queued.erase(guid);
            }
            size_t population=_queued.size()+_matches.size();
            for(uint64 guid:_reserves)if(!Owns(guid))++population;
            if(need && _createMissing && !requestedReserve && population<_maximum)
            {
                for(uint32 slot=1;slot<=80;++slot)
                {
                    std::string cohort=std::to_string(seed.bracket->minLevel)+":"+std::to_string(side);
                    uint32 index=(_nextReserveSlot[cohort]++ % 80)+1;
                    std::string key=cohort+":"+std::to_string(index);
                    uint64 guid=_reserveSlots[key];
                    if(guid && (_reserves.count(guid)||ObjectAccessor::FindPlayer(guid)))continue;
                    // One native provision/reuse request per scan, with a
                    // rotating slot so leveled-out reserve characters are kept.
                    guid=sPlayerbotMgr->EnsureBattlegroundReserve(seed.bracket->minLevel,seed.bracket->maxLevel,side==TEAM_ALLIANCE?ALLIANCE:HORDE,index);
                    requestedReserve=true;
                    if(!guid){requestedReserve=true;break;}
                    _reserveSlots[key]=guid;
                    if(sPlayerbotMgr->LoginBattlegroundReserve(guid))_reserves.insert(guid);
                    break;
                }
            }
        }
    }
    for(auto it=_reserves.begin();it!=_reserves.end();)
    {
        Player* bot=ObjectAccessor::FindPlayer(*it);
        bool needed=false;
        if(bot && enabled && !Owns(*it))
            for(auto const& entry:seeds)
                if(!_queueDelay.Remaining(entry.first,now,_humanQueueDelay) &&
                    bot->getLevel()>=entry.second.bracket->minLevel&&bot->getLevel()<=entry.second.bracket->maxLevel){needed=true;break;}
        if(!Owns(*it)&&!needed&&bot&&!bot->IsBeingTeleported())
        {sPlayerbotMgr->RemoveBot(*it);it=_reserves.erase(it);}
        else ++it;
    }
}
