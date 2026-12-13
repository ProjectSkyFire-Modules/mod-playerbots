/*
 * This file is part of Project SkyFire https://www.projectskyfire.org.
 * See LICENSE.md file for Copyright information
 */
#ifndef SKYFIRE_BOT_SOCIAL_POLICY_H
#define SKYFIRE_BOT_SOCIAL_POLICY_H

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace BotSocial
{
    enum class Channel { Say, Party, Guild, Raid, General, LookingForGroup, Battleground };
    enum class Role { Tank, Healer, Damage };
    enum class Topic { Greeting, Rest, Quest, Level, Party, Guild, Raid, Journey };
    enum class Personality { Friendly, Practical, Cautious, Adventurous };

    inline std::uint32_t Mix(std::uint64_t guid)
    {
        guid ^= guid >> 33; guid *= 0xff51afd7ed558ccdULL;
        guid ^= guid >> 33; guid *= 0xc4ceb9fe1a85ec53ULL;
        return std::uint32_t(guid ^ (guid >> 33));
    }
    inline Personality GetPersonality(std::uint64_t guid) { return Personality(Mix(guid) % 4); }

    struct Settings
    {
        bool enabled = false;
        bool chat = true;
        bool quiet = false;
        bool say = true, party = true, guild = true, raid = true;
        bool general = true, lfg = true;
        bool battleground = true;
        bool requireAudience = true;
        bool formParties = false, formRaids = false, formGuilds = false;
        bool recruitHumans = false, askHumanSignatures = false;
        std::uint32_t conversationInterval = 90000;
        std::uint32_t replyDelay = 5000;
        std::uint32_t lineInterval = 3000;
        std::uint32_t botCooldown = 300000;
        std::uint32_t zoneCooldown = 90000;
        std::uint32_t generalCooldown = 180000, lfgCooldown = 300000;
        std::uint32_t battlegroundCooldown = 45000;
        std::uint32_t formationInterval = 60000;
        std::uint32_t guildInterval = 300000;
        std::uint32_t groupLifetime = 1800000;
        std::uint32_t maxGroups = 10, maxGuildsPerFaction = 3, maxGuildMembers = 50;
        std::uint32_t levelRange = 5, raidMinLevel = 90;
        std::uint32_t humanCooldown = 1800000, humanInterval = 60000, charterTimeout = 3600000;
        float registrarRange = 200.0f;
        float signatureSearchRange = 2000.0f;
        float chatRange = 25.0f, recruitRange = 100.0f;

        bool CanSpeak(Channel channel) const
        {
            if (!enabled || !chat || quiet) return false;
            switch (channel)
            {
                case Channel::Say: return say;
                case Channel::Party: return party;
                case Channel::Guild: return guild;
                case Channel::Raid: return raid;
                case Channel::General: return general;
                case Channel::LookingForGroup: return lfg;
                case Channel::Battleground: return battleground;
            }
            return false;
        }
    };

    inline bool CanOfferHuman(Settings const& settings,bool charter,std::uint64_t now,
        std::uint64_t globalReady,std::uint64_t accountReady)
    {
        return settings.enabled && settings.formGuilds && !settings.quiet &&
            (charter ? settings.askHumanSignatures : settings.recruitHumans) &&
            now>=globalReady && now>=accountReady;
    }

    // Snapshots contain no Player pointers and can be checked without core state.
    struct Candidate
    {
        std::uint64_t guid = 0;
        std::uint32_t team = 0, map = 0, instance = 0, zone = 0, level = 0, guild = 0;
        float x = 0, y = 0, z = 0;
        Role role = Role::Damage;
        bool available = false;
    };

    inline bool CanRecruit(Candidate const& leader, Candidate const& member, Settings const& settings, bool raid)
    {
        if (!leader.available || !member.available || leader.team != member.team ||
            leader.map != member.map || leader.instance != member.instance || leader.zone != member.zone)
            return false;
        std::uint32_t const difference = leader.level > member.level ? leader.level-member.level : member.level-leader.level;
        if (difference > settings.levelRange) return false;
        if (raid && (leader.level < settings.raidMinLevel || member.level < settings.raidMinLevel ||
            !leader.guild || leader.guild != member.guild)) return false;
        float const dx = leader.x-member.x, dy = leader.y-member.y, dz = leader.z-member.z;
        return dx*dx+dy*dy+dz*dz <= settings.recruitRange*settings.recruitRange;
    }

    // Assemble a complete 1/1/3 party or 2/2/6 raid. No partial groups are created.
    inline std::vector<std::uint64_t> SelectRoster(Candidate const& leader,
        std::vector<Candidate> const& candidates, Settings const& settings, bool raid)
    {
        if (leader.role != Role::Tank || !CanRecruit(leader,leader,settings,raid)) return {};
        std::array<unsigned,3> needed = raid ? std::array<unsigned,3>{{2,2,6}} : std::array<unsigned,3>{{1,1,3}};
        std::vector<std::uint64_t> result{leader.guid};
        --needed[0];
        for (auto const& candidate : candidates)
        {
            if (candidate.guid == leader.guid || std::find(result.begin(),result.end(),candidate.guid) != result.end() ||
                !CanRecruit(leader,candidate,settings,raid)) continue;
            auto const role = static_cast<unsigned>(candidate.role);
            if (!needed[role]) continue;
            result.push_back(candidate.guid); --needed[role];
        }
        return needed[0] || needed[1] || needed[2] ? std::vector<std::uint64_t>{} : result;
    }

    struct SignatureCandidate { std::uint64_t guid; float distance; };
    template<class Reachable>
    std::uint64_t SelectCharterSigner(std::vector<SignatureCandidate> candidates,std::size_t budget,Reachable reachable)
    {
        std::sort(candidates.begin(),candidates.end(),[](SignatureCandidate const& a,SignatureCandidate const& b)
        { return a.distance!=b.distance ? a.distance<b.distance : a.guid<b.guid; });
        for (auto const& candidate:candidates)
        {
            if (!budget--) break;
            if (reachable(candidate.guid)) return candidate.guid;
        }
        return 0;
    }

    struct Dialogue { std::array<std::string,3> lines; };
    inline Dialogue MakeDialogue(Topic topic, Personality personality, std::string const& partner, unsigned variant)
    {
        // Each row is one coherent exchange, rather than independently sampled replies.
        static char const* const exchanges[8][3][3] = {
            {{"Good to see another traveller, {name}.","Likewise. How is the road treating you?","Better with some company."},
             {"You look like you know your way around, {name}.","I know which paths usually get me into trouble.","That is a useful start."},
             {"Taking a moment between adventures, {name}?","Just long enough to catch my breath.","Then may the next stretch be a good one."}},
            {{"I need a short breather, {name}.","Take your time. We will get further with everyone ready.","Thanks. A little rest goes a long way."},
             {"My supplies could use a refill, {name}.","Best to sort that out before another fight.","Agreed. Preparation first."},
             {"A quiet moment sounds good, {name}.","Even adventurers need those.","Especially adventurers."}},
            {{"Still working through the local jobs, {name}.","There always seems to be someone who needs a hand.","At least the road gives us plenty to do."},
             {"These errands have taken me all over, {name}.","You get to know a place that way.","And every creature that wants to bite you."},
             {"One task at a time, eh, {name}?","That is how a long list gets shorter.","I will keep at it."}},
            {{"I am getting the hang of this, {name}.","Practice is starting to pay off?","Aye. I feel stronger than when I arrived."},
             {"Another level of experience behind me, {name}.","Then the next challenge should be a little easier.","Or a little bigger. We will see."},
             {"I have learned a few things since we last stopped, {name}.","The road is a demanding teacher.","But a useful one."}},
            {{"Shall we tackle the next stretch together, {name}?","A balanced group would make it easier.","I will keep an eye out for the right company."},
             {"Could use some company for these jobs, {name}.","A tank, a healer, and a few steady hands?","That sounds like a plan."},
             {"We could get more done as a team, {name}.","As long as everyone knows their role.","Agreed. No rushing ahead alone."}},
            {{"How is guild life treating you, {name}?","It is good to have familiar faces along the way.","That is what makes a guild worth joining."},
             {"We should make time for a guild outing, {name}.","Something everyone can contribute to?","Exactly. We grow stronger together."},
             {"Good company makes a long journey easier, {name}.","That is why I like having a guild.","Then here is to the next adventure."}},
            {{"We will need a proper roster before a raid, {name}.","Two tanks, healers, and damage dealers who stay together.","And a clear plan before the first pull."},
             {"Thinking about a guild raid, {name}.","Let us check the roster before making promises.","Preparation beats a long run back."},
             {"A raid takes more than a crowd, {name}.","Everyone has a job, and everyone needs to be ready.","Then we assemble carefully."}},
            {{"There is always another road to try, {name}.","And usually something interesting at the far end.","Let us hope it is worth the walk."},
             {"Have you enjoyed travelling around here, {name}?","It has certainly kept me busy.","Same here. Never a dull journey."},
             {"I wonder what the next stop holds, {name}.","Probably more work. Hopefully a decent meal.","I could live with that."}}
        };
        Dialogue result;
        for (unsigned i=0;i<3;++i)
        {
            result.lines[i] = exchanges[static_cast<unsigned>(topic)][variant%3][i];
            auto const position = result.lines[i].find("{name}");
            if (position != std::string::npos) result.lines[i].replace(position,6,partner);
        }
        static char const* const openings[] = {"", "Right, ", "Well, ", "Come to think of it, "};
        result.lines[0] = std::string(openings[static_cast<unsigned>(personality)])+result.lines[0];
        return result;
    }
}
#endif
