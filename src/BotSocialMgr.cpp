/*
 * This file is part of Project SkyFire https://www.projectskyfire.org.
 * See LICENSE.md file for Copyright information
 */
#include "BotSocialMgr.h"
#include "PlayerbotMgr.h"
#include "PlayerbotAI.h"
#include "Chat.h"
#include "BotBattlegroundMgr.h"
#include "BotBattlegroundTactics.h"
#include "Battleground.h"
#include "Channel.h"
#include "ChannelMgr.h"
#include "Config.h"
#include "DBCStores.h"
#include "DatabaseEnv.h"
#include "Group.h"
#include "GroupMgr.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "LFGMgr.h"
#include "Language.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "RBAC.h"
#include "World.h"
#include "WorldPacket.h"
#include "WorldSession.h"
#include <algorithm>
#include <ctime>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <sstream>
#include <unordered_set>

namespace
{
    using SocialChannel = BotSocial::Channel;
    uint32 Bounded(char const* name, int fallback, int low, int high)
    {
        return uint32(std::max(low,std::min(high,sConfigMgr->GetIntDefault(name,fallback))));
    }
    uint64 Scope(Player* bot, SocialChannel channel)
    {
        if (channel==SocialChannel::General) return (uint64(1)<<32)|bot->GetZoneId();
        if (channel==SocialChannel::LookingForGroup) return uint64(26)<<32;
        if (channel == SocialChannel::Guild) return bot->GetGuildId();
        if (channel == SocialChannel::Party || channel == SocialChannel::Raid)
            return bot->GetGroup() ? bot->GetGroup()->GetGUID() : 0;
        return (uint64(bot->GetMapId()) << 32) | bot->GetInstanceId();
    }
    uint64 ZoneKey(Player* bot) { return (uint64(bot->GetMapId()) << 32) | bot->GetZoneId(); }
}

BotSocialMgr* BotSocialMgr::instance() { static BotSocialMgr manager; return &manager; }

void BotSocialMgr::LoadConfig()
{
    auto flag=[](char const* key,bool value) { return sConfigMgr->GetBoolDefault(key,value); };
    _settings.enabled=flag("Playerbots.Social.Enable",false);
    _settings.chat=flag("Playerbots.Social.Chat.Enable",true);
    _settings.quiet=flag("Playerbots.Social.Chat.Quiet",false);
    _settings.say=flag("Playerbots.Social.Chat.Say",true);
    _settings.party=flag("Playerbots.Social.Chat.Party",true);
    _settings.guild=flag("Playerbots.Social.Chat.Guild",true);
    _settings.raid=flag("Playerbots.Social.Chat.Raid",true);
    _settings.general=flag("Playerbots.Social.Chat.General",true);
    _settings.lfg=flag("Playerbots.Social.Chat.LFG",true);
    _settings.battleground=flag("Playerbots.Social.Chat.Battleground",true);
    _settings.battlegroundCooldown=Bounded("Playerbots.Social.Chat.BattlegroundCooldown",45,15,600)*1000;
    _settings.generalCooldown=Bounded("Playerbots.Social.Chat.GeneralCooldown",180,30,3600)*1000;
    _settings.lfgCooldown=Bounded("Playerbots.Social.Chat.LFGCooldown",300,60,3600)*1000;
    _settings.requireAudience=flag("Playerbots.Social.Chat.RequireAudience",true);
    _settings.formParties=flag("Playerbots.Social.Parties.Enable",false);
    _settings.formRaids=flag("Playerbots.Social.Raids.Enable",false);
    _settings.formGuilds=flag("Playerbots.Social.Guilds.Enable",false);
    _settings.recruitHumans=flag("Playerbots.Social.Guilds.RecruitHumans",false);
    _settings.askHumanSignatures=flag("Playerbots.Social.Guilds.AskHumanSignatures",false);
    _settings.humanCooldown=Bounded("Playerbots.Social.Guilds.HumanCooldown",1800,300,86400)*1000;
    _settings.humanInterval=Bounded("Playerbots.Social.Guilds.HumanInterval",60,30,3600)*1000;
    _settings.charterTimeout=Bounded("Playerbots.Social.Guilds.CharterTimeout",3600,300,86400)*1000;
    _settings.registrarRange=float(Bounded("Playerbots.Social.Guilds.RegistrarRange",200,10,500));
    _settings.signatureSearchRange=float(Bounded("Playerbots.Social.Guilds.SignatureSearchRange",2000,100,5000));
    if (!_settings.enabled || !_settings.formGuilds)
        if (PlayerbotAI* ai=sPlayerbotMgr->GetBotAI(_charter.owner)) ai->ClearTravelDestination();
    _settings.conversationInterval=Bounded("Playerbots.Social.Chat.Interval",90,15,3600)*1000;
    _settings.replyDelay=Bounded("Playerbots.Social.Chat.ReplyDelay",5,2,30)*1000;
    _settings.lineInterval=Bounded("Playerbots.Social.Chat.LineInterval",3,2,60)*1000;
    _settings.botCooldown=Bounded("Playerbots.Social.Chat.BotCooldown",300,30,86400)*1000;
    _settings.zoneCooldown=Bounded("Playerbots.Social.Chat.ZoneCooldown",90,15,3600)*1000;
    _settings.formationInterval=Bounded("Playerbots.Social.Groups.Interval",60,15,3600)*1000;
    _settings.groupLifetime=Bounded("Playerbots.Social.Groups.Lifetime",1800,60,86400)*1000;
    _settings.guildInterval=Bounded("Playerbots.Social.Guilds.Interval",300,60,86400)*1000;
    _settings.maxGroups=Bounded("Playerbots.Social.Groups.MaxGroups",10,0,100);
    _settings.maxGuildsPerFaction=Bounded("Playerbots.Social.Guilds.MaxPerFaction",3,0,20);
    _settings.maxGuildMembers=Bounded("Playerbots.Social.Guilds.MaxMembers",50,5,200);
    _settings.levelRange=Bounded("Playerbots.Social.Groups.LevelRange",5,0,20);
    _settings.raidMinLevel=Bounded("Playerbots.Social.Raids.MinLevel",90,10,90);
    _settings.chatRange=float(Bounded("Playerbots.Social.Chat.Range",25,5,40));
    _settings.recruitRange=float(Bounded("Playerbots.Social.Groups.Range",100,10,200));
    // A reload cancels outstanding lines immediately, including a quiet-mode reload.
    _conversation=Conversation{};
    _nextConversation=_clock+_settings.conversationInterval;
    _nextFormation=_clock+_settings.formationInterval;
    _nextGuild=_clock+_settings.guildInterval;
    _nextSweep=0;
    _stateLoaded=false;
    ReloadChatCatalogue();
    SF_LOG_INFO("modules","[mod-playerbots] Social: %s",Status().c_str());
}

