/*
 * This file is part of Project SkyFire https://www.projectskyfire.org.
 * See LICENSE.md file for Copyright information
 */
#ifndef SKYFIRE_BOT_SOCIAL_CHAT_CATALOGUE_H
#define SKYFIRE_BOT_SOCIAL_CHAT_CATALOGUE_H
#include "BotSocialPolicy.h"
#include <map>
#include <iterator>
#include <utility>

namespace BotSocial
{
    // A world-thread cache. Database reads occur only at startup or explicit reload.
    class ChatCatalogue
    {
        struct Exchange { std::uint32_t weight; Dialogue dialogue; };
        struct Callout { std::uint32_t weight; unsigned carrying; std::string text; };
        std::array<std::vector<Exchange>,9> _dialogues;
        std::map<std::string,std::vector<Callout>> _callouts;
        std::size_t _exchangeCount=0, _calloutCount=0;
        static bool Line(std::string const& text)
        {
            if (text.empty() || text.size()>200 || text.find_first_of("\r\n")!=std::string::npos ||
                text.find('\0')!=std::string::npos) return false;
            std::string plain=text;
            static char const* const tokens[]={"{name}","{level}","{role}","{partner_level}","{partner_role}","{activity}"};
            for (char const* token:tokens)
            {
                auto const position=plain.find(token);
                if (position!=std::string::npos) plain.erase(position,std::string(token).size());
            }
            return plain.find_first_of("{}") == std::string::npos;
        }
        Exchange const* Choose(unsigned topic,std::uint32_t variant) const
        {
            if (topic>=_dialogues.size()) return nullptr;
            auto const& rows=_dialogues[topic];std::uint64_t total=0;
            for (auto const& row:rows) total+=row.weight;
            if (!total) return nullptr;
            std::uint64_t pick=variant%total;
            for (auto const& row:rows)
            {
                if (pick>=row.weight) { pick-=row.weight;continue; }
                return &row;
            }
            return nullptr;
        }
        static std::string Render(std::string text,std::string const& partner)
        {
            auto const position=text.find("{name}");
            if (position!=std::string::npos) text.replace(position,6,partner);
            return text;
        }
    public:
        bool loaded=false;
        std::size_t rejected=0;
        std::size_t ExchangeCount() const { return _exchangeCount; }
        std::size_t CalloutCount() const { return _calloutCount; }
        bool AddDialogue(unsigned topic,std::uint32_t weight,Dialogue const& dialogue)
        {
            if (topic>=_dialogues.size() || !weight || weight>10000) return false;
            for (auto const& text:dialogue.lines)
            {
                if (!Line(text)) return false;
                if (topic<8)
                {
                    std::string plain=Render(text,"");
                    if (plain.find_first_of("{}")!=std::string::npos) return false;
                }
            }
            _dialogues[topic].push_back({weight,dialogue});++_exchangeCount;return true;
        }
        bool AddCallout(std::string const& objective,unsigned carrying,std::uint32_t weight,std::string const& text)
        {
            static char const* const keys[]={"CaptureGraveyard","DefendGraveyard","AttackCaptain","AttackGeneral",
                "RideBoat","BoardSiege","BombardGate","DefendSiege","TakeRelic","Prepare","ExitStart",
                "CaptureTower","DefendTower","AssaultBase","DefendBase","DeliverFlag","ReturnHome",
                "HuntCarrier","EscortCarrier","TakeFlag","RecoverFlag","ReturnFlag","Guard","default"};
            if (carrying>2 || !weight || weight>10000 || !Line(text) || text.find_first_of("{}")!=std::string::npos ||
                std::find(std::begin(keys),std::end(keys),objective)==std::end(keys)) return false;
            _callouts[objective].push_back({weight,carrying,text});++_calloutCount;return true;
        }
        bool Make(Topic topic,Personality personality,std::string const& partner,std::uint32_t variant,Dialogue& result) const
        {
            if (static_cast<unsigned>(topic)>=8 || static_cast<unsigned>(personality)>=4) return false;
            if (!loaded) { result=MakeDialogue(topic,personality,partner,variant);return true; }
            auto const* row=Choose(static_cast<unsigned>(topic),variant);
            if (!row) return false; // Disabled database topics stay silent.
            for (unsigned i=0;i<3;++i) result.lines[i]=Render(row->dialogue.lines[i],partner);
            static char const* const openings[]={"","Right, ","Well, ","Come to think of it, "};
            unsigned const style=static_cast<unsigned>(personality);
            if (style>=4) return false;
            result.lines[0]=std::string(openings[style])+result.lines[0];
            for (auto const& text:result.lines) if (text.size()>=255) return false;
            return true;
        }
        bool Recruitment(std::map<std::string,std::string> const& values,std::uint32_t variant,
            Dialogue const& fallback,Dialogue& result) const
        {
            if (!loaded) { result=fallback;return true; }
            auto const* row=Choose(8,variant);if (!row) return false;
            result=row->dialogue;
            for (auto& text:result.lines)
            {
                for (auto const& value:values)
                {
                    auto const at=text.find(value.first);
                    if (at!=std::string::npos) text.replace(at,value.first.size(),value.second);
                }
                if (text.size()>=255 || text.find_first_of("{}")!=std::string::npos) return false;
            }
            return true;
        }
        bool Battle(std::string const& objective,bool carrying,std::uint32_t variant,char const* fallback,std::string& result) const
        {
            if (!loaded) { result=fallback;return true; }
            auto const it=_callouts.find(objective);if (it==_callouts.end()) return false;
            std::uint64_t total=0;
            for (auto const& row:it->second) if (row.carrying==2 || row.carrying==unsigned(carrying)) total+=row.weight;
            if (!total) return false;
            std::uint64_t pick=variant%total;
            for (auto const& row:it->second)
            {
                if (row.carrying!=2 && row.carrying!=unsigned(carrying)) continue;
                if (pick>=row.weight) { pick-=row.weight;continue; }
                result=row.text;return true;
            }
            return false;
        }
    };
}
#endif
