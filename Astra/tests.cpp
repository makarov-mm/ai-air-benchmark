#include "sim.h"
#include "world.h"
#include "clouds.h"
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdio>
#include <string>
namespace {
struct Report {
    int passed=0,failed=0;
    void check(bool ok,const char* name){
        printf("%s  %s\n",ok?"PASS":"FAIL",name);
        if(ok)++passed;else ++failed;
    }
};
float quaternionLength(Q q){return sqrtf(q.w*q.w+q.x*q.x+q.y*q.y+q.z*q.z);}
bool valid(const Plane& a){
    return std::isfinite(len2(a.p)+len2(a.v)+len2(a.omega)+a.aoa+a.beta+a.ias+a.load)
        &&fabsf(quaternionLength(a.q)-1)<.00001f;
}
void coordinates(Report& r){
    Q q=axis(Z,-rad(90))*axis(X,rad(12));
    V p={2,12,-4};
    r.check(len(axis(Z,-rad(90))*Y-X)<1.e-5f&&len(conj(q)*(q*p)-p)<1.e-5f,"Heading, right-handed body and world transforms");
    for(int k=0;k<200000;k++)q=norm(q*axis({1,.4f,.3f},.018f));
    r.check(fabsf(quaternionLength(q)-1)<1.e-5f,"Quaternion normalization after 200000 rotations");
    r.check(terrain(0,-690)==18&&terrain(0,800)==18&&fabsf(terrain(0,1150))<.1f&&terrain(0,1700)<0,"Runway level and north shore");
    r.check(fabsf(terrain(1150,1450)-62)<1&&fabsf(terrain(1390,6370)-420)<1,"Lighthouse and ridge elevations");
    float t=1;
    r.check(obstacle({1000,1450,75},{1300,1450,75},.3f,t)&&t>.33f&&t<.67f,"Swept scenery contact through lighthouse");
    Game g;g.reset();
    r.check(!g.sight({1390,5000,307},{1390,7530,307})&&g.sight({1390,5000,548},{1390,7530,548}),"Terrain masks line of sight below the ridge");
    r.check(!g.sight({-3160,3900,1120},{-2400,3900,1120})&&g.sight({-3160,3900,615},{-2400,3900,615}),"Dense cloud occlusion and clear air under cloud base");
}

void controls(Report& r){
    Game g;g.reset();auto& a=g.planes[0];g.start();
    Control c{};c.brake=true;c.gear=true;
    for(int j=0;j<1200;j++)g.tick(c);
    r.check(a.grounded&&a.gear==1&&a.gearDown&&a.compression[0]>.05f&&a.compression[2]>.01f,"Independent wheel loads and gear interlock");
    r.check(len(a.v)<.05f&&len(a.p-V{0,-690,19.655f})<.1f,"Stable braked idle for ten seconds");
    c={};c.throttle=1;
    for(int j=0;j<120;j++)g.tick(c);
    r.check(fabsf(a.throttle-.35f)<.0001f,"Throttle rate of 35 percentage points per second");
    c.throttle=0;
    for(int j=0;j<360;j++){c.yaw=j>240?.53f:0;g.tick(c);}
    r.check(a.grounded&&fabsf(a.throttle-.35f)<.0001f&&len(a.v)>2&&(a.q*Y).x>.01f,"Taxi, retained power and tailwheel steering");
    c={};c.throttle=-1;c.brake=true;
    for(int j=0;j<360;j++)g.tick(c);
    r.check(len(a.v)<.1f&&a.grounded,"Wheel brakes stop the aircraft");
    g.reset();g.start();
    c={};c.throttle=1;
    float rotation=0,roll=0,off=0,tailLift=0,firstPass=1e5f;
    int pull=0;bool mid=false,finite=true;
    for(int j=0;j<120*66;j++){
        if(a.ias>45&&!pull){pull=j;rotation=a.ias*3.6f;}
        if(pull){
            c.pitch=j-pull<113?1.f:0.f;
            c.gear=j-pull==290;c.flaps=j-pull==410;
        }else if(!tailLift&&a.compression[2]==0)tailLift=a.p.y+690;
        g.tick(c);finite=finite&&valid(a);
        if(!a.grounded&&!roll){roll=a.p.y+690;off=g.time;}
        if(pull&&j-pull==470)mid=a.gear>.45f&&a.gear<.55f;
        const auto& b=g.planes[1];if(b.active)firstPass=std::min(firstPass,len(a.p-b.p));
    }
    printf("      Rotation %.2f km/h IAS, ground roll %.2f m, liftoff %.2f s, closest pass %.2f m\n",rotation,roll,off,firstPass);
    r.check(roll>=350&&roll<=650&&rotation>=155&&rotation<=175&&tailLift>30&&tailLift<roll,"Ordinary keyboard departure, tail rise and rotation");
    r.check(mid&&a.gear==0&&!a.gearDown&&a.flap==0&&a.flaps==Up,"Three-second retraction and takeoff-to-up flap cycle");
    r.check(g.airborne&&a.p.z>200&&a.v.z>0&&finite,"Positive climb and finite flight state");
    r.check(g.phase==Channel&&firstPass<350&&g.planes[1].ammo<700&&g.planes[2].active,"Dynamic crossing attack with live enemy fire");
}

void performance(Report& r){
    Game g;g.reset();Plane& a=g.planes[0];
    Control c{};
    float speeds[3]{},rollRates[3]{};
    for(Type kind:{Kestrel,Viper,Manta}){
        g.spawn(0,kind,{3800,-2800,85},0,kind==Kestrel?146.f:kind==Viper?139.f:97.f);
        a.throttle=1;
        for(int j=0;j<120*52;j++){
            c.pitch=clamp(-a.v.z*.024f-a.omega.x*.13f,-.5f,.5f);
            g.fly(0,c);
        }
        speeds[kind]=len(a.v-wind)*3.6f;
        r.check(valid(a)&&!a.crashed&&fabsf(a.v.z)<.1f,"Level-speed hold at low altitude");
        g.spawn(0,kind,{3000,3500,300},0,94.2f);
        c={};c.roll=1;float angle=0;
        for(int j=0;j<120*5;j++){
            g.fly(0,c);angle+=deg(a.omega.y)*step;
            if(j==120)rollRates[kind]=deg(a.omega.y);
        }
        if(kind==Kestrel)r.check(angle>360&&valid(a),"Continuous full aileron roll");
        c={};
    }
    printf("      Kestrel / Viper / Manta TAS %.2f / %.2f / %.2f km/h, roll %.2f / %.2f / %.2f degrees/s\n",
           speeds[0],speeds[1],speeds[2],rollRates[0],rollRates[1],rollRates[2]);
    r.check(speeds[0]>=510&&speeds[0]<=570&&speeds[1]<speeds[0]&&fabsf(speeds[2]-360)<15,"Maximum level speeds");
    r.check(rollRates[0]>90&&rollRates[0]<130&&rollRates[1]>rollRates[0]&&rollRates[2]<rollRates[0],"Roll authority around 350 km/h");
    g.spawn(0,Kestrel,{0,2400,75},0,74.77f);
    a.throttle=1;a.rpm[0]=2730;
    float climb=0,speed=0;
    for(int k=0;k<120*22;k++){
        c.pitch=clamp(((a.ias-77.77f)*3.f+18.5f-a.v.z)*.032f,-.5f,.5f);
        g.fly(0,c);
        if(k>=120*12){climb+=a.v.z/1200;speed+=a.ias*3.6f/1200;}
    }
    printf("      Sustained climb %.2f m/s at %.2f km/h IAS\n",climb,speed);
    r.check(climb>=14&&climb<=20&&fabsf(speed-280)<3,"Ten-second stabilized climb sample");
    // Uniform inflow sweep. Start at the crest of the lift polar, search for
    // the speed where integrated vertical acceleration changes sign.
    for(Flaps setting:{Up,Landing}){
        float low=25,high=50;
        for(int j=0;j<19;j++){
            float v=(low+high)*.5f;
            g.spawn(0,Kestrel,{0,2400,40},0,v-3);
            a.q=axis(X,.284f);a.throttle=0;a.rpm[0]=780;a.flaps=setting;
            a.flap=setting==Landing?1.f:0.f;
            c={};c.pitch=a.pitch=setting==Landing?.52f:.18f;
            g.fly(0,c);
            if(a.v.z>0)high=v;else low=v;
        }
        printf("      %s one-g lift threshold %.2f km/h IAS\n",setting==Up?"Clean":"Landing",a.ias*3.6);
        float middle=setting==Up?145.f:120.f;
        r.check(fabsf(a.ias*3.6f-middle)<10,"Stall speed envelope from flight integrator");
    }
    g.spawn(0,Kestrel,{0,2100,980},0,48);a.q=axis(X,.46f);
    c={};c.pitch=-1;c.throttle=1;
    g.fly(0,c);
    bool stalled=a.stalled;
    for(int j=0;j<120*6;j++){if(a.aoa<.065f)c.pitch=0;g.fly(0,c);}
    r.check(stalled&&!a.stalled&&valid(a)&&a.ias>50,"High-incidence stall, unload and recovery");
    g.spawn(0,Kestrel,{0,2100,1040},0,100);a.throttle=1;
    c={};c.pitch=1;float angle=0;
    for(int j=0;j<120*19;j++){g.fly(0,c);angle+=deg(a.omega.x)*step;}
    r.check(angle>360&&valid(a)&&!a.crashed,"Vertical loop under continuous elevator command");
    g.spawn(0,Kestrel,{0,2100,890},0,75);
    a.hp[Engine]=0;a.throttle=0;a.v.z=-6;
    auto energy=[&](){return .5f*len2(a.v-wind)+9.80665f*a.p.z;};
    float initial=energy();bool increasing=false;
    for(int k=0;k<1200;k++){
        float before=energy();
        g.fly(0,{});if(energy()>before+.015f)increasing=true;
    }
    r.check(!increasing&&energy()<initial&&a.p.z<890&&!a.dead&&a.power==0&&valid(a),"Unpowered glide dissipates energy");
}

Game schedule(int fps){
    Game g;g.reset();g.start();
    FixedClock clock;
    for(int frame=0;frame<fps*65;frame++){
        int n=clock.steps(1./fps);
        while(n-->0){
            unsigned k=g.ticks;Control c{};
            c.throttle=k<440?1.f:0.f;
            c.pitch=k>=2180&&k<2293?1.f:0.f;
            c.gear=k==2470;c.flaps=k==2590;
            c.guns=k>=6900&&k<7250;
            c.rocket=k==7200;
            g.tick(c);
        }
    }
    return g;
}
void repeatability(Report& r){
    auto g=schedule(30);
    auto& a=g.planes[0];
    for(int fps:{60,144}){
        auto h=schedule(fps);auto& b=h.planes[0];
        Q q=conj(a.q)*b.q;
        float dp=len(a.p-b.p),dv=len(a.v-b.v),angle=2*len({q.x,q.y,q.z});
        printf("      30 vs %d FPS over 65 s, %.6f m, %.6f m/s, %.7f radians\n",fps,dp,dv,angle);
        r.check(dp<.001f&&dv<.001f&&angle<1e-5f&&h.ticks==7800&&g.ticks==h.ticks&&g.phase==Channel&&h.phase==g.phase&&
                h.damage==g.damage&&h.kills==g.kills&&a.ammo==b.ammo&&a.rockets==b.rockets&&h.hits==g.hits&&h.seed==g.seed,
                "Tick-scheduled inputs, kinematics, weapons and mission events");
    }
    FixedClock clock;clock.steps(.004);
    unsigned tick=g.ticks;float life=g.particles.empty()?0:g.particles[0].age;
    for(int k=clock.steps(16,true);k>0;k--)g.tick({});
    r.check(tick==g.ticks&&clock.remainder==.004&&(g.particles.empty()||g.particles[0].age==life),"Pause freezes accumulator, mission and effects");
    r.check(clock.steps(1)==30&&clock.dropped==90&&fabs(clock.alpha()-.48)<.00001,"One-second frame bounded to thirty steps");
}

void weapons(Report& r){
    Game g;g.reset();auto& a=g.planes[0];auto& b=g.planes[1];
    g.spawn(0,Kestrel,{0,1800,390},0,90);
    Control c{};c.guns=true;g.weapons(0,c);
    float error=0;
    for(auto& s:g.shots){
        V ray=conj(a.q)*(s.v-a.v),origin=conj(a.q)*(s.p-a.p);
        V spot=origin+ray*((300-origin.y)/ray.y);
        error=std::max(error,len(spot-Y*300));
    }
    r.check(g.shots.size()==4&&error<1,"Four wing guns converge within dispersion at 300 m");
    for(int k=1;k<120;k++)g.weapons(0,c);
    int tracers=0;for(auto& s:g.shots)if(s.tracer)++tracers;
    r.check(a.ammo==1552&&g.shots.size()==48&&tracers==10,"Twelve shots per gun per second and every fifth round traced");
    for(int k=0;k<4400;k++){g.shots.clear();g.weapons(0,c);}
    r.check(!a.ammo&&g.shots.empty(),"Ammunition exhaustion and no resupply");
    c={};c.rocket=true;
    bool rails=true;
    for(int k=0;k<8;k++){
        g.weapons(0,c);g.weapons(0,c);
        V mount=conj(a.q)*(g.shots.back().p-a.p);
        rails=rails&&len(mount-rocketMount(k))<.0005f&&a.rockets==7-k;
        for(int j=0;j<40;j++)g.weapons(0,{});
    }
    g.weapons(0,c);
    r.check(rails&&g.shots.size()==8&&a.rockets==0,"Rocket edge pulses, 0.35 s cooldown, alternating rails and limit");
    for(int j=0;j<144;j++)g.projectiles();
    r.check(g.shots.size()==8&&fabsf(dot(g.shots[0].v-a.v,a.q*Y)-420)<2,"Unguided motor acceleration in 1.2 s");

    g.reset();g.spawn(1,Viper,{0,2200,442},0,95);b.q=b.prevQ={};
    b.prev=b.p-Y*.8f;
    g.shots.push_back({b.p+V{-2.7f,-4,-.14f},Y*960,0,false,false});
    g.projectiles();
    r.check(b.hp[Left]==47&&b.hp[Body]==100&&g.hits==1&&g.shots.empty()&&b.markCount==1,"High-speed shot against moving wing, isolated damage and anchored mark");
    g.shots.push_back({b.p+V{-2.7f,-4,.56f},Y*960,0,false,false});
    g.projectiles();
    r.check(b.hp[Left]==47&&g.hits==1&&g.shots.size()==1,"Near miss above wing passes through empty space");
    g.hurt(1,Left,47,b.p-X*3,Z);
    g.shots.push_back({b.p+V{-2.7f,-4,-.14f},Y*960,0,false,false});
    g.projectiles();
    r.check(b.dead&&(b.detached&(1u<<Left))&&g.debris.size()==1&&g.debris[0].plane.markCount>0&&g.shots.size()==2,"Detached wing carries marks and loses collision volume");
    g.breakup(1);g.breakup(1);
    r.check(g.debris.size()==4,"Catastrophic breakup does not duplicate prior wing");
    for(int j=0;j<6300;j++)g.effects();
    r.check(g.debris.empty(),"Tumbling sections sink or expire within pool lifetime");
    g.reset();g.spawn(1,Manta,{0,2800,470},0,80);b.q=b.prevQ={};
    g.shots.push_back({b.p+V{-3.65f,6,0},-Y*430,0,true,true,2});
    g.projectiles();
    float body=b.hp[Body],right=b.hp[Right];
    g.projectiles();
    r.check(b.hp[Engine]==0&&body<170&&right<85&&170-body>85-right&&b.hp[Right]==right&&
        b.hp[Body]==body&&g.rocketHits==1&&!b.dead,"Direct rocket, attenuated blast and single application");
    for(int j=0;j<60;j++)g.fly(1,{});
    r.check((b.q*Y).x<-.001f&&b.rpm[0]<b.rpm[1]&&!b.dead&&b.power>0,"Twin can fly with asymmetric thrust and windmilling failed engine");
    g.reset();g.spawn(1,Viper,{-2870,3900,1120},0,89);g.start();g.phase=Channel;
    g.planes[0].p={-3400,3900,1120};g.planes[0].grounded=false;
    for(int k=0;k<150;k++)g.tick({});
    bool lost=!b.visible&&b.blind>.8f;
    b.p.z=600;g.planes[0].p.z=600;
    for(int k=0;k<25;k++)g.tick({});
    r.check(lost&&b.visible&&b.blind==0&&b.lost==0,"AI loses visual contact in cloud and reacquires below it");
}

void missionFixtures(Report& r){
    Game g;g.reset();auto& a=g.planes[0];
    r.check(g.phase==Ready&&a.grounded&&a.flaps==Takeoff&&a.throttle==0,"Ready configuration");
    g.start();a.p={0,999,233};a.grounded=false;g.mission();
    bool before=g.phase==Departure&&g.airborne;
    a.p.y=1000;g.mission();
    r.check(before&&g.phase==Channel&&g.target==1&&g.planes[1].p.x==-320&&g.planes[2].p.y==4950&&!g.planes[3].active,
        "Wave one at north 1000 only after departure");
    g.nextTarget();r.check(g.target==2,"Living target cycle");
    g.hurt(1,Tail,45,g.planes[1].p,Y);g.mission();g.mission();
    r.check(g.score==1000&&g.kills==1&&g.target==2,"Single score for irreversible failure");
    a.p={1900,9600,1150};
    g.breakup(2);g.mission();auto& m=g.planes[3];auto& e=g.planes[4];
    r.check(g.phase==Intercept&&m.type==Manta&&e.type==Viper&&m.active&&e.active&&
        len(m.p-a.p)>=2000&&len(e.p-a.p)>=2000&&len(e.p-V{0,3500,0})<12000,"Second wave, four total opponents and safe shifted spawn");
    g.breakup(4);g.mission();g.breakup(3);g.mission();
    r.check(g.phase==Return&&g.kills==4&&g.score==5000&&g.target==-1&&g.waypoint().y==-3300,"Area clear, either destruction order and approach marker");
    // Isolate touchdown physics by moving the player to a trimmed final.
    for(int i=1;i<=4;i++)g.planes[i].crashed=true;
    a.p={0,-500,23};a.v={0,41,-1.3f};a.q=axis(X,.051f);
    a.flap=1;a.flaps=Landing;
    Control c{};c.brake=true;
    for(int k=0;k<2400;k++)g.tick(c);
    r.check(g.phase==Victory&&g.score==6500&&g.best==6500&&g.precision&&a.grounded&&g.stopped>=2.999f,
        "Precision touchdown, braking, three-second stop and single landing bonus");
    wchar_t temp[MAX_PATH+1]{},file[MAX_PATH+1]{};
    bool persisted=false;
    DWORD length=GetTempPathW(MAX_PATH,temp);
    if(length&&length<MAX_PATH&&GetTempFileNameW(temp,L"BWT",0,file)){
        g.saveScore(file);Game fresh;fresh.loadScore(file);persisted=fresh.best==6500;
        DeleteFileW(file);
    }
    r.check(persisted,"Best score persists through independent game instances");
    g.reset();g.start();g.phase=Return;g.airborne=true;a.p.x=32;
    for(int k=0;k<600;k++)g.tick(c);
    r.check(g.stopped==0&&g.phase==Return&&a.grounded,"Off-runway wheels do not count for landing");
    a.p={11100,3500,440};g.mission();
    bool warned=g.warning&&g.outside==0;
    a.p.x=12010;for(int k=0;k<420;k++)g.mission();
    bool counting=g.outside>3;
    a.p.x=100;g.mission();
    r.check(warned&&counting&&g.outside==0&&!g.warning,"Boundary warning, countdown and re-entry");
    a.p.z=3750;g.mission();bool ceiling=g.warning;
    a.p.z=4040;for(int k=0;k<2401;k++)g.mission();
    r.check(ceiling&&g.phase==Defeat&&g.outside>=19.99f,"Ceiling warning and twenty-second timeout");
    g.start();
    r.check(g.best==6500&&g.phase==Departure&&g.seed==19440817&&!g.ticks&&!g.kills&&!g.score&&
        g.particles.empty()&&g.debris.empty()&&g.shots.empty()&&a.ammo==1600&&a.rockets==8,"Retry clears mission state and retains record");
    a.ammo=a.rockets=0;g.shots.push_back({a.p+Y*90,Y*800,0,false,false});g.mission();
    bool waiting=g.phase!=Defeat;g.shots.clear();g.mission();
    r.check(waiting&&g.phase==Defeat,"Allow last live rounds to resolve before ammunition failure");
    g.start();a.p={0,2500,1.08f};a.v={0,50,-115};a.grounded=false;
    g.tick({});
    r.check(a.dead&&a.crashed&&g.phase==Defeat&&!g.particles.empty(),"High-speed sea impact and failure");
    r.check(!g.debris.empty()&&!g.debris[0].plane.crashed,"Loose sections remain visible at impact");
    g.start();a.p={0,-530,18.69f};a.v={0,39,-2};a.q=axis(X,.07f);
    a.grounded=false;a.gearDown=false;a.gear=0;
    for(int k=0;k<200;k++)g.tick({});
    r.check(a.dead&&a.skidding&&!a.crashed&&a.p.y>-501&&a.p.z>18&&len(a.v)<35&&g.phase==Defeat,
        "Low-energy belly landing retains the skidding airframe");
}

Control decode(unsigned mask){
    Control c{};
    auto axisInput=[&](unsigned plus,unsigned minus){return float(bool(mask&plus))-float(bool(mask&minus));};
    c.throttle=axisInput(1,2);c.pitch=axisInput(4,8);c.roll=axisInput(32,16);c.yaw=axisInput(128,64);
    c.brake=(mask&256)!=0;c.guns=(mask&512)!=0;c.rocket=(mask&1024)!=0;
    c.gear=(mask&2048)!=0;c.flaps=(mask&4096)!=0;c.cycle=(mask&8192)!=0;
    return c;
}
void patrol(Report& r){
    wchar_t exe[4096]{};
    GetModuleFileNameW(nullptr,exe,4096);std::wstring path=exe;
    FILE* file=nullptr;
    for(int k=0;k<6&&!file;k++){
        auto last=path.find_last_of(L"\\/");
        if(last==std::wstring::npos)break;
        path.resize(last);
        _wfopen_s(&file,(path+L"\\checks\\patrol.txt").c_str(),L"r");
    }
    if(!file){r.check(false,"Open checks/patrol.txt input stream");return;}
    Game g;g.reset();g.start();
    unsigned previous=0,next=0,mask=0;
    int read=fscanf_s(file,"%u %u",&next,&mask);
    int kills=0;bool finite=true;
    while(g.ticks<120*620&&g.phase!=Defeat&&g.phase!=Victory){
        if(read==2&&g.ticks==next){previous=mask;read=fscanf_s(file,"%u %u",&next,&mask);}
        g.tick(decode(previous));
        for(auto& a:g.planes)if(a.active)finite=finite&&valid(a);
        if(kills!=g.kills){
            kills=g.kills;
            printf("      %.2f s, %d destroyed, score %d, %d gun hits\n",g.time,kills,g.score,g.hits);
        }
    }
    fclose(file);
    printf("      Final tick %u, %.2f s, score %d, guns %d/%d, rockets %d/%d, damage %.1f %s\n",
        g.ticks,g.time,g.score,g.hits,1600-g.planes[0].ammo,g.rocketHits,8-g.planes[0].rockets,g.damage,g.reason);
    r.check(finite&&g.phase==Victory&&g.kills==4&&g.score>=6000&&g.hits>0,"Full mission from keyboard input stream, live AI, combat and landing");
}
}
int runTests(){
    initObstacles();
    Report report;
    puts("BREAKWATER   |   HARBOR PATROL    Deterministic simulation checks");
    puts("Geometry and controls");coordinates(report);controls(report);
    puts("Flight measurement fixtures");performance(report);
    puts("Clock and replay checks");repeatability(report);
    puts("Isolated weapon, damage and mission fixtures");weapons(report);missionFixtures(report);
    puts("Real simulation from input-only test pilot recording");patrol(report);
    printf("Checks passed %d, failed %d\n",report.passed,report.failed);
    return report.failed?1:0;
}