bool BotSocialMgr::ReloadChatCatalogue()
{
    QueryResult tables=WorldDatabase.Query("SELECT COUNT(*) FROM information_schema.tables WHERE table_schema=DATABASE() AND table_name IN ('playerbots_social_dialogue','playerbots_social_battleground_line')");
    if (!tables || tables->Fetch()[0].GetUInt32()!=2)
    {
        SF_LOG_WARN("modules","[mod-playerbots] Chat catalogue tables unavailable; retaining the current catalogue or compiled fallback.");
        return false;
    }
    // A sentinel distinguishes an empty/disabled catalogue from a failed query.
    QueryResult dialogues=WorldDatabase.Query("SELECT id,topic,weight,opener,response,closing FROM playerbots_social_dialogue WHERE enabled=1 UNION ALL SELECT 0,0,0,'','','' ORDER BY id");
    QueryResult callouts=WorldDatabase.Query("SELECT id,objective,carrying,weight,text FROM playerbots_social_battleground_line WHERE enabled=1 UNION ALL SELECT 0,'',2,0,'' ORDER BY id");
    if (!dialogues || !callouts)
    {
        SF_LOG_WARN("modules","[mod-playerbots] Chat catalogue reload failed; retaining the current catalogue.");
        return false;
    }
    BotSocial::ChatCatalogue next;
    do
    {
        Field* fields=dialogues->Fetch();if (!fields[0].GetUInt32()) continue;
        BotSocial::Dialogue dialogue;dialogue.lines={{fields[3].GetString(),fields[4].GetString(),fields[5].GetString()}};
        if (!next.AddDialogue(fields[1].GetUInt32(),fields[2].GetUInt32(),dialogue)) ++next.rejected;
    } while (dialogues->NextRow());
    do
    {
        Field* fields=callouts->Fetch();if (!fields[0].GetUInt32()) continue;
        if (!next.AddCallout(fields[1].GetString(),fields[2].GetUInt32(),fields[3].GetUInt32(),fields[4].GetString())) ++next.rejected;
    } while (callouts->NextRow());
    next.loaded=true;
    _chatCatalogue=std::move(next);
    _conversation=Conversation{}; // Do not finish an exchange that an administrator just disabled.
    SF_LOG_INFO("modules","[mod-playerbots] Chat catalogue: %s",ChatCatalogueStatus().c_str());
    return true;
}

std::string BotSocialMgr::ChatCatalogueStatus() const
{
    std::ostringstream text;
    text<<"source="<<(_chatCatalogue.loaded ? "database" : "compiled fallback")
        <<", phrases="<<(_chatCatalogue.ExchangeCount()*3+_chatCatalogue.CalloutCount())
        <<", exchanges="<<_chatCatalogue.ExchangeCount()<<", battleground lines="<<_chatCatalogue.CalloutCount()
        <<", rejected="<<_chatCatalogue.rejected;
    return text.str();
}

bool BotSocialMgr::Eligible(Player* player) const
{
    return player && player->IsInWorld() && player->IsAlive() && player->GetSession() &&
        player->GetSession()->IsBot() && sPlayerbotMgr->IsRandomBot(player->GetGUID()) &&
        sPlayerbotMgr->IsBotAccount(player->GetSession()->GetAccountId()) &&
        !player->IsInCombat() && !player->InBattleground() && !player->InBattlegroundQueue() &&
        !player->IsBeingTeleported() && !player->IsInFlight() && !player->GetTransport();
}

bool BotSocialMgr::Available(Player* player) const
{
    return Eligible(player) && player->GetGUID()!=_charter.owner && !player->GetGroup() && !player->GetGroupInvite() &&
        !player->GetGuildIdInvited() && player->GetMap() && !player->GetMap()->IsDungeon() &&
        !player->GetMap()->IsBattlegroundOrArena() &&
        sLFGMgr->GetState(player->GetGUID()) == lfg::LFG_STATE_NONE;
}

