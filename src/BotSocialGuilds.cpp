/*
 * This file is part of Project SkyFire https://www.projectskyfire.org.
 * See LICENSE.md file for Copyright information
 */
#include "BotSocialMgr.h"
#include "BotGuildPackets.h"
#include "PlayerbotMgr.h"
#include "PlayerbotAI.h"
#include "CellImpl.h"
#include "Creature.h"
#include "DatabaseEnv.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Item.h"
#include "LFGMgr.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Opcodes.h"
#include "Player.h"
#include "PathGenerator.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <ctime>
#include <list>
#include <unordered_set>

namespace
{
    constexpr uint32 CharterItem=5863;
    constexpr uint64 CharterCost=1000;
    struct RegistrarCheck
    {
        Player* owner;
        bool operator()(Creature* creature) const
        {
            return creature && creature->IsAlive() && creature->GetDBTableGUIDLow() &&
                creature->HasFlag(UNIT_FIELD_NPC_FLAGS,UNIT_NPC_FLAG_PETITIONER) &&
                creature->HasFlag(UNIT_FIELD_NPC_FLAGS,UNIT_NPC_FLAG_TABARDDESIGNER) && creature->IsFriendlyTo(owner);
        }
    };
    Creature* Registrar(Player* owner,float range,uint32 spawn=0)
    {
        RegistrarCheck check{owner};std::list<Creature*> found;
        Skyfire::CreatureListSearcher<RegistrarCheck> searcher(owner,found,check);
        owner->VisitNearbyGridObject(range,searcher);
        Creature* nearest=nullptr;
        for (Creature* creature:found)
            if ((!spawn || creature->GetDBTableGUIDLow()==spawn) &&
                (!nearest || owner->GetDistance(creature)<owner->GetDistance(nearest))) nearest=creature;
        return nearest;
    }
    std::string GuildName(uint64 founder)
    {
        static char const* const first[]={"Dawnward","Lantern","Silver","Quiet","Wayfarer","Amber","Stormbound","Campfire"};
        static char const* const last[]={"Travellers","Company","Compass","Horizon","Covenant","Fellowship","Expedition","Vanguard"};
        for (unsigned i=0;i<64;++i)
        {
            std::string const name=std::string(first[(BotSocial::Mix(founder)+i)%8])+" "+last[((BotSocial::Mix(founder)/8)+i/8)%8];
            if (!sGuildMgr->GetGuildByName(name) && !sObjectMgr->IsReservedName(name) && ObjectMgr::IsValidCharterName(name)) return name;
        }
        return {};
    }
}

bool BotSocialMgr::CharterAvailable(Player* player) const
{
    return Eligible(player) && !player->GetGroup() && !player->GetGroupInvite() &&
        !player->GetGuildIdInvited() && player->GetMap() && !player->GetMap()->IsDungeon() &&
        !player->GetMap()->IsBattlegroundOrArena() && sLFGMgr->GetState(player->GetGUID())==lfg::LFG_STATE_NONE;
}

bool BotSocialMgr::IsOwnedGuild(uint32 id) const
{
    auto it=_guilds.find(id);Guild* guild=sGuildMgr->GetGuildById(id);
    return it!=_guilds.end() && guild && guild->GetLeaderGUID()==it->second &&
        sPlayerbotMgr->IsBotAccount(sObjectMgr->GetPlayerAccountIdByGUID(it->second));
}

bool BotSocialMgr::CanRecruitPoolBot(Player* requester,Player* bot) const
{
    if (!_settings.enabled || !_settings.formGuilds || !requester || !bot ||
        requester->GetTeam()!=bot->GetTeam() || !requester->GetSession() || !bot->GetSession() ||
        !requester->GetSession()->IsBot() || !bot->GetSession()->IsBot() ||
        !sPlayerbotMgr->IsRandomBot(requester->GetGUID()) || !sPlayerbotMgr->IsRandomBot(bot->GetGUID()) ||
        !sPlayerbotMgr->IsBotAccount(requester->GetSession()->GetAccountId()) ||
        !sPlayerbotMgr->IsBotAccount(bot->GetSession()->GetAccountId())) return false;
    return requester->GetGUID()==_charter.owner ||
        (IsOwnedGuild(requester->GetGuildId()) && requester->GetGuild()->GetLeaderGUID()==requester->GetGUID());
}

