/* This file is part of Project SkyFire. See LICENSE.md. */
#ifndef SF_BOT_BATTLEGROUND_MGR_H
#define SF_BOT_BATTLEGROUND_MGR_H
#include "Define.h"
#include "BotBattlegroundTactics.h"
#include "BotBattlegroundQueueDelay.h"
#include <string>
#include <unordered_map>
#include <unordered_set>
class Player;
class BotBattlegroundMgr
{
public:
    static BotBattlegroundMgr* instance();
    void LoadConfig();
    void Update(uint32 diff); // World-thread map-update barrier only.
    std::string Status() const;
    bool Owns(uint64 guid) const;
    bool NeedsFullActivity(uint64 guid) const;
    BotBattlegroundTactics::Plan const* GetPlan(uint64 guid) const;
private:
    bool Eligible(Player* player) const;
    bool _enabled=false, _createMissing=false;
    uint32 _timer=0, _interval=1000, _maximum=160;
    uint32 _joins=0, _entries=0, _withdrawals=0, _humanQueues=0;
    uint32 _humanQueueDelay=180000, _delayedQueues=0, _nextFillDelay=0;
    BotBattlegroundQueueDelay _queueDelay;
    std::unordered_map<uint64,uint32> _queued;
    std::unordered_map<uint64,uint32> _matches;
    std::unordered_set<uint64> _reserves;
    std::unordered_map<std::string,uint64> _reserveSlots;
    std::unordered_map<std::string,uint32> _nextReserveSlot;
    std::unordered_map<uint64,BotBattlegroundTactics::Plan> _plans;
};
#define sBotBattlegroundMgr BotBattlegroundMgr::instance()
#endif