BotSocial::Candidate BotSocialMgr::Snapshot(Player* player) const
{
    BotSocial::Candidate result;
    if (!player) return result;
    result.guid=player->GetGUID(); result.team=player->GetTeam();
    result.map=player->GetMapId(); result.instance=player->GetInstanceId();
    result.zone=player->GetZoneId(); result.level=player->getLevel(); result.guild=player->GetGuildId();
    result.x=player->GetPositionX(); result.y=player->GetPositionY(); result.z=player->GetPositionZ();
    if (PlayerbotAI* ai=sPlayerbotMgr->GetBotAI(player))
    {
        uint8 const role=ai->ComputeLfgRole();
        result.role=(role & lfg::PLAYER_ROLE_TANK) ? BotSocial::Role::Tank :
            (role & lfg::PLAYER_ROLE_HEALER) ? BotSocial::Role::Healer : BotSocial::Role::Damage;
    }
    result.available=Available(player);
    return result;
}

bool BotSocialMgr::HasAudience(Player* player, SocialChannel channel) const
{
    if (!_settings.requireAudience) return true;
    for (uint64 guid : sPlayerbotMgr->GetRealPlayerGuids())
    {
        Player* audience=ObjectAccessor::FindPlayer(guid);
        if (!audience || !audience->IsInWorld() || audience->GetTeam()!=player->GetTeam()) continue;
        if (channel==SocialChannel::Guild && player->GetGuildId() && audience->GetGuildId()==player->GetGuildId()) return true;
        if ((channel==SocialChannel::Party || channel==SocialChannel::Raid) && player->GetGroup() && audience->GetGroup()==player->GetGroup()) return true;
        if (channel==SocialChannel::Say && audience->IsWithinDistInMap(player,_settings.chatRange)) return true;
        if (channel==SocialChannel::General || channel==SocialChannel::LookingForGroup)
        {
            std::string ours,theirs;
            if (!NativeChannelName(player,channel,ours) || !NativeChannelName(audience,channel,theirs) || ours!=theirs) continue;
            Channel* listening=NativeChannel(audience,channel,false);
            if (listening && listening->HasMember(audience->GetGUID())) return true;
        }
    }
    return false;
}

bool BotSocialMgr::NativeChannelName(Player* player,SocialChannel channel,std::string& name) const
{
    uint32 const id=channel==SocialChannel::General ? 1 : channel==SocialChannel::LookingForGroup ? 26 : 0;
    if (!id || !player || !player->GetSession()) return false;
    ChatChannelsEntry const* entry=sChatChannelsStore.LookupEntry(id);
    AreaTableEntry const* zone=GetAreaEntryByAreaID(player->GetZoneId());
    if (!entry || !entry->pattern || !zone || !player->CanJoinConstantChannelInZone(entry,zone)) return false;
    if (!player->GetSession()->HasPermission(rbac::RBAC_PERM_SKIP_CHECK_CHAT_CHANNEL_REQ) &&
        player->getLevel()<sWorld->getIntConfig(WorldIntConfigs::CONFIG_CHAT_CHANNEL_LEVEL_REQ)) return false;
    if (entry->flags & CHANNEL_DBC_FLAG_GLOBAL) name=entry->pattern;
    else
    {
        char buffer[128];
        char const* area=(entry->flags & CHANNEL_DBC_FLAG_CITY_ONLY)
            ? sObjectMgr->GetSkyFireStringForDBCLocale(LANG_CHANNEL_CITY) : zone->m_AreaName;
        if (!area || !*area) return false;
        std::snprintf(buffer,sizeof(buffer),entry->pattern,area);name=buffer;
    }
    return !name.empty();
}

Channel* BotSocialMgr::NativeChannel(Player* player,SocialChannel channel,bool join) const
{
    std::string name;if (!NativeChannelName(player,channel,name)) return nullptr;
    ChannelMgr* manager=ChannelMgr::forTeam(player->GetNativeTeam());if (!manager) return nullptr;
    uint32 const id=channel==SocialChannel::General ? 1 : 26;
    Channel* result=join ? manager->GetJoinChannel(name,id) : manager->GetChannel(name,player,false);
    if (join && result && !result->HasMember(player->GetGUID())) result->JoinChannel(player,"");
    return result;
}

bool BotSocialMgr::CompatibleChat(Player* first,Player* second,SocialChannel channel,uint64 scope) const
{
    if (!_settings.CanSpeak(channel) || !Eligible(first) || !Eligible(second) || first==second ||
        !first->CanSpeak() || !second->CanSpeak() || first->GetTeam()!=second->GetTeam() || Scope(first,channel)!=scope || Scope(second,channel)!=scope)
        return false;
    if (channel==SocialChannel::Say)
        return first->IsWithinDistInMap(second,_settings.chatRange) && first->IsWithinLOSInMap(second);
    if (!scope) return false;
    if (channel==SocialChannel::Party) return first->GetGroup() && !first->GetGroup()->isRaidGroup();
    if (channel==SocialChannel::Raid) return first->GetGroup() && first->GetGroup()->isRaidGroup();
    if (channel==SocialChannel::General || channel==SocialChannel::LookingForGroup)
    {
        std::string ours,theirs;
        if (!NativeChannelName(first,channel,ours) || !NativeChannelName(second,channel,theirs) || ours!=theirs) return false;
        if (channel==SocialChannel::LookingForGroup)
            return Available(first) && Available(second) &&
                std::abs(int(first->getLevel())-int(second->getLevel()))<=int(_settings.levelRange);
    }
    return true;
}

