#include "../src/BotSocialChatCatalogue.h"
#include <cstdlib>
#include <iostream>
#include <set>

namespace
{
    void Check(bool ok,char const* message) { if (!ok) { std::cerr<<message<<'\n';std::exit(1); } }
    BotSocial::Dialogue Exchange(std::string const& opening)
    { BotSocial::Dialogue d;d.lines={{opening,"A coherent reply.","The same exchange closes here."}};return d; }
}
int main()
{
    using namespace BotSocial;
    ChatCatalogue catalogue;Dialogue result;
    Check(catalogue.Make(Topic::Quest,Personality::Friendly,"Walton",1,result),"Missing DB did not use compiled dialogue");
    Check(result.lines==MakeDialogue(Topic::Quest,Personality::Friendly,"Walton",1).lines,"Fallback dialogue changed");
    std::string line;
    Check(catalogue.Battle("Guard",false,0,"Existing guard call",line)&&line=="Existing guard call","Missing DB lost tactical fallback");
    Check(!catalogue.Make(Topic(99),Personality::Friendly,"Name",0,result),"Invalid topic entered fallback");
    Check(!catalogue.AddDialogue(9,1,Exchange("Hello")),"Unknown topic accepted");
    Check(!catalogue.AddDialogue(0,0,Exchange("Hello"))&&!catalogue.AddDialogue(0,10001,Exchange("Hello")),"Invalid weight accepted");
    Check(!catalogue.AddDialogue(0,1,Exchange("Bad {token}")),"Unknown placeholder accepted");
    Check(!catalogue.AddDialogue(0,1,Exchange("Hi {name} {name}")),"Repeated placeholder accepted");
    Check(!catalogue.AddDialogue(0,1,Exchange("Wrong {role}")),"LFG token accepted in ambient chat");
    Check(!catalogue.AddDialogue(0,1,Exchange("A line\nwith a newline")),"Multiline chat accepted");
    Check(!catalogue.AddDialogue(0,1,Exchange(std::string("bad\0text",8))),"Embedded NUL accepted");
    Check(!catalogue.AddDialogue(0,1,Exchange(std::string(201,'x'))),"Oversized template accepted");
    Check(catalogue.AddDialogue(0,1,Exchange("First, {name}.")),"Valid exchange rejected");
    Check(catalogue.AddDialogue(0,3,Exchange("Second, {name}.")),"Weighted exchange rejected");
    catalogue.loaded=true;
    unsigned first=0,second=0;
    for(unsigned i=0;i<4;++i)
    {
        Check(catalogue.Make(Topic::Greeting,Personality::Practical,"Dorky",i,result),"Weighted selection failed");
        Check(result.lines[0].find("Right, ")==0&&result.lines[0].find("Dorky")!=std::string::npos,"Style/name rendering failed");
        if(result.lines[0].find("First")!=std::string::npos)++first;else ++second;
        Check(result.lines[1]=="A coherent reply."&&result.lines[2]=="The same exchange closes here.","Exchange mixed unrelated replies");
    }
    Check(first==1&&second==3,"Weights did not control selection frequency");
    Check(!catalogue.Make(Topic::Rest,Personality::Friendly,"Dorky",0,result),"Empty DB topic reenabled compiled phrases");
    Check(!catalogue.Make(Topic::Greeting,Personality(99),"Dorky",0,result),"Invalid style accepted");
    Check(!catalogue.Make(Topic::Greeting,Personality::Friendly,std::string(300,'x'),0,result),"Rendered oversized name passed");
    Check(catalogue.AddCallout("CaptureTower",0,1,"Taking this tower."),"Tower approach rejected");
    Check(catalogue.AddCallout("CaptureTower",1,1,"Carrying to this tower."),"Carrier call rejected");
    Check(catalogue.AddCallout("Guard",2,1,"Guarding our flag."),"Generic carry scope rejected");
    Check(!catalogue.AddCallout("Unknown",2,1,"Bad")&&!catalogue.AddCallout("Guard",3,1,"Bad"),"Invalid objective/carry scope accepted");
    Check(!catalogue.AddCallout("Guard",2,1,"Bad {role}"),"Unrendered callout token accepted");
    Check(catalogue.Battle("CaptureTower",false,0,"fallback",line)&&line=="Taking this tower.","Non-carrier got carrier instructions");
    Check(catalogue.Battle("CaptureTower",true,0,"fallback",line)&&line=="Carrying to this tower.","Carrier got approach instructions");
    Check(!catalogue.Battle("TakeFlag",false,0,"fallback",line),"Disabled DB objective reenabled fallback");
    Dialogue recruitment;recruitment.lines={{"Level {level} {role}: {activity}","{name} is a level {partner_level} {partner_role}.","Ask for an invite."}};
    Check(catalogue.AddDialogue(8,1,recruitment),"Recruitment template rejected");
    std::map<std::string,std::string> values={{"{name}","Alen"},{"{level}","12"},{"{role}","tank"},{"{activity}","Nearby quests."},{"{partner_level}","13"},{"{partner_role}","healer"}};
    Check(catalogue.Recruitment(values,0,recruitment,result),"LFG rendering failed");
    Check(result.lines[0]=="Level 12 tank: Nearby quests."&&result.lines[1]=="Alen is a level 13 healer.","LFG lost actual level/role/activity");
    values.erase("{role}");Check(!catalogue.Recruitment(values,0,recruitment,result),"Missing LFG token leaked into chat");
    ChatCatalogue replacement;replacement.loaded=true;catalogue=std::move(replacement);
    Check(!catalogue.Make(Topic::Greeting,Personality::Friendly,"Alen",0,result),"Reload retained disabled exchanges");
    Check(catalogue.ExchangeCount()==0&&catalogue.CalloutCount()==0,"Reload retained stale row counts");
    std::cout<<"Chat catalogue fallback, complete exchanges, weighting, names, validation, disabled topics, LFG roles and carrier-specific calls passed.\n";
}
