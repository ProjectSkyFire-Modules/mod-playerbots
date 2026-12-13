/* This file is part of Project SkyFire. See LICENSE.md. */
#ifndef SF_BOT_BATTLEGROUND_QUEUE_DELAY_H
#define SF_BOT_BATTLEGROUND_QUEUE_DELAY_H
#include <cstdint>
#include <map>
#include <utility>

// A continuous human presence shares one wait across both factions. Native
// group join times preserve elapsed time across manager scans and config reloads.
class BotBattlegroundQueueDelay
{
public:
    using Key=std::pair<std::uint32_t,std::uint32_t>; // Queue and native bracket.
    void BeginScan() { for(auto& entry:_queues)entry.second.observed=false; }
    void Observe(Key key,std::uint32_t joined,std::uint32_t now)
    {
        auto result=_queues.emplace(key,Window{joined,true});
        Window& window=result.first->second;
        // Unsigned elapsed comparisons also work across the native clock wrap.
        if(std::uint32_t(now-joined)>std::uint32_t(now-window.firstJoin))window.firstJoin=joined;
        window.observed=true;
    }
    void EndScan()
    {
        for(auto it=_queues.begin();it!=_queues.end();)
            if(!it->second.observed)it=_queues.erase(it);else ++it;
    }
    std::uint32_t Remaining(Key key,std::uint32_t now,std::uint32_t delay) const
    {
        auto it=_queues.find(key);
        if(it==_queues.end())return delay;
        std::uint32_t const elapsed=now-it->second.firstJoin;
        return elapsed>=delay?0:delay-elapsed;
    }
private:
    struct Window {std::uint32_t firstJoin;bool observed;};
    std::map<Key,Window> _queues;
};
#endif