bool BotSocialMgr::SendLine(Player* speaker,Player* partner,SocialChannel channel,uint64 scope,std::string const& line)
{
    if (!CompatibleChat(speaker,partner,channel,scope) || !HasAudience(speaker,channel)) return false;
    if (channel==SocialChannel::Say)
        speaker->Say(line,speaker->GetTeam()==ALLIANCE ? Language::LANG_COMMON : Language::LANG_ORCISH);
    else if (channel==SocialChannel::Guild)
    {
        Guild* guild=speaker->GetGuild();
        if (!guild) return false;
        guild->BroadcastToGuild(speaker->GetSession(),false,line,Language::LANG_UNIVERSAL);
    }
    else if (channel==SocialChannel::General || channel==SocialChannel::LookingForGroup)
    {
        Channel* target=NativeChannel(speaker,channel,true);
        if (!target || !target->CanSpeak(speaker->GetGUID())) return false;
        target->Say(speaker->GetGUID(),line,speaker->GetNativeTeam()==ALLIANCE ? Language::LANG_COMMON : Language::LANG_ORCISH);
        if (channel==SocialChannel::General) ++_generalLines;else ++_lfgLines;
    }
    else
    {
        WorldPacket packet;
        ChatHandler::BuildChatPacket(packet,channel==SocialChannel::Raid ? ChatMsg::CHAT_MSG_RAID : ChatMsg::CHAT_MSG_PARTY,
            Language::LANG_UNIVERSAL,speaker,nullptr,line);
        speaker->GetGroup()->BroadcastPacket(&packet,false);
    }
    ++_lines;
    return true;
}

void BotSocialMgr::ProcessConversation()
{
    if (!_conversation.first || _clock<_conversation.due || _clock<_nextLine) return;
    Player* first=ObjectAccessor::FindPlayer(_conversation.first);
    Player* second=ObjectAccessor::FindPlayer(_conversation.second);
    bool const reply=_conversation.turn==1;
    if (!SendLine(reply ? second : first,reply ? first : second,_conversation.channel,
        _conversation.scope,_conversation.dialogue.lines[_conversation.turn]))
    {
        _conversation=Conversation{};
        return;
    }
    _nextLine=_clock+_settings.lineInterval;
    if (++_conversation.turn==3) _conversation=Conversation{};
    else _conversation.due=_clock+_settings.replyDelay+(_lines%4)*1000;
}

void BotSocialMgr::BattlegroundChat(std::vector<uint64> const& guids)
{
    if(!_settings.CanSpeak(SocialChannel::Battleground) || _clock<_nextLine)return;
    for(uint64 guid:guids)
    {
        Player* speaker=ObjectAccessor::FindPlayer(guid);
        if(!speaker || !speaker->IsAlive() || !speaker->IsInWorld() || !speaker->GetSession() ||
            !speaker->GetSession()->IsBot() || !sBotBattlegroundMgr->Owns(guid) ||
            !speaker->CanSpeak() || speaker->IsBeingTeleported() || _profiles[guid].nextTalk>_clock)continue;
        Battleground* bg=speaker->GetBattleground();Group* group=speaker->GetGroup();
        if(!bg || !group || !group->isBGGroup() || (bg->GetStatus()!=STATUS_WAIT_JOIN && bg->GetStatus()!=STATUS_IN_PROGRESS))continue;
        uint64 const key=(uint64(bg->GetInstanceID())<<32)|speaker->GetBGTeam();
        if(_bgNextTalk[key]>_clock)continue;
        bool audience=!_settings.requireAudience;
        for(uint64 human:sPlayerbotMgr->GetRealPlayerGuids())
            if(Player* player=ObjectAccessor::FindPlayer(human))
                if(player->IsInWorld() && player->GetBattleground()==bg && player->GetGroup()==group &&
                    player->GetBGTeam()==speaker->GetBGTeam()){audience=true;break;}
        if(!audience)continue;
        auto const* plan=sBotBattlegroundMgr->GetPlan(guid);if(!plan)continue;
        using namespace BotBattlegroundTactics;
        char const* line=nullptr;
        char const* objective="default";
        switch(plan->objective)
        {
            case Objective::CaptureGraveyard:objective="CaptureGraveyard";line="Moving to secure a graveyard. Cover the banner.";break;
            case Objective::DefendGraveyard:objective="DefendGraveyard";line="Holding our graveyard. Watch for a recapture.";break;
            case Objective::AttackCaptain:objective="AttackCaptain";line="Moving on their captain. Keep our healers covered.";break;
            case Objective::AttackGeneral:objective="AttackGeneral";line="Their defenses are weakened. Push their general together.";break;
            case Objective::RideBoat:objective="RideBoat";line="Staying aboard until we reach the beach.";break;
            case Objective::BoardSiege:objective="BoardSiege";line="Taking a siege vehicle. Cover the driver.";break;
            case Objective::BombardGate:objective="BombardGate";line="Bringing the demolisher to the gate. Keep defenders off us.";break;
            case Objective::DefendSiege:objective="DefendSiege";line="Watch the siege line. Stop their demolishers.";break;
            case Objective::TakeRelic:objective="TakeRelic";line="The chamber is open. Push for the relic!";break;
            case Objective::Prepare:objective="Prepare";line="Ready when the gates open. Let's stay together.";break;
            case Objective::ExitStart:objective="ExitStart";line="Heading down from the starting platform.";break;
            case Objective::CaptureTower:objective="CaptureTower";line=plan->carrying?"I have the flag. Help secure this tower.":"Moving to take a tower. Watch for defenders.";break;
            case Objective::DefendTower:objective="DefendTower";line="I'll hold this tower. Call if you need support.";break;
            case Objective::AssaultBase:objective="AssaultBase";line="I'm moving on a base. Cover the capture.";break;
            case Objective::DefendBase:objective="DefendBase";line="Holding this base. Keep an eye on the approaches.";break;
            case Objective::DeliverFlag:objective="DeliverFlag";line="I have the flag. Heading to a controlled tower.";break;
            case Objective::ReturnHome:objective="ReturnHome";line="I have their flag. Heading back to our base.";break;
            case Objective::HuntCarrier:objective="HuntCarrier";line="Moving to intercept the enemy flag carrier.";break;
            case Objective::EscortCarrier:objective="EscortCarrier";line="I'm covering our flag carrier.";break;
            case Objective::TakeFlag:objective="TakeFlag";line="I'm heading for the flag.";break;
            case Objective::RecoverFlag:objective="RecoverFlag";line="Moving to pick up the dropped flag.";break;
            case Objective::ReturnFlag:objective="ReturnFlag";line="I'll try to return our flag.";break;
            case Objective::Guard:objective="Guard";line="I'm watching our flag room.";break;
            default:line="Moving up. Keep our healers covered.";break;
        }
        std::string message;
        if (!_chatCatalogue.Battle(objective,plan->carrying,BotSocial::Mix(guid)+_bgLines,line,message)) continue;
        WorldPacket packet;
        ChatHandler::BuildChatPacket(packet,ChatMsg::CHAT_MSG_INSTANCE,Language::LANG_UNIVERSAL,speaker,nullptr,message);
        group->BroadcastPacket(&packet,false);
        _bgNextTalk[key]=_clock+_settings.battlegroundCooldown;
        _profiles[guid].nextTalk=_clock+_settings.botCooldown;
        _nextLine=_clock+_settings.lineInterval;++_bgLines;++_lines;
        return; // One native team-chat line per sweep, shared by the bot population.
    }
}

