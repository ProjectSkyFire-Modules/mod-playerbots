/*
 * This file is part of Project SkyFire https://www.projectskyfire.org.
 * See LICENSE.md file for Copyright information
 */
#ifndef SKYFIRE_BOT_SOCIAL_MGR_H
#define SKYFIRE_BOT_SOCIAL_MGR_H
#include "Define.h"
#include "BotSocialPolicy.h"
#include "BotSocialChatCatalogue.h"
#include <string>
#include <unordered_map>
#include <vector>
class Player;
class Group;
class Channel;

// Configuration, catalogue reloads and Update run on the world thread.
class BotSocialMgr
{
public:
    static BotSocialMgr* instance();
    void LoadConfig();
    bool ReloadChatCatalogue();
    std::string ChatCatalogueStatus() const;
    void Update(uint32 diff);
    bool IsAutonomousLeader(uint64 guid) const;
    bool NeedsFullActivity(Player* player) const;
    bool IsCharterFounder(uint64 guid) const;
    bool IsCharterParticipant(uint64 guid) const;
    std::string Status() const;
    bool CanRecruitPoolBot(Player* requester, Player* bot) const;
private:
    struct Profile { uint64 nextTalk=0, partner=0; uint32 level=0, meetings=0; };
    struct Conversation
    {
        uint64 first=0, second=0, due=0, scope=0;
        BotSocial::Channel channel=BotSocial::Channel::Say;
        BotSocial::Dialogue dialogue;
        unsigned turn=0;
    };
    struct SocialGroup { uint32 id=0; uint64 leader=0, expires=0; bool raid=false; uint64 runtimeGuid=0; };
    struct Charter
    {
        uint64 owner=0, expires=0, nextAction=0;
        uint32 registrar=0;
        uint64 petition=0;
        bool submitted=false;
        uint64 signer=0, signerUntil=0;
        uint32 signatures=0;
        std::unordered_map<uint64,uint64> unreachableUntil;
    };
    bool Eligible(Player* player) const;
    bool Available(Player* player) const;
    BotSocial::Candidate Snapshot(Player* player) const;
    bool CompatibleChat(Player* first, Player* second, BotSocial::Channel channel, uint64 scope) const;
    bool HasAudience(Player* player, BotSocial::Channel channel) const;
    bool NativeChannelName(Player* player, BotSocial::Channel channel, std::string& name) const;
    Channel* NativeChannel(Player* player, BotSocial::Channel channel, bool join) const;
    bool SendLine(Player* speaker, Player* partner, BotSocial::Channel channel, uint64 scope, std::string const& line);
    void StartConversation(std::vector<uint64> const& guids);
    void ProcessConversation();
    void BattlegroundChat(std::vector<uint64> const& guids);
    void FormGroup(std::vector<uint64> const& guids);
    void MaintainGroups();
    void MaintainGuilds(std::vector<uint64> const& guids);
    void AdvanceCharter(std::vector<uint64> const& guids);
    void RecruitHumans();
    void ClearCharter();
    void ReleaseCharterSigner();
    bool CharterAvailable(Player* player) const;
    void LoadState();
    bool BotOnlyGroup(Group* group) const;
    bool IsOwnedGuild(uint32 id) const;
    BotSocial::Settings _settings;
    BotSocial::ChatCatalogue _chatCatalogue;
    std::unordered_map<uint64,Profile> _profiles;
    std::unordered_map<uint64,uint64> _zoneNextTalk;
    std::unordered_map<uint64,uint64> _bgNextTalk;
    std::vector<SocialGroup> _groups;
    std::unordered_map<uint32,uint64> _guilds;
    Conversation _conversation;
    Charter _charter;
    std::unordered_map<uint32,uint64> _humanNextOffer;
    uint64 _nextHumanOffer=0;
    uint64 _nextGeneral=0, _nextLfg=0;
    uint32 _generalLines=0, _lfgLines=0;
    uint32 _bgLines=0;
    bool _stateLoaded=false;
    uint64 _clock=0, _nextConversation=0, _nextLine=0, _nextFormation=0, _nextGuild=0, _nextSweep=0;
    std::size_t _cursor=0;
    uint32 _conversations=0, _lines=0, _partiesFormed=0, _raidsFormed=0, _guildsFormed=0;
};
#define sBotSocialMgr BotSocialMgr::instance()
#endif
