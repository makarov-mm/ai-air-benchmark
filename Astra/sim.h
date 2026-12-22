#pragma once
#include "math3.h"
#include <vector>
#include <cstdint>

enum Type { Kestrel, Viper, Manta };
enum Component { Body, Left, Right, Tail, Engine, Engine2, Parts };
enum Flaps { Takeoff, Up, Landing };
enum Phase { Ready, Departure, Channel, Intercept, Return, Victory, Defeat };
enum AI { Patrol, Approach, Attack, Break, Evade, Extend, Regroup, Avoid, Disabled };
enum Effect { Smoke, Flame, Flash, Spark, Spray, Foam, Dust, Scorch, Casing, Shard, Trail };
constexpr float step = 1.f/120;
constexpr V wind = {0,-3,0};
struct FixedClock {
    double remainder=0;
    int dropped=0;
    int steps(double delta,bool paused=false){
        if(paused)return 0;
        remainder+=std::max(0.,delta);
        const int due=int(remainder*120.+1e-8);
        remainder=std::max(0.,remainder-double(due)/120.);
        dropped+=std::max(0,due-30);
        return std::min(due,30);
    }
    float alpha() const{return float(remainder*120.);}
};
struct Control {
    float throttle=0, pitch=0, roll=0, yaw=0; // throttle rate input [-1,1], +pitch up, +roll right, +yaw right
    bool brake=false, guns=false, rocket=false, gear=false, flaps=false, cycle=false;
    // rocket, gear, flaps and cycle are single-tick pulses
};
struct Mark { V p, n; Component part; };
struct Plane {
    Type type=Kestrel;
    bool active=false, dead=false, grounded=false, crashed=false, stalled=false, skidding=false;
    V p{}, prev{}, v{}, omega{};
    Q q{}, prevQ{};
    float hp[Parts]{100,55,55,45,50,0};
    unsigned detached=0;
    float throttle=0,pitch=0,roll=0,yaw=0,rpm[2]{800,800},prop[2]{},wheel=0,compression[3]{};
    bool gearDown=true;
    float gear=1, flap=.48f; // 1 fully down or landing flaps
    Flaps flaps=Takeoff;
    int ammo=1600, rockets=8;
    float ias=0,aoa=0,beta=0,load=1,power=0; // m/s, rad, rad, g, kW
    float muzzle=0,hitTime=0;
    AI ai=Patrol;
    bool visible=false;
    V lastSeen{};
    float lost=1000;
    Mark marks[64]{};
    int markCount=0;
    int cooldown=0,rocketCooldown=0;
    float aiTime=0,age=0,burst=0,reaction=0,blind=0,deadTime=0;
    V memory{},goal{};
    bool passed=false,orbit=false;
    Control pilot{};
    float throttleTarget=0;
    V localEngine(int i=0) const;
    float integrity(Component c) const;
};
struct Shot { V p,v; int owner; bool rocket,tracer; float age=0; V motor{}; };
struct Particle {
    Effect kind; V p,v; float size,life,age=0,angle=0;
    float heat=0; // 0 cool, 1 hot
};
struct Debris {
    Plane plane; Component part;
    V pivot; // local offset. plane.p and q are already transformed for rendering the component.
    float age=0;
};
struct Game {
    Plane planes[5];
    Phase phase=Ready;
    float time=0,outside=0,after=0,hit=0,incoming=0,messageTime=0,stopped=0,flight=0;
    V incomingFrom{};
    bool airborne=false,warning=false,precision=false,touched=false;
    int target=-1,kills=0,score=0,landingScore=0,best=0,hits=0,rocketHits=0;
    float damage=0;
    unsigned ticks=0,seed=19440817;
    const char* message="";
    const char* reason="";
    std::vector<Shot> shots;
    std::vector<Particle> particles;
    std::vector<Debris> debris;
    void reset();
    void start();
    void tick(Control c);
    V waypoint() const;
    V lead() const; // world point for selected target
    float random();
    void announce(const char* text,float duration=3);
    void spawn(int i,Type type,V p,float heading,float speed);
    void emit(Effect kind,V p,V v,float size,float life,float heat=0);
    void explode(V p,V v,float scale=1);
    void hurt(int i,Component part,float amount,V p,V n);
    void breakup(int i);
    void detach(int i,Component part);
    void impact(int i,bool sea);
    void finish(const char* cause);
    void nextTarget();
    void updateAI(int i);
    void mission();
    void weapons(int i,Control c);
    void projectiles();
    void effects();
    void fly(int i,Control c);
    bool sight(V a,V b) const;
    void loadScore(const wchar_t* path);
    void saveScore(const wchar_t* path) const;
};
const char* aiName(AI state);
V gunMount(int gun);
V rocketMount(int rail);
int runTests();