void BotSocialMgr::ReleaseCharterSigner()
{
    uint64 const signer=_charter.signer;
    _charter.signer=0;_charter.signerUntil=0;
    if (PlayerbotAI* ai=sPlayerbotMgr->GetBotAI(signer)) ai->ClearTravelDestination();
    if (Player* player=ObjectAccessor::FindPlayer(signer))
        if (Eligible(player)) player->StopMoving();
}

void BotSocialMgr::ClearCharter()
{
    if (!_charter.owner) return;
    ReleaseCharterSigner();
    if (PlayerbotAI* ai=sPlayerbotMgr->GetBotAI(_charter.owner)) ai->ClearTravelDestination();
    CharacterDatabase.PExecute("DELETE FROM playerbots_social_charters WHERE ownerGuid=%u",GUID_LOPART(_charter.owner));
    _charter=Charter{};
}

void BotSocialMgr::AdvanceCharter(std::vector<uint64> const& guids)
{
    if (!_settings.formGuilds || !_charter.owner || _clock<_charter.nextAction) return;
    _charter.nextAction=_clock+10000;
    Player* owner=ObjectAccessor::FindPlayer(_charter.owner);
    if (Guild* guild=owner ? owner->GetGuild() : nullptr)
    {
        if (_charter.submitted && _charter.petition && !owner->GetItemByGuid(_charter.petition) && guild->GetLeaderGUID()==owner->GetGUID())
        {
            _guilds[guild->GetId()]=owner->GetGUID();
            CharacterDatabase.PExecute("REPLACE INTO playerbots_social_guilds (guildId,founderGuid) VALUES (%u,%u)",guild->GetId(),GUID_LOPART(owner->GetGUID()));
            ++_guildsFormed;
            SF_LOG_INFO("modules","[mod-playerbots] Social guild charter completed: %s, founder %s.",guild->GetName().c_str(),owner->GetName().c_str());
        }
        ClearCharter();return;
    }
    if (_clock>=_charter.expires)
    {
        // A bought charter and its signatures remain valid after the travel
        // budget expires. Retry that owned job instead of orphaning its item.
        QueryResult existing=CharacterDatabase.PQuery("SELECT petitionguid FROM petition WHERE ownerguid=%u AND type=4",GUID_LOPART(_charter.owner));
        if (!existing) { ClearCharter();return; }
        uint32 const petitionLow=existing->Fetch()[0].GetUInt32();
        _charter.petition=MAKE_NEW_GUID(petitionLow,0,HIGHGUID_ITEM);
        _charter.expires=_clock+_settings.charterTimeout;
        _charter.submitted=false;
        ReleaseCharterSigner();
        CharacterDatabase.PExecute("UPDATE playerbots_social_charters SET expiresAt=%llu,petitionGuid=%u,submitted=0 WHERE ownerGuid=%u",
            static_cast<unsigned long long>(std::time(nullptr)+_settings.charterTimeout/1000),petitionLow,GUID_LOPART(_charter.owner));
        SF_LOG_INFO("modules","[mod-playerbots] Retrying purchased charter for bot %u; native petition %u is preserved.",GUID_LOPART(_charter.owner),petitionLow);
    }
    if (!owner) return; // Resume the saved job when this pool character logs in.
    if (!CharterAvailable(owner)) return;
    uint32 const required=sWorld->getIntConfig(WorldIntConfigs::CONFIG_MIN_PETITION_SIGNS);
    // The normal 5.4.8 guild charter accepts at most four signatures.
    if (required>4) return;
    QueryResult petition=CharacterDatabase.PQuery("SELECT petitionguid FROM petition WHERE ownerguid=%u AND type=4",GUID_LOPART(owner->GetGUID()));
    uint64 petitionGuid=0;
    std::unordered_set<uint32> accounts{owner->GetSession()->GetAccountId()};
    uint32 signatures=0;
    if (petition)
    {
        uint32 const low=petition->Fetch()[0].GetUInt32();petitionGuid=MAKE_NEW_GUID(low,0,HIGHGUID_ITEM);
        if (!owner->GetItemByGuid(petitionGuid)) { ClearCharter();return; }
        if (_charter.petition!=petitionGuid)
        {
            _charter.petition=petitionGuid;
            CharacterDatabase.PExecute("UPDATE playerbots_social_charters SET petitionGuid=%u WHERE ownerGuid=%u",low,GUID_LOPART(_charter.owner));
        }
        if (QueryResult signedBy=CharacterDatabase.PQuery("SELECT player_account FROM petition_sign WHERE petitionguid=%u",low))
            do { accounts.insert(signedBy->Fetch()[0].GetUInt32());++signatures; } while (signedBy->NextRow());
    }
    _charter.signatures=signatures;
    // Purchase and final turn-in both require physically returning to the registrar.
    if (!petitionGuid || signatures>=required)
    {
        ReleaseCharterSigner();
        CreatureData const* data=sObjectMgr->GetCreatureData(_charter.registrar);
        if (!data || owner->GetMapId()!=data->mapid) { ClearCharter();return; }
        Creature* registrar=Registrar(owner,20.0f,_charter.registrar);
        if (!registrar || !owner->GetNPCIfCanInteractWith(registrar->GetGUID(),UNIT_NPC_FLAG_PETITIONER))
        {
            if (PlayerbotAI* ai=sPlayerbotMgr->GetBotAI(owner)) ai->SetTravelDestination(data->mapid,data->posX,data->posY,data->posZ);
            return;
        }
        if (PlayerbotAI* ai=sPlayerbotMgr->GetBotAI(owner)) ai->ClearTravelDestination();
        if (!petitionGuid)
        {
            if (!owner->HasEnoughMoney(CharterCost) || owner->GetItemByEntry(CharterItem)) return;
            std::string const name=GuildName(owner->GetGUID());if (name.empty()) return;
            WorldPacket packet(CMSG_PETITION_BUY,64);BotGuildPackets::WriteBuy(packet,registrar->GetGUID(),name);
            owner->GetSession()->HandlePetitionBuyOpcode(packet);
        }
        else
        {
            _charter.submitted=true;
            CharacterDatabase.PExecute("UPDATE playerbots_social_charters SET submitted=1 WHERE ownerGuid=%u",GUID_LOPART(_charter.owner));
            WorldPacket packet(CMSG_TURN_IN_PETITION,16);BotGuildPackets::WriteTurnIn(packet,petitionGuid);
            owner->GetSession()->HandleTurnInPetitionOpcode(packet);
        }
        return; // Observe native results on the next tick, after normal DB work.
    }
    auto canSign=[&](Player* target)
    {
        return target && target!=owner && Available(target) && !target->GetGuildId() &&
            target->GetTeam()==owner->GetTeam() && owner->InSamePhase(target) && !accounts.count(target->GetSession()->GetAccountId()) &&
            owner->IsWithinDistInMap(target,_settings.signatureSearchRange);
    };
    auto reachable=[&](Player* target)
    {
        if (!target) return false;
        if (owner->IsWithinDistInMap(target,10.0f) && owner->IsWithinLOSInMap(target)) return true;
        // The signer travels to the founder, so check the route in that direction.
        PathGenerator path(target);path.SetUseStraightPath(true);
        bool const ok=path.CalculatePath(owner->GetPositionX(),owner->GetPositionY(),owner->GetPositionZ());
        PathType const type=path.GetPathType();
        if (!ok || type==PATHFIND_BLANK || (type & (PATHFIND_NOPATH | PATHFIND_SHORTCUT | PATHFIND_SHORT | PATHFIND_NOT_USING_PATH)) || path.GetPath().size()<2) return false;
        G3D::Vector3 const& end=path.GetPath().back();
        return target->GetExactDistSq(end.x,end.y,end.z)>4.0f;
    };
    for (auto it=_charter.unreachableUntil.begin();it!=_charter.unreachableUntil.end();)
        if (it->second<=_clock) it=_charter.unreachableUntil.erase(it);else ++it;
    Player* candidate=ObjectAccessor::FindPlayer(_charter.signer);
    bool const eligible=canSign(candidate);
    bool const hasRoute=eligible && reachable(candidate);
    if (eligible && !hasRoute) _charter.unreachableUntil[candidate->GetGUID()]=_clock+60000;
    if (!eligible || !hasRoute || _clock>=_charter.signerUntil)
    {
        ReleaseCharterSigner();
        candidate=nullptr;
        std::vector<BotSocial::SignatureCandidate> nearby;
        for (uint64 guid:guids)
        {
            Player* target=ObjectAccessor::FindPlayer(guid);
            if (canSign(target) && !_charter.unreachableUntil.count(guid)) nearby.push_back({guid,owner->GetDistance(target)});
        }
        uint64 const chosen=BotSocial::SelectCharterSigner(std::move(nearby),12,[&](uint64 guid)
        {
            if (reachable(ObjectAccessor::FindPlayer(guid))) return true;
            _charter.unreachableUntil[guid]=_clock+60000;return false;
        });
        candidate=ObjectAccessor::FindPlayer(chosen);
        if (candidate)
        {
            _charter.signer=candidate->GetGUID();
            _charter.signerUntil=_clock+600000;
        }
    }
    if (!candidate && BotSocial::CanOfferHuman(_settings,true,_clock,_nextHumanOffer,0))
        for (uint64 guid:sPlayerbotMgr->GetRealPlayerGuids())
        {
            Player* target=ObjectAccessor::FindPlayer(guid);
            if (!target || !target->IsInWorld() || !target->IsAlive() || target->IsInCombat() || !target->GetSession() ||
                target->GetGuildId() || target->GetGuildIdInvited() || target->GetTeam()!=owner->GetTeam() ||
                accounts.count(target->GetSession()->GetAccountId()) || !BotSocial::CanOfferHuman(_settings,true,_clock,_nextHumanOffer,_humanNextOffer[target->GetSession()->GetAccountId()]) ||
                !owner->IsWithinDistInMap(target,10.0f)) continue;
            candidate=target;break;
        }
    if (!candidate)
    {
        // Return to the guild master rather than wait alone in the wilderness.
        if (CreatureData const* data=sObjectMgr->GetCreatureData(_charter.registrar))
            if (owner->GetMapId()==data->mapid && owner->GetDistance(data->posX,data->posY,data->posZ)>10.0f)
                if (PlayerbotAI* ai=sPlayerbotMgr->GetBotAI(owner))
                    ai->SetTravelDestination(data->mapid,data->posX,data->posY,data->posZ);
        return;
    }
    if (candidate->GetSession()->IsBot())
    {
        // Meet at a fixed point rather than chasing a bot that keeps wandering.
        // Both participants pause autonomous questing/grinding, but still defend
        // themselves normally if attacked.
        if (PlayerbotAI* ai=sPlayerbotMgr->GetBotAI(owner))
            ai->SetTravelDestination(owner->GetMapId(),owner->GetPositionX(),owner->GetPositionY(),owner->GetPositionZ());
        owner->StopMoving();
        if (!owner->IsWithinDistInMap(candidate,10.0f) || !owner->IsWithinLOSInMap(candidate))
        {
            if (PlayerbotAI* ai=sPlayerbotMgr->GetBotAI(candidate))
                ai->SetTravelDestination(owner->GetMapId(),owner->GetPositionX(),owner->GetPositionY(),owner->GetPositionZ());
            return;
        }
        if (PlayerbotAI* ai=sPlayerbotMgr->GetBotAI(candidate)) ai->ClearTravelDestination();
        candidate->StopMoving();
    }
    if (PlayerbotAI* ai=sPlayerbotMgr->GetBotAI(owner)) ai->ClearTravelDestination();
    if (!candidate->GetSession()->IsBot())
    {
        _humanNextOffer[candidate->GetSession()->GetAccountId()]=_clock+_settings.humanCooldown;
        _nextHumanOffer=_clock+_settings.humanInterval;
    }
    WorldPacket packet(CMSG_OFFER_PETITION,32);BotGuildPackets::WriteOffer(packet,petitionGuid,candidate->GetGUID());
    owner->GetSession()->HandleOfferPetitionOpcode(packet);
}