void BotSocialMgr::StartConversation(std::vector<uint64> const& guids)
{
    if (_conversation.first || _clock<_nextConversation || !_settings.enabled || !_settings.chat || _settings.quiet) return;
    _nextConversation=_clock+10000; // Retry cheaply when the sampled region has no audience.
    for (std::size_t i=0;i<std::min<std::size_t>(32,guids.size());++i)
    {
        Player* first=ObjectAccessor::FindPlayer(guids[i]);
        if (!Eligible(first) || _profiles[first->GetGUID()].nextTalk>_clock || _zoneNextTalk[ZoneKey(first)]>_clock) continue;
        std::array<SocialChannel,6> channels{{SocialChannel::Say,SocialChannel::Party,SocialChannel::Guild,SocialChannel::Raid,SocialChannel::General,SocialChannel::LookingForGroup}};
        std::rotate(channels.begin(),channels.begin()+(_conversations%6),channels.end());
        for (SocialChannel channel:channels)
        {
            if (!_settings.CanSpeak(channel) || !HasAudience(first,channel)) continue;
            if ((channel==SocialChannel::General && _clock<_nextGeneral) ||
                (channel==SocialChannel::LookingForGroup && _clock<_nextLfg)) continue;
            uint64 const scope=Scope(first,channel);
            Player* second=nullptr;
            for (uint64 guid:guids)
            {
                Player* candidate=ObjectAccessor::FindPlayer(guid);
                if (!CompatibleChat(first,candidate,channel,scope) || _profiles[guid].nextTalk>_clock) continue;
                second=candidate;
                if (_profiles[first->GetGUID()].partner==guid) break;
            }
            if (!second) continue;
            Profile& profile=_profiles[first->GetGUID()];
            BotSocial::Topic topic=BotSocial::Topic::Journey;
            if (profile.level && first->getLevel()>profile.level) topic=BotSocial::Topic::Level;
            else if (first->GetHealthPct()<70.0f || (first->getPowerType()==POWER_MANA && first->GetMaxPower(POWER_MANA)>0 && (100.0f*first->GetPower(POWER_MANA)/first->GetMaxPower(POWER_MANA))<40.0f)) topic=BotSocial::Topic::Rest;
            else if (channel==SocialChannel::Raid) topic=BotSocial::Topic::Raid;
            else if (channel==SocialChannel::Guild) topic=BotSocial::Topic::Guild;
            else if (!first->GetGroup() && _settings.formParties && (_conversations%3)==0) topic=BotSocial::Topic::Party;
            else
            {
                for (uint16 slot=0;slot<MAX_QUEST_LOG_SIZE;++slot)
                    if (first->GetQuestSlotQuestId(slot)) { topic=BotSocial::Topic::Quest; break; }
                if (topic==BotSocial::Topic::Journey && !profile.meetings) topic=BotSocial::Topic::Greeting;
            }
            Conversation conversation;
            conversation.first=first->GetGUID();conversation.second=second->GetGUID();conversation.scope=scope;
            conversation.channel=channel;conversation.due=_clock;
            if (channel!=SocialChannel::LookingForGroup && !_chatCatalogue.Make(topic,BotSocial::GetPersonality(first->GetGUID()),second->GetName(),
                _conversations+BotSocial::Mix(second->GetGUID()),conversation.dialogue)) continue;
            if (channel==SocialChannel::LookingForGroup)
            {
                auto role=[](Player* bot)
                {
                    PlayerbotAI* ai=sPlayerbotMgr->GetBotAI(bot);uint8 const roles=ai ? ai->ComputeLfgRole() : 0;
                    return (roles & lfg::PLAYER_ROLE_TANK) ? "tank" : (roles & lfg::PLAYER_ROLE_HEALER) ? "healer" : "damage dealer";
                };
                BotSocial::Dialogue fallback;fallback.lines={{"Level "+std::to_string(first->getLevel())+" "+role(first)+" looking for a group. "+(first->getLevel()>=15 ? "Available for quests or a level-appropriate dungeon." : "Available for nearby quests."),
                    "Level "+std::to_string(second->getLevel())+" "+role(second)+" available too. Happy to group up.",
                    "Send either of us a party invite if you have room. Let's get a balanced group together."}};
                std::map<std::string,std::string> values={
                    {"{name}",second->GetName()},
                    {"{level}",std::to_string(first->getLevel())},{"{role}",role(first)},
                    {"{partner_level}",std::to_string(second->getLevel())},{"{partner_role}",role(second)},
                    {"{activity}",first->getLevel()>=15 ? "Available for quests or a level-appropriate dungeon." : "Available for nearby quests."}};
                if (!_chatCatalogue.Recruitment(values,_conversations+BotSocial::Mix(second->GetGUID()),fallback,conversation.dialogue)) continue;

            }
            _conversation=std::move(conversation);
            profile.nextTalk=_clock+_settings.botCooldown;profile.partner=second->GetGUID();profile.level=first->getLevel();++profile.meetings;
            Profile& response=_profiles[second->GetGUID()];response.nextTalk=profile.nextTalk;response.partner=first->GetGUID();++response.meetings;
            if (!response.level) response.level=second->getLevel();
            _zoneNextTalk[ZoneKey(first)]=_clock+_settings.zoneCooldown;
            if (channel==SocialChannel::General) _nextGeneral=_clock+_settings.generalCooldown;
            if (channel==SocialChannel::LookingForGroup) _nextLfg=_clock+_settings.lfgCooldown;
            _nextConversation=_clock+_settings.conversationInterval;++_conversations;
            ProcessConversation();
            return;
        }
    }
}

