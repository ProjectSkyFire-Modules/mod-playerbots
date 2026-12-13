/* This file is part of Project SkyFire. See LICENSE.md. */
#ifndef SF_BOT_ALTERAC_VALLEY_TACTICS_H
#define SF_BOT_ALTERAC_VALLEY_TACTICS_H
#include <array>
namespace BotAlteracValleyTactics
{
    enum class State { Neutral=0, Assaulted=1, Destroyed=2, Controlled=3 };
    enum class Action { None, Assault, Recapture, Hold, Guard };
    enum class Job { Defense, Graveyard, Tower, Strike };
    struct Node
    {
        State state=State::Neutral;
        unsigned owner=0,totalOwner=0,previousOwner=0;
        float distance=0;
    };
    struct Assignment { Job job; unsigned lane; };
    inline Assignment Assign(unsigned slot)
    {
        unsigned const squad=(slot/5)%8;
        return squad==0?Assignment{Job::Defense,0}:squad<3?Assignment{Job::Graveyard,squad-1}:
            squad<5?Assignment{Job::Tower,squad-3}:Assignment{Job::Strike,squad-5};
    }
    inline Action Read(Node const& node,unsigned team)
    {
        if(node.state==State::Destroyed)return Action::None;
        if(node.state==State::Assaulted)
        {
            if(node.owner==team)return Action::Hold;
            if(node.totalOwner==team && node.previousOwner==team)return Action::Recapture;
            return node.totalOwner==0?Action::Assault:Action::None;
        }
        if(node.state==State::Controlled || node.state==State::Neutral)
            return node.owner==team?Action::Guard:Action::Assault;
        return Action::None;
    }
    inline bool CanOpen(Action action) { return action==Action::Assault || action==Action::Recapture; }
    inline unsigned DestroyedEnemyTowers(std::array<Node,15> const& nodes,bool alliance)
    {
        unsigned count=0;
        for(unsigned n=alliance?11:7;n<(alliance?15:11);++n)count+=nodes[n].state==State::Destroyed;
        return count;
    }
    inline bool GeneralReady(bool captainAlive,unsigned destroyedTowers)
    { return !captainAlive && destroyedTowers>=2; }
    // -1 means the enemy captain; -2 means the enemy general. Nodes are 0..14.
    inline int Select(std::array<Node,15> const& nodes,unsigned team,bool alliance,unsigned slot,bool captainAlive)
    {
        Assignment const assignment=Assign(slot);
        int recapture=-1;float nearest=1e9f;
        for(unsigned n=0;n<nodes.size();++n)
            if(Read(nodes[n],team)==Action::Recapture && nodes[n].distance<nearest &&
                (assignment.job==Job::Defense || nodes[n].distance<100.0f))
            {recapture=int(n);nearest=nodes[n].distance;}
        if(recapture>=0)return recapture;
        auto frontline=[&]() -> int
        {
            for(int n=alliance?6:0;alliance?n>=0:n<=6;alliance?--n:++n)
                if(Read(nodes[n],team)==Action::Guard)return n;
            return alliance?0:6;
        };
        auto towers=[&](unsigned lane) -> int
        {
            unsigned const orderA[]={11,12,13,14},orderH[]={10,9,7,8};
            auto const* order=alliance?orderA:orderH;
            int candidates[4];unsigned count=0;
            for(unsigned i=0;i<4;++i)
            {
                Action const action=Read(nodes[order[i]],team);
                if(action==Action::Assault || action==Action::Hold)candidates[count++]=int(order[i]);
            }
            return count?candidates[lane% (count<2?count:2)]:-1;
        };
        if(assignment.job==Job::Defense)return frontline();
        if(assignment.job==Job::Graveyard)
        {
            if(assignment.lane==1 && Read(nodes[3],team)!=Action::Guard)return 3;
            for(int n=alliance?4:2;alliance?n<=6:n>=0;alliance?++n:--n)
                if(Read(nodes[n],team)!=Action::Guard)return n;
        }
        if(assignment.job==Job::Tower)
        {
            int const node=towers(assignment.lane);if(node>=0)return node;
        }
        if(captainAlive)return -1;
        if(GeneralReady(false,DestroyedEnemyTowers(nodes,alliance)))return -2;
        int const tower=towers(assignment.lane);if(tower>=0)return tower;
        return frontline();
    }
}
#endif
