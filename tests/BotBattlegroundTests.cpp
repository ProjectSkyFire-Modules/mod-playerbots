/* This file is part of Project SkyFire. See LICENSE.md. */
#include "BotBattlegroundPackets.h"
#include "BattlegroundBotPolicy.h"
#include "BotBattlegroundTactics.h"
#include "BotAlteracValleyTactics.h"
#include "BattlegroundTimerPolicy.h"
#include "BattlegroundMessageFormat.h"
#include <cassert>
#include <cstdlib>
#include <iostream>
ByteBufferPositionException::ByteBufferPositionException(bool,size_t,size_t,size_t) {}
ByteBufferSourceException::ByteBufferSourceException(size_t,size_t,size_t) {}
namespace Skyfire { void Assert(char const*,int,char const*,char const*) { std::abort(); } }
int main()
{
    {
        namespace AV=BotAlteracValleyTactics;
        unsigned jobs[4]={};
        for(unsigned slot=0;slot<40;++slot)++jobs[unsigned(AV::Assign(slot).job)];
        assert(jobs[0]==5 && jobs[1]==10 && jobs[2]==10 && jobs[3]==15);
        // Replay both sides through assault, defense, tower burn and boss phases.
        for(bool alliance:{false,true})
        {
            unsigned const team=alliance?469:67,enemy=alliance?67:469;
            std::array<AV::Node,15> nodes;
            for(unsigned n=0;n<15;++n)
            {
                unsigned const owner=n==3?0:(n<3 || (n>=7 && n<11)?469:67);
                nodes[n].state=AV::State::Controlled;nodes[n].owner=owner;
                nodes[n].totalOwner=owner;nodes[n].previousOwner=owner;nodes[n].distance=500;
            }
            unsigned const firstTower=alliance?11:10,secondTower=alliance?12:9;
            unsigned const firstGY=alliance?4:2,ownGY=alliance?2:4;
            assert(AV::Select(nodes,team,alliance,5,true)==int(firstGY));
            assert(AV::Select(nodes,team,alliance,10,true)==3);
            assert(AV::Select(nodes,team,alliance,15,true)==int(firstTower));
            assert(AV::Select(nodes,team,alliance,20,true)==int(secondTower));
            assert(AV::Select(nodes,team,alliance,25,true)==-1);
            assert(AV::Select(nodes,team,alliance,25,false)>=7); // Do not rush a fortified general.
            auto& tower=nodes[firstTower];
            assert(AV::Read(tower,team)==AV::Action::Assault);
            tower.state=AV::State::Assaulted;tower.owner=team;
            assert(AV::Read(tower,team)==AV::Action::Hold && !AV::CanOpen(AV::Read(tower,team)));
            assert(AV::Select(nodes,team,alliance,15,false)==int(firstTower)); // Guard the burn timer.
            assert(AV::Read(tower,enemy)==AV::Action::Recapture);
            tower.state=AV::State::Controlled;tower.owner=enemy;
            assert(AV::CanOpen(AV::Read(tower,team))); // Opponent defended it; assault again normally.
            tower.state=AV::State::Destroyed;
            assert(AV::Read(tower,team)==AV::Action::None && AV::Read(tower,enemy)==AV::Action::None);
            assert(AV::Select(nodes,team,alliance,15,false)!=int(firstTower));
            nodes[secondTower].state=AV::State::Destroyed;
            assert(AV::DestroyedEnemyTowers(nodes,alliance)==2);
            assert(AV::Select(nodes,team,alliance,25,true)==-1); // Captain still has to die.
            assert(AV::Select(nodes,team,alliance,25,false)==-2);
            auto& backcap=nodes[ownGY];backcap.state=AV::State::Assaulted;backcap.owner=enemy;
            assert(AV::Select(nodes,team,alliance,0,false)==int(ownGY));
            assert(AV::Select(nodes,team,alliance,25,false)==-2); // Distant strikers keep their task.
            backcap.distance=50;
            assert(AV::Select(nodes,team,alliance,25,false)==int(ownGY)); // Nearby bot helps recapture.
            backcap.owner=team;backcap.state=AV::State::Controlled;
            nodes[3].state=AV::State::Assaulted;nodes[3].owner=enemy;
            assert(AV::Read(nodes[3],team)==AV::Action::Assault); // Neutral Snowfall can change hands.
            assert(AV::CanOpen(AV::Read(nodes[3],team)));
            nodes[3].owner=team;assert(AV::Read(nodes[3],team)==AV::Action::Hold);
            assert(!AV::GeneralReady(false,1) && !AV::GeneralReady(true,4) && AV::GeneralReady(false,2));
            for(unsigned n=7;n<15;++n)nodes[n].state=AV::State::Destroyed;
            for(unsigned n=0;n<7;++n){nodes[n].state=AV::State::Controlled;nodes[n].owner=team;}
            assert(AV::Select(nodes,team,alliance,15,false)==-2);
            assert(AV::Select(nodes,team,alliance,5,false)==-2); // Finished node squads reinforce the boss.
            assert(AV::Select(nodes,team,alliance,0,false)>=0); // Keep a defensive squad.
        }
        for(bool alliance:{false,true})
            for(unsigned slot=0;slot<40;++slot)
            {
                float sx=alliance?873.002f:-1437.67f,sy=alliance?-491.284f:-610.089f;
                float gx=alliance?780.487f:-1375.193f,gy=alliance?-493.024f:-538.981f;
                auto point=BotBattlegroundTactics::GateRallyPoint(sx,sy,gx,gy,slot);
                assert((point.x-gx)*(gx-sx)+(point.y-gy)*(gy-sy)<0);
            }
    }
    {
        using namespace BotBattlegroundTactics;
        unsigned hold=0,assault=0,flag=0;
        for(unsigned slot=0;slot<15;++slot)
        {
            auto job=AssignStormJob(slot);hold+=job==StormJob::HoldTower;
            assault+=job==StormJob::AssaultTower;flag+=job==StormJob::Flag;
            auto point=BubbleRallyPoint(0,0,slot);
            assert(std::hypot(point.x,point.y)<4.0f);
            for(unsigned other=0;other<slot;++other)
            {
                auto previous=BubbleRallyPoint(0,0,other);
                assert(std::hypot(point.x-previous.x,point.y-previous.y)>1.5f);
            }
        }
        assert(hold==6 && assault==6 && flag==3);
        // Secure home towers first; guards then hold them while assault squads move on.
        assert(StormTowerPriority(0,469,true,false,0,50,0,0)>StormTowerPriority(67,469,false,false,0,50,0,0));
        assert(StormTowerPriority(469,469,true,true,2,10,2,0)>StormTowerPriority(67,469,false,true,2,50,0,0));
        assert(StormTowerPriority(67,469,true,false,2,50,0,0)>StormTowerPriority(469,469,false,false,2,50,0,0));
        assert(StormTowerPriority(67,67,true,true,2,20,2,2)>StormTowerPriority(67,67,true,true,2,20,2,0));
    }
    using BattlegroundMessageFormat::ActorNames;
    assert(ActorNames("$n claims the mine!","Walton","")=="Walton claims the mine!");
    assert(ActorNames("$N lost the flag to $n.","Luwatume","Walton")=="Walton lost the flag to Luwatume.");
    assert(ActorNames("The Alliance has taken the farm.","","")=="The Alliance has taken the farm.");
    assert(ActorNames("$n and $n defend $N.","Defender","Carrier")=="Defender and Defender defend Carrier.");
    using BattlegroundTimerPolicy::ClientCloseTime;
    assert(ClientCloseTime(false,false,false,300000,0)==0); // Preparation is not a shortage countdown.
    assert(ClientCloseTime(false,true,false,300000,300000)==0); // A full live match must not warn.
    assert(ClientCloseTime(false,true,true,0,240000)==240000); // Genuine shortage retains its timer.
    assert(ClientCloseTime(true,false,false,120000,0)==120000); // Post-match auto-leave still works.
    assert(ClientCloseTime(false,false,true,0,240000)==0); // Stale shortage state cannot warn before start.
    using namespace BattlegroundBotPolicy;
    {
        using namespace BotBattlegroundTactics;
        float const starts[2][2]={{1313.9f,1310.74f},{684.014f,681.22f}};
        float const gates[2][2]={{1284.597f,1281.167f},{708.0903f,708.4479f}};
        for(unsigned side=0;side<2;++side)
            for(unsigned slot=0;slot<15;++slot)
            {
                RallyPoint point=GateRallyPoint(starts[side][0],starts[side][1],gates[side][0],gates[side][1],slot);
                float const dx=gates[side][0]-starts[side][0],dy=gates[side][1]-starts[side][1];
                // Both factions remain on the spawn side of their own closed gate.
                assert((point.x-gates[side][0])*dx+(point.y-gates[side][1])*dy<0);
                assert(std::hypot(point.x-gates[side][0],point.y-gates[side][1])<16.0f);
                for(unsigned other=0;other<slot;++other)
                {
                    RallyPoint previous=GateRallyPoint(starts[side][0],starts[side][1],gates[side][0],gates[side][1],other);
                    assert(std::hypot(point.x-previous.x,point.y-previous.y)>2.4f);
                }
            }
        RallyPoint fallback=GateRallyPoint(10,20,10,20,0);
        assert(fallback.x==10 && fallback.y==20);
    }
    assert(SelectionMinimum(5,10,true,true)==10);
    assert(SelectionMinimum(5,10,true,false)==5);
    assert(SelectionMinimum(5,10,false,true)==5);
    // The native selector stops after reaching its supplied minimum. With
    // bot assistance it must select ten players, not stop at the first five.
    unsigned selected=0;
    for(unsigned queued=0;queued<10 && selected<SelectionMinimum(5,10,true,true);++queued)++selected;
    assert(selected==10);
    assert(!CanStart(true,false,10,10,10,true)); // Full bot-only match is forbidden.
    assert(CanStart(true,true,10,10,10,true)); // One human, either faction.
    assert(!CanStart(true,true,5,5,10,true)); // Native minimum is not our fill target.
    assert(CanStart(false,true,5,5,10,true)); // Human-only matchmaking unchanged.
    assert(CanStart(true,true,5,5,10,false));
    assert(Missing(10,1,true)==9 && Missing(10,0,true)==10);
    assert(Missing(10,99,true)==0 && Missing(10,0,false)==0);
    assert(!CanEnter(true,true,false)); // A waiting invite is not a real entrant.
    assert(!CanEnter(false,true,true) && !CanEnter(true,false,true));
    assert(CanEnter(true,true,true));
    // Native acceptance removes the human's queue entry before worldport ACK
    // adds them to BG::GetPlayers. Keep bot invitations across that gap, but
    // do not let bots enter until the human is actually inside the instance.
    assert(!ShouldWithdraw(true,true,false,false,false)); // Waiting in queue.
    assert(!ShouldWithdraw(true,false,false,true,false)); // Invitation pending.
    assert(!ShouldWithdraw(true,false,false,false,true)); // Human loading.
    assert(!CanEnter(true,true,false));
    assert(!ShouldWithdraw(true,false,true,false,false)); // Worldport complete.
    assert(CanEnter(true,true,true));
    assert(ShouldWithdraw(true,false,false,false,false)); // Human left.
    assert(ShouldWithdraw(false,true,true,true,true)); // Feature disabled.
    {
        using namespace BotBattlegroundTactics;
        unsigned attackers=0,defenders=0,support=0;
        for(unsigned slot=0;slot<10;++slot)
        {
            Role role=AssignRole(slot,false);
            attackers+=role==Role::Attack;defenders+=role==Role::Defend;support+=role==Role::Support;
        }
        assert(attackers==6 && defenders==2 && support==2);
        assert(AssignRole(4,true)==Role::Support);
        FlagState state;
        assert(Choose(state)==Objective::TakeFlag);
        state.role=Role::Defend;assert(Choose(state)==Objective::Guard);
        state.ownStolen=true;assert(Choose(state)==Objective::HuntCarrier);
        state.friendlyCarrier=true;state.role=Role::Support;
        assert(Choose(state)==Objective::EscortCarrier); // Support our carrier in a stalemate.
        state.carrying=true;assert(Choose(state)==Objective::ReturnHome);
        state.carrying=false;state.ownDropped=true;state.nearOwnDrop=true;
        assert(Choose(state)==Objective::ReturnFlag); // A nearby return takes priority over escort.
        state={};state.enemyDropped=true;assert(Choose(state)==Objective::RecoverFlag);
        state.role=Role::Defend;state.ownDropped=true;assert(Choose(state)==Objective::ReturnFlag);
        for(unsigned side=0;side<2;++side)
        {
            assert(CanAssaultNode(0,side));
            assert(CanAssaultNode(2-side,side) && CanAssaultNode(4-side,side));
            assert(!CanAssaultNode(1+side,side) && !CanAssaultNode(3+side,side));
            assert(NodePriority(2-side,side,false,10,0,0)>NodePriority(3+side,side,false,10,0,0));
            assert(NodePriority(0,side,true,50,0,0)>NodePriority(0,side,false,50,0,0));
            assert(NodePriority(3+side,side,true,10,0,2)>NodePriority(3+side,side,true,10,0,0));
            assert(NodePriority(0,side,true,50,0,0)>NodePriority(0,side,true,50,3,0));
        }
        unsigned skillTypes[]={0,2,0},skillKeys[]={0,17,0};
        assert(BannerOpeningSpell(skillTypes,skillKeys,3)==21651);
        unsigned spellTypes[]={3,0,0},lighthouseKeys[]={98322,0,0},mineKeys[]={21651,0,0};
        assert(BannerOpeningSpell(spellTypes,lighthouseKeys,3)==98322); // Lock 1956 requires its own spell.
        assert(BannerOpeningSpell(spellTypes,mineKeys,3)==21651);
    }
    for(uint32 trigger:{3646u,3647u,5904u,5905u})
    {
        ByteBuffer p;BotBattlegroundPackets::AreaTrigger(p,trigger);
        assert(p.read<uint32>()==trigger);assert(!p.ReadBit());assert(p.ReadBit());
    }
    for(uint32 type:{2u,3u,7u,30u,32u,108u,120u,699u,708u,754u})
    {
        ByteBuffer p;BotBattlegroundPackets::Join(p,type);
        // Decode with the native 5.4.8 CMSG_BATTLEMASTER_JOIN layout.
        assert(p.read<uint32>()==0 && p.read<uint32>()==0);
        ObjectGuid guid;p.ReadGuidMask(guid,1,7,0,3);
        assert(!p.ReadBit());p.ReadGuidMask(guid,4);assert(p.ReadBit());
        p.ReadGuidMask(guid,6,2,5);p.ReadGuidBytes(guid,7,2,4,5,0,6,3,1);
        assert(uint32(uint64(guid))==type && p.rpos()==p.size());
    }
    for(uint32 slot=0;slot<3;++slot)for(bool accept:{false,true})
    {
        ByteBuffer p;BotBattlegroundPackets::Port(p,slot,accept);
        assert(p.ReadBit()==accept);assert(p.read<uint32>()==slot);
        assert(p.read<uint32>()==0 && p.read<uint32>()==0);
        ObjectGuid guid;p.ReadGuidMask(guid,6,4,2,5,0,1,7,3);
        p.ReadGuidBytes(guid,2,5,3,0,7,4,6,1);
        assert(uint64(guid)==0 && p.rpos()==p.size());
    }
    std::cout<<"Human gate, full teams, invitation safety and native BG packets passed.\n";
}