void BotSocialMgr::MaintainGuilds(std::vector<uint64> const& guids)
{
    if (!_settings.formGuilds || !_settings.maxGuildsPerFaction) return;
    std::vector<std::pair<Guild*,uint32>> owned;
    for (auto const& entry:_guilds)
        if (IsOwnedGuild(entry.first)) owned.emplace_back(sGuildMgr->GetGuildById(entry.first),sObjectMgr->GetPlayerTeamByGUID(entry.second));
    for (uint64 guid:guids)
    {
        Player* bot=ObjectAccessor::FindPlayer(guid);
        if (!Available(bot) || bot->GetGuildId()) continue;
        uint32 count=0;
        for (auto const& entry:owned)
        {
            if (entry.second!=bot->GetTeam()) continue;
            ++count;
            Guild* guild=entry.first;
            Player* leader=ObjectAccessor::FindPlayer(guild->GetLeaderGUID());
            if (!Eligible(leader) || guild->GetMembersCount()>=_settings.maxGuildMembers ||
                !leader->IsWithinDistInMap(bot,_settings.recruitRange)) continue;
            guild->HandleInviteMember(leader->GetSession(),bot->GetName());return;
        }
        if (_charter.owner || count>=_settings.maxGuildsPerFaction || !bot->HasEnoughMoney(CharterCost) || bot->GetItemByEntry(CharterItem)) continue;
        Creature* registrar=Registrar(bot,_settings.registrarRange);
        if (!registrar) continue;
        if (CharacterDatabase.PQuery("SELECT petitionguid FROM petition WHERE ownerguid=%u AND type=4",GUID_LOPART(guid))) continue;
        _charter={guid,_clock+_settings.charterTimeout,0,registrar->GetDBTableGUIDLow()};
        CharacterDatabase.PExecute("REPLACE INTO playerbots_social_charters (ownerGuid,registrarGuid,expiresAt) VALUES (%u,%u,%llu)",
            GUID_LOPART(guid),_charter.registrar,static_cast<unsigned long long>(std::time(nullptr)+_settings.charterTimeout/1000));
        SF_LOG_INFO("modules","[mod-playerbots] Social charter journey started by %s.",bot->GetName().c_str());
        return;
    }
}

