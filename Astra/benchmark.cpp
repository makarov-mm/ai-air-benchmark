// Reproducible graphics workload. Only --benchmark and --captures enter
// this file. Flight and mission tests use Game::tick, never this track.
#include "sim.h"
#include <iterator>

namespace {
struct Key {
    float time;
    V p,velocity;
    float bank;
};
struct Route {
    V p,v;
    float bank;
};
float blend(float t,float a,float b) {
    float s=sat((t-a)/(b-a));
    return s*s*(3-2*s);
}
template<size_t N> Route route(float t,const Key (&keys)[N]) {
    size_t i=1;
    while(i+1<N && t>keys[i].time) ++i;
    const auto& a=keys[i-1];
    const auto& b=keys[i];
    float d=b.time-a.time;
    float s=sat((t-a.time)/d);
    V c=(b.p-a.p)*3-(a.velocity*2+b.velocity)*d;
    V e=(a.p-b.p)*2+(a.velocity+b.velocity)*d;
    V p=a.p+(a.velocity*d+(c+e*s)*s)*s;
    V v=a.velocity+(c*2+e*(3*s))*(s/d);
    return {p,v,rad(mix(a.bank,b.bank,s*s*(3-2*s)))};
}
Q orientation(V v,float bank,float trim=0) {
    return axis(Z,-atan2f(v.x,v.y))*axis(X,atan2f(v.z,hypotf(v.x,v.y))+trim)*axis(Y,bank);
}
constexpr Key flight[]={
    {0,{0,-690,19.65f},{0,0,0},0},
    {8.45f,{0,-369,19.86f},{0,76,0},0},
    {10,{0,-237,32},{0,95,11},0},
    {13,{24,130,54},{28,146,5},32},
    {16,{188,580,68},{60,156,9},-10},
    {20,{207,1240,121},{-72,164,22},-49},
    {23,{-118,1655,214},{-128,122,44},-28},
    {26,{-502,2021,346},{-128,122,44},-8},
    {30,{-999,2510,546},{-121,124,58},-33},
    {33,{-1380,2910,631},{-105,143,41},19},
    {35,{-1507,3220,728},{-9,157,39},58},
    {37,{-1400,3490,755},{107,109,-41},52},
    {38,{-1287,3590,705},{123,95,-56},34},
    {41,{-871,3807,547},{147,21,-49},25},
    {43,{-574,3789,451},{136,-43,-46},37},
    {45,{-340,3622,350},{83,-111,-53},49},
    {47,{-270,3343,257},{-10,-133,-42},46},
    {49,{-331,3094,196},{-51,-102,-23},31},
    {51,{-467,2912,156},{-72,-76,-21},12},
    {54,{-683,2726,96},{-72,-54,-16},-13},
    {55,{-753,2678,81},{-70,-43,-13},-16},
    {57,{-897,2611,69},{-74,-23,1},14},
    {59,{-1047,2592,83},{-76,8,11},44},
    {61,{-1197,2652,113},{-68,51,17},35}
};
Q heading(float t,const Route& a) {
    if(t<10) {
        float pitch=.2169f-.186f*blend(t,2.4f,6.8f)+.128f*blend(t,7.23f,8.52f);
        return axis(X,pitch);
    }
    float trim=.035f*(1-blend(t,21,24)+blend(t,26,29))-.029f*blend(t,48,50);
    return orientation(a.v,a.bank,trim);
}
void place(Plane& a,V p,V v,Q q) {
    a.prev=a.p;
    a.prevQ=a.q;
    a.p=p;
    a.q=q;
    a.v=v;
    a.ias=len(v-wind)*expf(-p.z/17300);
    a.age+=step;
    a.wheel=fmodf(a.wheel+step*a.ias/.34f*sat(a.gear),2*PI);
    for(int j=0;j<2;j++) {
        a.prop[j]=fmodf(a.prop[j]+a.rpm[j]*(PI/30)*step,2*PI);
    }
}
void flyPlayer(Plane& a,float t) {
    Route r=route(t,flight);
    Q q=heading(t,r);
    a.grounded=t<8.45f;
    a.throttle=1;
    a.power=1250;
    a.rpm[0]=mix(800.f,2770.f,blend(t,0,.98f));
    a.gearDown=t<10.28f;
    a.gear=1-sat((t-10.28f)/3);
    a.flaps=t<12?Takeoff:Up;
    a.flap=.48f*(1-blend(t,12,13.8f));
    a.compression[0]=a.compression[1]=.098f*(1-blend(t,7.71f,8.48f));
    a.compression[2]=.04f*(1-blend(t,2.39f,2.86f));
    if(a.grounded) r.p.z=18-(q*V{0,.56f,-1.92f+a.compression[0]}).z;
    a.pitch=.55f*(blend(t,7,8)-blend(t,9,10.12f));
    a.roll=clamp(2*(route(t+.33f,flight).bank-r.bank),-.7f,.7f);
    place(a,r.p,r.v,q);
}

Route fighter(float t) {
    constexpr Key escape[]={
        {37.5f,{-1727.5f,3546.5f,745},{-87,103,-22},-52},
        {40,{-1960,3607,681},{-75,-69,-38},-43},
        {45,{-2012,3091,480},{32,-130,-48},-38},
        {50,{-1456,2510,262},{118,-94,-41},-13},
        {53,{-1041,2243,144},{117,-51,-25},-27},
        {55,{-887,2184,109},{15,44,-12},-58},
        {57,{-985,2370,93},{-68,110,-6},-36},
        {59,{-1127,2577,103},{-65,92,19},-57},
        {62,{-1403,2693,179},{-101,-22,27},-39}
    };
    if(t>=37.5f) return route(t,escape);
    constexpr Key entry[]={
        {14,{1490,2140,650},{-155,-35,-42},-25},
        {20,{404,2019,398},{-192,-43,-53},-49},
        {22,{36,1931,306},{-190,-32,-36},-64},
        {24,{-301,1861,287},{-134,98,31},-43}
    };
    if(t<=22) return route(t,entry);
    const Route a=route(t,flight);
    Q q=heading(t,a);
    float side=26-51*blend(t,24.48f,25.64f)+43*blend(t,27,31);
    V offset={side,96-32*blend(t,27,31),1.1f+7*sinf((t-25)*.99f)*blend(t,25,28)-13*blend(t,31,33.6f)};
    V p=a.p+q*offset;
    float bank=-62+103*blend(t,24.7f,26.9f)-75*blend(t,27.5f,31)+80*blend(t,31,34);
    if(t<24.5f) {
        Route r=route(t,entry);
        p=mix(r.p,p,blend(t,22,24.5f));
    }
    if(t>35) {
        // The wingman banks out of the cloud in the opposite direction.
        V exit={-1510-(t-35)*87,3289+(t-35)*103,800-(t-35)*22};
        p=mix(p,exit,blend(t,35,37.42f));
        bank-=98*blend(t,35,37);
    }
    return {p,{},rad(bank)};
}
constexpr Key crossing[]={
    {14,{-1380,311,504},{97,139,-26},18},
    {21,{-792,1346,313},{105,145,-15},24},
    {24,{-503,1850,312},{68,165,11},39},
    {25,{-423,2028,342},{100,156,38},56},
    {28,{-9,2307,455},{169,71,34},27},
    {35,{981,2079,594},{41,-158,2},54},
    {44,{462,1195,381},{-114,-6,-31},8},
    {53,{-421,1634,303},{-40,135,0},23},
    {62,{163,2632,423},{130,67,9},34}
};

constexpr int firstLaunch=4878,secondLaunch=5204,travel=91,impactTick=secondLaunch+travel;
constexpr int breakupTick=6102;
V attackPosition(float t) {
    Route r=route(t,flight);
    Q q=heading(t,r);
    V pos=r.p+q*V{-17+29*blend(t,40.5f,45.3f),196-105*blend(t,37,42),18-16*blend(t,39,42)};
    pos+=q*V{11,-24,5}*(blend(t,44.25f,46)*blend(t,48.7f,46));
    if(t<39) pos+=V{137,88,-81}*blend(t,39,36.4f);
    if(t>48.1f) {
        float dt=t-breakupTick*step;
        V end=V{-551,2872,133}+V{-102,-59,-21}*dt;
        pos=mix(pos,end,blend(t,48.1f,50.25f));
    }
    return pos;
}
Q attackAngle(float t) {
    Route a=route(t,flight);
    float yaw=atan2f(a.v.x,a.v.y)+rad(8)-rad(6)*blend(t,44,47);
    float bank=rad(26-63*blend(t,44,46)+39*blend(t,46,48)-61*blend(t,48.3f,50.7f));
    return axis(Z,-yaw)*axis(X,atan2f(a.v.z,hypotf(a.v.x,a.v.y))+.032f)*axis(Y,bank);
}
// Plan the crossing of the second rocket, including the inherited velocity
// and discrete motor impulse. The rocket itself uses the regular integrator.
V intercept() {
    float t=secondLaunch*step;
    Route a=route(t,flight);
    Q q=heading(t,a);
    float elapsed=travel*step;
    float integral=step*step*(travel*(travel+1)*.5f);
    V shell=a.p+q*rocketMount(1)+(a.v+q*Y*25)*elapsed+(q*Y*330-Z*9.80665f)*integral;
    return shell-attackAngle(impactTick*step)*V{3.65f,1.3f,0};
}
V manta(float t) {
    static const V delta=intercept()-attackPosition(impactTick*step);
    float blendIn=blend(t,42,impactTick*step);
    float blendOut=blend(t,46.17f,impactTick*step);
    return attackPosition(t)+delta*(blendIn*blendOut);
}

void combat(Game& g,float t,int tick) {
    if(tick==1680) {
        g.spawn(1,Viper,fighter(t).p,0,120);
        g.spawn(2,Viper,route(t,crossing).p,0,128);
    }
    if(tick==2400) {
        g.phase=Channel;
        g.target=1;
    }
    if(g.planes[1].active) {
        Route a=fighter(t);
        V velocity=t<22?a.v:(fighter(t+.008f).p-fighter(t-.008f).p)*62.5f;
        Plane& first=g.planes[1];
        place(first,a.p,velocity,orientation(velocity,a.bank));
        first.roll=sinf(t*1.52f)*.49f;
        if(t>30 && t<37 && tick%2==0) {
            g.emit(Smoke,first.p+first.q*first.localEngine(),wind+Z*3,1.52f,2.4f,.69f);
        }
        Route b=route(t,crossing);
        place(g.planes[2],b.p,b.v,orientation(b.v,b.bank));
    }
    if(tick==4320) g.spawn(3,Manta,manta(t),0,100);
    if(tick==4560) {
        g.phase=Intercept;
        g.target=3;
    }
    Plane& strike=g.planes[3];
    if(strike.active && !strike.crashed) {
        if(tick<=breakupTick) {
            place(strike,manta(t),(manta(t+.008f)-manta(t-.008f))*62.5f,attackAngle(t));
            strike.rpm[1]=2210.f-2050.f*blend(t,44.1f,46.4f);
        } else {
            V velocity=strike.v-Z*(9.80665f*step);
            place(strike,strike.p+velocity*step,velocity,strike.q*axis({.24f,.89f,.15f},step*3.48f));
            if(strike.p.z<.4f) {
                g.impact(3,true);
                for(int i=0;i<112;i++) {
                    V d={g.random()-.5f,g.random()-.5f,g.random()};
                    g.emit(Spray,strike.p+d*4,d*52+Z*14,i<16?2+g.random()*4:.42f+g.random()*.56f,2+g.random()*2);
                }
            }
        }
    }
    Control c{};
    c.guns=(tick>=2938 && tick<=3053) || (tick>=3208 && tick<3265);
    c.rocket=tick==firstLaunch || tick==secondLaunch;
    g.weapons(0,c);
    g.projectiles();
    if(tick==2997) {
        auto& a=g.planes[1];
        g.hurt(1,Left,8,a.p+a.q*V{-3.24f,.036f,-.08f},a.q*Z);
        g.hit=.19f;
    }
    if(tick==3055) {
        auto& a=g.planes[1];
        if(a.hp[Engine]>23) g.hurt(1,Engine,a.hp[Engine]-23,a.p+a.q*a.localEngine(),a.q*X);
    }
    if(tick==impactTick && strike.hp[Engine2]>0) {
        g.hurt(3,Engine2,110,strike.p+strike.q*strike.localEngine(1),strike.q*X);
        g.explode(strike.p+strike.q*strike.localEngine(1),strike.v*.15f,.64f);
    }
    // Let the damaged engine and wing tear away first so both are
    // silhouetted against the water before the central flash.
    if(tick==6020 || tick==6040) {
        bool engine=tick==6020;
        g.detach(3,engine?Engine2:Right);
        auto& piece=g.debris.back().plane;
        piece.v+=engine?V{17,-18,-24}:V{-27,21,-16};
        piece.omega=engine?V{2,.8f,-1.47f}:V{2.2f,-1.1f,.62f};
        if(engine) g.explode(strike.p+strike.q*strike.localEngine(1),strike.v*.42f,.31f);
    }
    if(tick==breakupTick) {
        g.breakup(3);
        g.target=-1;
        g.kills=1;
        g.score=2000;
    }
    if(tick==6840) g.target=1;
    for(int i=1;i<4;i++) {
        auto& a=g.planes[i];
        if(!a.active) continue;
        a.visible=!a.dead && g.sight(g.planes[0].p,a.p);
        if(a.visible) {
            a.lastSeen=a.p;
            a.lost=0;
        } else a.lost+=step;
    }
    g.effects();
}
} // namespace

void stage(Game& g,float time) {
    unsigned stop=unsigned(clamp(time,0,60)*120+.5f);
    if(time==0 || g.phase==Ready || g.ticks>stop) {
        g.reset();
        g.start();
        flyPlayer(g.planes[0],0);
    }
    while(g.ticks<stop) {
        ++g.ticks;
        g.time=g.ticks*step;
        g.airborne=g.time>=8.45f;
        g.hit=std::max(0.f,g.hit-step);
        flyPlayer(g.planes[0],g.time);
        combat(g,g.time,int(g.ticks));
    }
    for(auto& a:g.planes) {a.prev=a.p;a.prevQ=a.q;}
}