bool BotSocialMgr::BotOnlyGroup(Group* group) const
{
    if (!group || group->isLFGGroup() || group->isBGGroup() || group->isBFGroup()) return false;
    for (auto const& slot:group->GetMemberSlots())
    {
        Player* member=ObjectAccessor::FindPlayer(slot.guid);
        if (member && (!member->GetSession() || !member->GetSession()->IsBot())) return false;
        uint32 const account=member ? member->GetSession()->GetAccountId() : sObjectMgr->GetPlayerAccountIdByGUID(slot.guid);
        if (!sPlayerbotMgr->IsBotAccount(account)) return false;
    }
    return true;
}

void BotSocialMgr::LoadState()
{
    ReleaseCharterSigner();
    _stateLoaded=true;
    for (auto const& group:_groups)
        if (PlayerbotAI* ai=sPlayerbotMgr->GetBotAI(group.leader)) ai->ConfigureSocialLeadership(false,group.raid);
    _groups.clear();
    _guilds.clear();
    // Persist ownership, so unrelated guilds/groups can never be managed by name.
    if (_settings.enabled && (_settings.formParties || _settings.formRaids))
        CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS playerbots_social_groups (groupId INT UNSIGNED NOT NULL PRIMARY KEY, leaderGuid INT UNSIGNED NOT NULL, raid TINYINT UNSIGNED NOT NULL, expiresAt BIGINT UNSIGNED NOT NULL) ENGINE=InnoDB DEFAULT CHARSET=utf8");
    if (CharacterDatabase.Query("SHOW TABLES LIKE 'playerbots_social_groups'"))
        if (QueryResult result=CharacterDatabase.Query("SELECT groupId,leaderGuid,raid,expiresAt FROM playerbots_social_groups"))
            do
            {
                Field* fields=result->Fetch();uint32 const id=fields[0].GetUInt32();
                Group* group=sGroupMgr->GetGroupByDbStoreId(id);
                if (!group || !BotOnlyGroup(group) || GUID_LOPART(group->GetLeaderGUID())!=fields[1].GetUInt32()) { CharacterDatabase.PExecute("DELETE FROM playerbots_social_groups WHERE groupId=%u",id); continue; }
                uint64 const expires=fields[3].GetUInt64(),now=uint64(std::time(nullptr));
                _groups.push_back({id,group->GetLeaderGUID(),_clock+(expires>now ? std::min<uint64>((expires-now)*1000,_settings.groupLifetime) : 0),fields[2].GetUInt8()!=0,group->GetGUID()});
            } while (result->NextRow());
    if (_settings.enabled && _settings.formGuilds)
    {
        CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS playerbots_social_charters (ownerGuid INT UNSIGNED NOT NULL PRIMARY KEY, registrarGuid INT UNSIGNED NOT NULL, expiresAt BIGINT UNSIGNED NOT NULL, petitionGuid INT UNSIGNED NOT NULL DEFAULT 0, submitted TINYINT UNSIGNED NOT NULL DEFAULT 0) ENGINE=InnoDB DEFAULT CHARSET=utf8");
        CharacterDatabase.DirectExecute("CREATE TABLE IF NOT EXISTS playerbots_social_guilds (guildId INT UNSIGNED NOT NULL PRIMARY KEY, founderGuid INT UNSIGNED NOT NULL) ENGINE=InnoDB DEFAULT CHARSET=utf8");
    }
    _charter=Charter{};
    if (CharacterDatabase.Query("SHOW TABLES LIKE 'playerbots_social_charters'"))
        if (QueryResult pending=CharacterDatabase.Query("SELECT ownerGuid,registrarGuid,expiresAt,petitionGuid,submitted FROM playerbots_social_charters ORDER BY ownerGuid LIMIT 1"))
        {
            Field* fields=pending->Fetch();
            uint64 const expiry=fields[2].GetUInt64(),now=uint64(std::time(nullptr));
            _charter.owner=MAKE_NEW_GUID(fields[0].GetUInt32(),0,HIGHGUID_PLAYER);_charter.registrar=fields[1].GetUInt32();
            _charter.expires=_clock+(expiry>now ? std::min<uint64>((expiry-now)*1000,_settings.charterTimeout) : 0);
            if (fields[3].GetUInt32()) _charter.petition=MAKE_NEW_GUID(fields[3].GetUInt32(),0,HIGHGUID_ITEM);
            _charter.submitted=fields[4].GetUInt8()!=0;
        }
    if (CharacterDatabase.Query("SHOW TABLES LIKE 'playerbots_social_guilds'"))
        if (QueryResult result=CharacterDatabase.Query("SELECT guildId,founderGuid FROM playerbots_social_guilds"))
            do { Field* fields=result->Fetch();_guilds[fields[0].GetUInt32()]=MAKE_NEW_GUID(fields[1].GetUInt32(),0,HIGHGUID_PLAYER); } while (result->NextRow());
}