void BotSocialMgr::RecruitHumans()
{
    if (!BotSocial::CanOfferHuman(_settings,false,_clock,_nextHumanOffer,0)) return;
    for (auto it=_humanNextOffer.begin();it!=_humanNextOffer.end();)
        if (it->second<=_clock) it=_humanNextOffer.erase(it);else ++it;
    std::vector<std::pair<Guild*,Player*>> recruiters;
    for (auto const& entry:_guilds)
    {
        if (!IsOwnedGuild(entry.first)) continue;
        Guild* guild=sGuildMgr->GetGuildById(entry.first);Player* leader=ObjectAccessor::FindPlayer(entry.second);
        if (Eligible(leader) && guild->GetMembersCount()<_settings.maxGuildMembers) recruiters.emplace_back(guild,leader);
    }
    for (uint64 guid:sPlayerbotMgr->GetRealPlayerGuids())
    {
        Player* human=ObjectAccessor::FindPlayer(guid);
        if (!human || !human->IsInWorld() || !human->IsAlive() || human->IsInCombat() ||
            !human->GetSession() || human->GetGuildId() || human->GetGuildIdInvited() ||
            !BotSocial::CanOfferHuman(_settings,false,_clock,_nextHumanOffer,_humanNextOffer[human->GetSession()->GetAccountId()])) continue;
        for (auto const& entry:recruiters)
        {
            Guild* guild=entry.first;Player* leader=entry.second;
            if (human->GetTeam()!=leader->GetTeam() ||
                !leader->IsWithinDistInMap(human,_settings.chatRange) || !leader->IsWithinLOSInMap(human)) continue;
            _humanNextOffer[human->GetSession()->GetAccountId()]=_clock+_settings.humanCooldown;
            _nextHumanOffer=_clock+_settings.humanInterval;
            guild->HandleInviteMember(leader->GetSession(),human->GetName());
            return; // Normal guild invitation: the human chooses whether to accept.
        }
    }
}
