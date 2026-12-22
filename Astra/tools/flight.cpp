// Controller-only regression pilot. This is a separate console test harness.
// Its output is a sequence of discrete keyboard events for the ordinary game.
#include "../sim.h"
#include "../world.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
namespace {
float direction(V f,V d){return atan2f(f.y*d.x-f.x*d.y,f.x*d.x+f.y*d.y);}
V flat(V v){return {v.x,v.y,0};}
int binary(float v,float gap=.01f){return v>gap?1:v<-gap?-1:0;}
int axisCommand(float desired,float current,float quantum,float release){
    float plus=std::min(1.f,current+quantum);
    float minus=std::max(-1.f,current-quantum);
    float center=current-clamp(current,-release,release);
    float e=fabsf(center-desired);
    int command=0;
    if(fabsf(plus-desired)<e){command=1;e=fabsf(plus-desired);}
    if(fabsf(minus-desired)<e) command=-1;
    return command;
}
unsigned encode(Control c){
    unsigned mask=c.throttle>0?1:c.throttle<0?2:0;
    mask|=c.pitch>0?4:c.pitch<0?8:0;
    mask|=c.roll<0?16:c.roll>0?32:0;
    mask|=c.yaw<0?64:c.yaw>0?128:0;
    if(c.brake)mask|=256;
    if(c.guns)mask|=512;
    if(c.rocket)mask|=1024;
    if(c.gear)mask|=2048;
    if(c.flaps)mask|=4096;
    if(c.cycle)mask|=8192;
    return mask;
}
Control decode(unsigned mask){
    Control c;
    auto key=[&](unsigned bit){return mask&bit?1.f:0.f;};
    c.throttle=key(1)-key(2);
    c.pitch=key(4)-key(8);
    c.roll=key(32)-key(16);
    c.yaw=key(128)-key(64);
    c.brake=(mask&256)!=0;
    c.guns=(mask&512)!=0;
    c.rocket=(mask&1024)!=0;
    c.gear=(mask&2048)!=0;
    c.flaps=(mask&4096)!=0;
    c.cycle=(mask&8192)!=0;
    return c;
}
struct Pilot {
    unsigned rotation=0;
    int rtb=0;
    float error=0,distance=0;
    V missed{};
    float evade=0;
    Control decide(const Game& g){
        const auto& a=g.planes[0];auto ticks=g.ticks;
        Control c;
        c.throttle=1;
        if(!rotation && a.ias>=45)rotation=ticks;
        if(!rotation || ticks<rotation+423){
            if(rotation && ticks<rotation+113)c.pitch=1;
            c.gear=rotation && ticks==rotation+290;
            c.flaps=rotation && ticks==rotation+410;
            return c;
        }
        V front=a.q*Y,right=a.q*X,up=a.q*Z;
        float bank=atan2f(-right.z,up.z);
        V air=a.v-wind;
        float speed=len(air);
        float startSpeed=std::max(40.f,speed);
        V path=unit(air);
        V goal={0,3400,665};
        float requiredSpeed=119,bankLimit=1.27f,slopeLimit=.26f;
        float vertical=0;
        bool landing=false,sighting=false;
        V aim{},aimRate{};
        if(g.phase==Return || rtb){
            // Enter a left pattern, fly downwind, turn base then acquire final.
            if(!rtb)rtb=1;
            if(rtb==1){
                goal={-1270,-3580,270};
                if(a.p.y<-3330)rtb=2;
            }
            if(rtb==2){
                goal={0,-3840,230};
                if(a.p.x>-410)rtb=3;
            }
            if(rtb==3){
                landing=true;
                goal={0,a.p.y+std::max(120.f,speed*5),0};
                float altitude=20+std::max(0.f,-a.p.y-425)*.056f;
                vertical=clamp((altitude-a.p.z)*.37f-.056f*a.v.y,-6,3)/startSpeed;
                if(a.p.z<26)vertical=clamp((20-a.p.z)*.41f,-1.7f,-.5f)/startSpeed;
                bankLimit=a.p.z<39?.14f:.55f;
            }
            requiredSpeed=rtb==1?77.f:rtb==2?68.f:clamp(43+(-a.p.y-575)*.006f,43,65);
            if(!a.gearDown && a.p.y< -2700)c.gear=true;
            if(a.flaps==Up && rtb>=2)c.flaps=true;
            if(a.grounded||g.touched){c.throttle=-1;c.brake=true;return c;}
        }else if(g.target>=1){
            auto& b=g.planes[g.target];
            V target=b.p-a.p;
            distance=len(target);
            requiredSpeed=102;
            if(distance<122 && dot(target,b.v-a.v)<-distance*30 && g.time>evade){
                evade=g.time+2.7f;
                missed=a.p+front*565+up*175+Z*85;
            }
            goal=b.p+b.v*std::min(3.2f,distance/248);
            if(g.time<evade)goal=missed;
            else if(distance<1330 && b.visible){
                aim=g.lead()-a.p;
                aimRate=(b.v-a.v-unit(aim)*dot(unit(aim),b.v-a.v))/len(aim);
                error=len(unit(aim)-front)*len(aim);
                if(error<5 && distance<810)c.guns=true;
                if(dot(unit(aim),front)>.921f){
                    goal=a.p+aim;
                    sighting=true;
                }
            }
        }
        float clearance=1e5f;
        for(float t:{0.f,1.f,2.4f,3.8f,5.1f}){
            V point=a.p+a.v*t;
            clearance=std::min(clearance,point.z-std::max(0.f,terrain(point.x,point.y)));
        }
        V delta=goal-a.p;
        float hdg=direction(path,delta);
        float wantBank=clamp(hdg*2.7f,-bankLimit,bankLimit);
        if(!landing)vertical=clamp(unit(delta).z,-.24f,slopeLimit);
        if(!rtb && g.phase!=Departure && clearance<120){
            vertical=.32f;wantBank=0;sighting=false;
        }
        if(a.ias<62){
            if(!landing)vertical=std::min(vertical,-.03f);
            wantBank*=.65f;
        }
        float turn=std::max(.23f,cosf(bank));
        float inv=2475/sqSpeed(a.ias);
        float trim=1.37f-.37f*cosf(bank);
        float lift=std::min(1.36f/inv,6.3f);
        // Feed forward the lift required in a bank and close the vertical
        // speed error. In the firing cone switch to line-of-sight rate tracking.
        float pull=((1+clamp((vertical-path.z)*startSpeed*.118f,-1.94f,3.8f))/turn-trim)/lift;
        float yaw=clamp(hdg*.56f,-.3f,.3f);
        if(sighting){
            V local=conj(a.q)*unit(aim),rate=conj(a.q)*aimRate;
            float alphaHold=(inv*trim-.19f)/5;
            float alpha= a.aoa + local.z + rate.z*.18f-.065f*a.omega.x;
            float beta = a.beta - local.x - rate.x*.32f-.10f*a.omega.z;
            pull=(alpha-alphaHold)*5/(inv*lift);
            yaw=-beta*4.2f;
        }
        // Choose among the three actual key states for each axis. There are no
        // analog controls, position assignments or damage calls in this tool.
        float roll=(wantBank-bank)*2.f-.20f*a.omega.y+.20f*sinf(bank);
        c.roll=float(axisCommand(roll,a.roll,4.7f*step,6.6f*step));
        c.pitch=float(axisCommand(pull,a.pitch,2.75f*step,4.7f*step));
        c.yaw=float(axisCommand(yaw,a.yaw,4*step,4*step));
        float power=clamp((a.flap>.8f?.46f:.41f)+(requiredSpeed-a.ias)*.066f+vertical*1.35f+.34f*(1-turn),0,1);
        if(landing&&a.p.z<27)power=0;
        c.throttle=float(binary(power-a.throttle,.002f));
        return c;
    }
    static float sqSpeed(float x){return x*x;}
};
}
int main(int argc,char** argv){
    bool verify=argc==3 && !strcmp(argv[1],"--verify");
    bool write=argc==3 && !strcmp(argv[1],"--generate");
    if(argc>1 && !verify && !write){
        puts("Usage: flight [--generate file | --verify file]");
        return 2;
    }
    initObstacles();
    Game game;game.reset();game.start();
    Pilot pilot;
    FILE* recording=nullptr;
    if((write||verify) && fopen_s(&recording,argv[2],verify?"r":"w")){
        puts("Cannot open input log.");
        return 2;
    }
    unsigned nextTick=0,held=0;
    unsigned previous=~0u;
    int kills=0;
    bool touched=false;
    Phase previousPhase=Ready;
    if(verify && fscanf_s(recording,"%u",&nextTick)!=1)return 2;
    puts(verify?"Playing recorded key transitions.":"Running the keyboard regression controller.");
    while(game.ticks<120*620 && game.phase!=Victory &&game.phase!=Defeat){
        auto& a=game.planes[0];
        if(verify){
            if(game.ticks==nextTick){
                if(fscanf_s(recording,"%u",&held)!=1 || held>65535)return 2;
                if(fscanf_s(recording,"%u",&nextTick)!=1)nextTick=~0u;
                if(nextTick<=game.ticks)return 2;
            }
        }else{
            held=encode(pilot.decide(game));
            if(held!=previous && recording)fprintf(recording,"%u %u\n",game.ticks,held);
            previous=held;
        }
        if(game.ticks%3600==0 || kills!=game.kills || game.touched!=touched || previousPhase!=game.phase){
            constexpr const char* phase[]={"Ready","Departure","Channel","Intercept","Return","Victory","Defeat"};
            printf("%7.2f s  %-10s  %d destroyed  %4d rounds left  position (%5.0f,%5.0f,%4.0f) m  IAS %3.0f km/h%s\n",
                   game.time,phase[game.phase],game.kills,a.ammo,a.p.x,a.p.y,a.p.z,a.ias*3.6f,
                   game.touched!=touched?"  Touchdown":"");
            touched=game.touched;
            kills=game.kills;
            previousPhase=game.phase;
        }
        game.tick(decode(held));
    }
    if(recording)fclose(recording);
    printf("%s at tick %u (%.2f s). Score %d. Precision %s. %d gun hits. %d rocket hits. %s\n",
           game.phase==Victory?"Victory":"Flight incomplete",game.ticks,game.time,game.score,
           game.precision?"yes":"no",game.hits,game.rocketHits,game.reason);
    return game.phase==Victory && game.kills==4 && game.score==6500 ? 0 : 1;
}