bool BotSocialMgr::IsAutonomousLeader(uint64 guid) const
{
    for (auto const& group:_groups)
        if (group.leader==guid) return true;
    return false;
}

bool BotSocialMgr::NeedsFullActivity(Player* player) const
{
    if (!_settings.enabled || !player) return false;
    if (IsCharterParticipant(player->GetGUID())) return true;
    Group* group=player->GetGroup();
    if (!group) return false;
    for (auto const& owned:_groups)
        if (owned.runtimeGuid==group->GetGUID() && _clock<owned.expires &&
            (owned.raid ? _settings.formRaids : _settings.formParties)) return true;
    return false;
}

bool BotSocialMgr::IsCharterParticipant(uint64 guid) const
{
    return _settings.enabled && _settings.formGuilds && _charter.owner &&
        (_clock<_charter.expires || _charter.petition) &&
        (_charter.owner==guid || _charter.signer==guid);
}

bool BotSocialMgr::IsCharterFounder(uint64 guid) const
{
    return _charter.owner==guid && IsCharterParticipant(guid);
}

void BotSocialMgr::MaintainGroups()
{
    for (auto it=_groups.begin();it!=_groups.end();)
    {
        Group* group=sGroupMgr->GetGroupByDbStoreId(it->id);
        if (group && group->GetGUID()!=it->runtimeGuid) group=nullptr;
        bool const owned=BotOnlyGroup(group);
        bool const expired=!_settings.enabled || (it->raid ? !_settings.formRaids : !_settings.formParties) || _clock>=it->expires;
        if (!group || !owned || expired || group->GetMembersCount()<(it->raid ? 10u : 5u))
        {
            if (Player* oldLeader=ObjectAccessor::FindPlayer(it->leader))
                if (PlayerbotAI* ai=sPlayerbotMgr->GetBotAI(oldLeader)) ai->ConfigureSocialLeadership(false,it->raid);
            CharacterDatabase.PExecute("DELETE FROM playerbots_social_groups WHERE groupId=%u",it->id);
            it=_groups.erase(it);
            // Relinquish a group containing a human or player-owned alt intact.
            if (group && owned) group->Disband();
            continue;
        }
        uint64 const leader=group->GetLeaderGUID();
        if (it->leader!=leader)
        {
            if (PlayerbotAI* previous=sPlayerbotMgr->GetBotAI(it->leader)) previous->ConfigureSocialLeadership(false,it->raid);
            CharacterDatabase.PExecute("UPDATE playerbots_social_groups SET leaderGuid=%u WHERE groupId=%u",GUID_LOPART(leader),it->id);
        }
        it->leader=leader;
        if (PlayerbotAI* ai=sPlayerbotMgr->GetBotAI(leader)) ai->ConfigureSocialLeadership(true,it->raid);
        ++it;
    }
}

