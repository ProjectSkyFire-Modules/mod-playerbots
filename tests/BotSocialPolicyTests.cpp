#include "../src/BotSocialPolicy.h"
#include "../src/BotTravelPolicy.h"
#include <cstdlib>
#include <iostream>
#include <set>

namespace
{
    void Check(bool value,char const* message)
    {
        if (!value) { std::cerr<<message<<'\n';std::exit(1); }
    }
    BotSocial::Candidate Bot(unsigned id,BotSocial::Role role)
    {
        BotSocial::Candidate bot;
        bot.guid=id;bot.team=1;bot.map=0;bot.zone=10;bot.level=90;bot.guild=7;
        bot.role=role;bot.available=true;return bot;
    }
}
int main()
{
    using namespace BotSocial;
    Check(!BotTravel::Arrived(0,0,140,3),"Travel arrived on the roof above an indoor destination");
    Check(BotTravel::Arrived(1,1,1,3),"Travel rejected a nearby destination");
    Check(!BotTravel::Arrived(2,2,2,3),"Travel ignored vertical distance at the arrival boundary");
    std::vector<SignatureCandidate> signers{{9,20},{1,5},{2,10}};
    unsigned routeChecks=0;
    auto reachable=[&](std::uint64_t id) { ++routeChecks;return id==2; };
    Check(SelectCharterSigner(signers,12,reachable)==2 && routeChecks==2,"Charter did not choose the nearest reachable signer");
    routeChecks=0;
    Check(SelectCharterSigner(signers,1,reachable)==0 && routeChecks==1,"Charter exceeded its route-search budget");
    Check(SelectCharterSigner(std::vector<SignatureCandidate>{},12,reachable)==0,"Empty charter candidate list selected a signer");
    Settings settings;
    for (auto channel:{Channel::Say,Channel::Party,Channel::Guild,Channel::Raid,Channel::General,Channel::LookingForGroup,Channel::Battleground})
        Check(!settings.CanSpeak(channel),"Disabled social feature spoke");
    settings.enabled=true;settings.formParties=true;settings.formRaids=true;settings.formGuilds=true;
    for (auto channel:{Channel::Say,Channel::Party,Channel::Guild,Channel::Raid,Channel::General,Channel::LookingForGroup,Channel::Battleground})
        Check(settings.CanSpeak(channel),"Enabled channel was blocked");
    settings.quiet=true;
    for (auto channel:{Channel::Say,Channel::Party,Channel::Guild,Channel::Raid,Channel::General,Channel::LookingForGroup,Channel::Battleground})
        Check(!settings.CanSpeak(channel),"Quiet mode leaked a channel");
    Check(settings.formParties && settings.formRaids && settings.formGuilds,"Quiet changed social actions");
    settings.quiet=false;settings.general=false;
    Check(!settings.CanSpeak(Channel::General) && settings.CanSpeak(Channel::LookingForGroup),"General and LFG switches are not independent");
    settings.general=true;settings.chat=false;
    Check(!settings.CanSpeak(Channel::Guild),"Chat disable leaked guild speech");
    settings.chat=true;settings.battleground=false;
    Check(!settings.CanSpeak(Channel::Battleground) && settings.CanSpeak(Channel::Raid),"Battleground chat switch muted unrelated channels");
    settings.battleground=true;settings.chat=false;
    Check(!settings.CanSpeak(Channel::Battleground),"Master chat switch leaked battleground speech");
    settings.chat=true;settings.say=false;
    Check(!settings.CanSpeak(Channel::Say) && settings.CanSpeak(Channel::Party),"Channel controls are not independent");
    settings.recruitHumans=true;
    Check(CanOfferHuman(settings,false,100,100,100),"Ready invitation was blocked");
    Check(!CanOfferHuman(settings,true,100,0,0),"Human charter requests enabled implicitly");
    settings.askHumanSignatures=true;
    Check(CanOfferHuman(settings,true,100,0,0),"Enabled signature request was blocked");
    Check(!CanOfferHuman(settings,false,100,101,0),"Global human offer cooldown ignored");
    Check(!CanOfferHuman(settings,true,100,0,101),"Per-account signature cooldown ignored");
    settings.quiet=true;
    Check(!CanOfferHuman(settings,false,100,0,0) && !CanOfferHuman(settings,true,100,0,0),"Quiet mode leaked human offers");
    settings.quiet=false;

    auto leader=Bot(1,Role::Tank);
    std::vector<Candidate> party{leader,Bot(2,Role::Healer),Bot(3,Role::Damage),Bot(4,Role::Damage),Bot(5,Role::Damage)};
    Check(SelectRoster(leader,party,settings,false).size()==5,"Balanced party rejected");
    auto missing=party;missing[1].role=Role::Damage;
    Check(SelectRoster(leader,missing,settings,false).empty(),"Party formed without healer");
    for (unsigned fault=0;fault<8;++fault)
    {
        auto wrong=party;
        switch (fault)
        {
            case 0:wrong[1].team=2;break;
            case 1:wrong[1].map=1;break;
            case 2:wrong[1].instance=1;break;
            case 3:wrong[1].zone=11;break;
            case 4:wrong[1].available=false;break;
            case 5:wrong[1].level=70;break;
            case 6:wrong[1].x=settings.recruitRange+1;break;
            case 7:wrong[1].guid=leader.guid;break;
        }
        Check(SelectRoster(leader,wrong,settings,false).empty(),"Invalid recruit entered a party");
    }
    auto duplicate=party;duplicate[4].guid=duplicate[3].guid;
    Check(SelectRoster(leader,duplicate,settings,false).empty(),"Duplicate member counted twice");
    std::vector<Candidate> raid=party;raid.push_back(Bot(6,Role::Tank));raid.push_back(Bot(7,Role::Healer));
    for (unsigned id=8;id<=10;++id) raid.push_back(Bot(id,Role::Damage));
    auto roster=SelectRoster(leader,raid,settings,true);
    Check(roster.size()==10 && std::set<std::uint64_t>(roster.begin(),roster.end()).size()==10,"Raid composition invalid");
    raid[9].guild=8;
    Check(SelectRoster(leader,raid,settings,true).empty(),"Raid recruited outside its guild");
    raid[9].guild=7;raid[9].level=89;
    Check(SelectRoster(leader,raid,settings,true).empty(),"Raid minimum level ignored");

    Check(Mix(1ULL)==885181228u,"Stable personality seed changed");
    Check(Mix(2ULL)==1694925799u,"Stable personality seed changed");
    Check(Mix(100ULL)==2773101666u,"Stable personality seed changed");
    Check(Mix(4294967297ULL)==2882921735u,"Stable personality seed changed");
    std::set<unsigned> personalities;
    for (unsigned id=1;id<200;++id)
    {
        personalities.insert(unsigned(GetPersonality(id)));
    }
    Check(personalities.size()==4,"Personalities lack variation");
    for (unsigned topic=0;topic<8;++topic)
        for (unsigned variant=0;variant<3;++variant)
        {
            auto exchange=MakeDialogue(Topic(topic),Personality::Friendly,"Alen",variant);
            Check(exchange.lines[0].find("Alen")!=std::string::npos,"Partner name missing");
            for (auto const& line:exchange.lines)
                Check(!line.empty() && line.size()<255 && line.find("{name}")==std::string::npos,"Invalid chat line");
        }
    std::cout<<"Social quiet/channel controls, roster eligibility, role balance and dialogue checks passed.\n";
}