void BotSocialMgr::FormGroup(std::vector<uint64> const& guids)
{
    if ((!_settings.formParties && !_settings.formRaids) || _groups.size()>=_settings.maxGroups) return;
    std::vector<BotSocial::Candidate> candidates;
    for (uint64 guid:guids)
    {
        Player* bot=ObjectAccessor::FindPlayer(guid);
        if (Available(bot)) candidates.push_back(Snapshot(bot));
    }
    for (auto const& leader:candidates)
    {
        bool raid=_settings.formRaids;
        auto roster=raid ? BotSocial::SelectRoster(leader,candidates,_settings,true) : std::vector<uint64>{};
        if (roster.empty() && _settings.formParties) { raid=false;roster=BotSocial::SelectRoster(leader,candidates,_settings,false); }
        if (roster.empty()) continue;
        Player* first=ObjectAccessor::FindPlayer(roster[0]);
        if (!Available(first)) continue;
        std::vector<Player*> members;
        for (uint64 guid:roster)
        {
            Player* member=ObjectAccessor::FindPlayer(guid);
            if (Available(member) && (member==first || first->IsWithinLOSInMap(member))) members.push_back(member);
        }
        if (members.size()!=roster.size()) continue;
        std::unique_ptr<Group> holder(new Group());
        if (!holder->Create(first)) return;
        Group* group=holder.release();sGroupMgr->AddGroup(group);
        if (raid) group->ConvertToRaid();
        for (std::size_t i=1;i<members.size();++i)
            if (!group->AddMember(members[i])) { group->Disband();return; }
        uint32 const id=group->GetDbStoreId();
        _groups.push_back({id,first->GetGUID(),_clock+_settings.groupLifetime,raid,group->GetGUID()});
        CharacterDatabase.PExecute("REPLACE INTO playerbots_social_groups (groupId,leaderGuid,raid,expiresAt) VALUES (%u,%u,%u,%llu)",
            id,GUID_LOPART(first->GetGUID()),uint32(raid),static_cast<unsigned long long>(std::time(nullptr)+_settings.groupLifetime/1000));
        if (PlayerbotAI* ai=sPlayerbotMgr->GetBotAI(first)) ai->ConfigureSocialLeadership(true,raid);
        if (raid) ++_raidsFormed;else ++_partiesFormed;
        SF_LOG_INFO("modules","[mod-playerbots] Social %s formed: leader %s, %u members.",raid ? "raid" : "party",first->GetName().c_str(),uint32(members.size()));
        return; // At most one group creation per configured interval.
    }
}

void BotSocialMgr::Update(uint32 diff)
{
    _clock+=diff;
    if (!_stateLoaded) LoadState();
    ProcessConversation();
    if (_clock<_nextSweep) return;
    _nextSweep=_clock+10000;
    MaintainGroups();
    if (!_settings.enabled) return;
    std::vector<uint64> all;sPlayerbotMgr->GetBotGuids(all);std::sort(all.begin(),all.end());
    std::unordered_set<uint64> online(all.begin(),all.end());
    for (auto it=_profiles.begin();it!=_profiles.end();)
        if (!online.count(it->first)) it=_profiles.erase(it);else ++it;
    for (auto it=_zoneNextTalk.begin();it!=_zoneNextTalk.end();)
        if (it->second<=_clock) it=_zoneNextTalk.erase(it);else ++it;
    if (all.empty()) return;
    for(auto it=_bgNextTalk.begin();it!=_bgNextTalk.end();)
        if(it->second<=_clock)it=_bgNextTalk.erase(it);else ++it;
    BattlegroundChat(all);
    // A rotating bounded window avoids a bot-pair scan across the whole population.
    std::vector<uint64> window;
    for (std::size_t i=0;i<std::min<std::size_t>(256,all.size());++i) window.push_back(all[(_cursor+i)%all.size()]);
    _cursor=(_cursor+32)%all.size();
    if (_settings.requireAudience && _settings.chat && !_settings.quiet)
    {
        // Prioritize actual listeners. Keep pair selection bounded even with a large pool.
        std::vector<uint64> audible;
        for (std::size_t i=0;i<all.size() && audible.size()<256;++i)
        {
            uint64 const guid=all[(_cursor+i)%all.size()];
            Player* bot=ObjectAccessor::FindPlayer(guid);
            if (!Eligible(bot)) continue;
            for (SocialChannel channel:{SocialChannel::Say,SocialChannel::Party,SocialChannel::Guild,SocialChannel::Raid,SocialChannel::General,SocialChannel::LookingForGroup})
                if (_settings.CanSpeak(channel) && HasAudience(bot,channel)) { audible.push_back(guid);break; }
        }
        StartConversation(audible);
    }
    else StartConversation(window);
    AdvanceCharter(all);
    RecruitHumans();
    if (_clock>=_nextFormation) { _nextFormation=_clock+_settings.formationInterval;FormGroup(window); }
    if (_clock>=_nextGuild) { _nextGuild=_clock+_settings.guildInterval;MaintainGuilds(window); }
}

std::string BotSocialMgr::Status() const
{
    std::ostringstream text;
    text<<"enabled="<<_settings.enabled<<", chat="<<_settings.chat<<", quiet="<<_settings.quiet
        <<", general="<<_settings.general<<", lfg="<<_settings.lfg
        <<", battleground chat="<<_settings.battleground<<", bg lines="<<_bgLines
        <<", parties="<<_settings.formParties<<", raids="<<_settings.formRaids<<", guilds="<<_settings.formGuilds<<", human recruitment="<<_settings.recruitHumans
        <<"; conversations="<<_conversations<<", lines="<<_lines<<", active groups="<<_groups.size()
        <<", general/LFG lines="<<_generalLines<<"/"<<_lfgLines
        <<", formed parties/raids/guilds="<<_partiesFormed<<"/"<<_raidsFormed<<"/"<<_guildsFormed;
    text<<"; chat catalogue "<<ChatCatalogueStatus();
    text<<"; guild cap/faction="<<_settings.maxGuildsPerFaction;
    if (_charter.owner)
        text<<", charter founder="<<GUID_LOPART(_charter.owner)
            <<", stage="<<(_charter.submitted ? "turn-in" : (_charter.petition ? "signatures" : "purchase"))
            <<", signatures="<<_charter.signatures<<", signer="<<GUID_LOPART(_charter.signer);
    return text.str();
}
