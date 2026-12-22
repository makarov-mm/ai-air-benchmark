#include "sim.h"
#include "world.h"
#include "clouds.h"
#include <cstdio>

namespace {
constexpr float gravity=9.80665f;
struct Model {
    float mass,area,span,kW,staticThrust,cd0,roll,lever;
    V inertia;
    float body,wing,tail,engine;
};
constexpr Model models[]={
    {3400,22,11.4f,1250,10600,.0217f,.281f,3.8f,{7900,5400,11200},100,55,45,50},
    {3150,20,10.6f,1130,9800,.024f,.306f,3.6f,{6800,4500,9900},100,55,45,50},
    {8600,48,18.6f,860,9200,.045f,.105f,5.3f,{41700,51000,86000},170,85,65,65}
};
constexpr float peak=1.57f,slope=5.f,base=.19f,flapLift=.69f;
constexpr V wheels[]={{-1.85f,.56f,-1.92f},{1.85f,.56f,-1.92f},{0,-3.75f,-.91f}};
float height(V p){return std::max(0.f,terrain(p.x,p.y));}
float smooth(float x){x=sat(x);return x*x*(3-2*x);}
float move(float value,float target,float delta){return value+clamp(target-value,-delta,delta);}
void turn(Q& q,V w){q=norm(q*Q{1,w.x*step*.5f,w.y*step*.5f,w.z*step*.5f});}
float lift(float a,float flap) {
    // Smooth knee and separation beyond the peak. Keep some lift from the flat plate.
    float limit=(a>0?peak-base:1.13f+base)/slope;
    float excess=fabsf(a)-limit;
    float e=clamp(excess+.02f,0,.04f);
    float effective=std::min(fabsf(a),limit+.02f)-e*e/.08f;
    float attached=base+flapLift*flap+copysignf(effective*slope,a);
    return mix(attached,.48f*sinf(2*a),smooth((excess-.005f)/.22f));
}
}
V Plane::localEngine(int i) const{return type==Manta?V{i?3.65f:-3.65f,1.3f,0}:V{0,2.7f,0};}
V gunMount(int gun){return {(gun&1?1.f:-1.f)*(gun<2?2.15f:2.6f),1.28f,-.16f};}
V rocketMount(int rail){return {(rail&1?1.f:-1.f)*(4.33f-.53f*(rail/2)),-.06f,-.55f};}
float Plane::integrity(Component c) const{
    auto& m=models[type];
    return hp[c]/(c==Body?m.body:c==Tail?m.tail:c>=Engine?m.engine:m.wing);
}
float Game::random(){seed=1664525u*seed+1013904223u;return (seed>>8)*(1.f/16777216);}
void Game::announce(const char* text,float duration){message=text;messageTime=duration;}
void Game::reset(){
    int old=best;
    auto s=std::move(shots);auto e=std::move(particles);auto d=std::move(debris);
    *this=Game{};
    shots=std::move(s);particles=std::move(e);debris=std::move(d);
    shots.clear();particles.clear();debris.clear();
    shots.reserve(1024);particles.reserve(4096);debris.reserve(40);
    best=old;
    Plane& a=planes[0];a.active=a.grounded=true;
    a.p=a.prev={0,-690,19.655f};
    a.q=a.prevQ=axis(X,.2169f);a.ias=3;
    a.compression[0]=a.compression[1]=.1f;a.compression[2]=.04f;
}
void Game::start(){if(phase!=Ready)reset();phase=Departure;}
void Game::spawn(int i,Type type,V p,float heading,float speed){
    auto& m=models[type];
    Plane& a=planes[i];
    a={};a.type=type;a.active=true;a.p=a.prev=p;
    Q direction=axis(Z,-heading);
    a.v=direction*Y*speed;a.ias=len(a.v-wind);
    float trim=(gravity*m.mass/(.6125f*m.area*speed*speed)-base)/slope;
    a.q=a.prevQ=direction*axis(X,trim);
    a.throttle=.72f;a.gearDown=false;a.gear=a.flap=0;a.flaps=Up;
    a.ammo=type==Manta?0:type==Viper?700:1600;a.rockets=type==Kestrel?8:0;
    a.hp[Body]=m.body;a.hp[Left]=a.hp[Right]=m.wing;a.hp[Tail]=m.tail;
    a.hp[Engine]=m.engine;a.hp[Engine2]=type==Manta?m.engine:0;
    a.rpm[0]=a.rpm[1]=2180;a.prop[1]=.74f;
    a.goal=p+direction*Y*1500;a.memory=planes[0].p;a.reaction=i*.046f;
}

void Game::fly(int i,Control c) {
    Plane& a=planes[i];auto& m=models[a.type];bool twin=a.type==Manta;
    a.prev=a.p;a.prevQ=a.q;a.age+=step;
    a.hitTime=std::max(0.f,a.hitTime-step);
    if(a.dead){c={};a.deadTime+=step;a.throttle*=.98f;a.muzzle=0;}
    if(a.skidding){
        // A low-energy belly landing leaves the airframe in view. The keel
        // slides on the surface until friction, a steep grade or a wall stops it.
        a.v.z=0;
        const float initialSpeed=len(a.v);
        V dir=unit(a.v,a.q*Y);
        a.v=dir*std::max(0.f,initialSpeed-6.3f*step);
        V next=a.p+a.v*step;
        float contact=1,level=height(next);
        if(level==0||fabsf(level-height(a.p))>.21f||obstacle(a.p,next,.83f,contact))a.v={};
        a.p+=a.v*step;
        a.p.z=height(a.p)+.74f;
        V forward=a.q*Y;
        a.q=mix(a.q,axis(Z,-atan2f(forward.x,forward.y))*axis(X,.051f),step*7);
        a.ias=len(a.v-wind);a.power=0;a.throttle=0;
        for(int j=0;j<(twin?2:1);j++){
            a.rpm[j]=move(a.rpm[j],0,step*2400);
            a.prop[j]=fmodf(a.prop[j]+a.rpm[j]*(PI/30)*step,2*PI);
        }
        if(initialSpeed>2&&ticks%5==0){
            V keel=a.p-Z*.63f-dir*1.1f;
            emit(Dust,keel,wind+Z*1.5f,.85f+initialSpeed*.032f,1.3f);
            if(initialSpeed>13)emit(Spark,keel,Z*2-dir*3,.085f,.24f,1);
        }
        return;
    }
    a.throttle=sat(a.throttle+c.throttle*.35f*step);
    a.pitch=move(a.pitch,c.pitch,step*(c.pitch==0?4.7f:2.75f));
    a.roll=move(a.roll,c.roll,step*(c.roll==0?6.6f:4.7f));
    a.yaw=move(a.yaw,c.yaw,step*4);
    if(c.gear&&!a.grounded)a.gearDown=!a.gearDown;
    a.gear=move(a.gear,a.gearDown?1.f:0.f,step/3);
    if(c.flaps)a.flaps=Flaps((a.flaps+1)%3);
    a.flap=move(a.flap,a.flaps==Up?0.f:a.flaps==Landing?1.f:.48f,step*.55f);
    const V rel=a.v-wind;
    const V air=conj(a.q)*rel;
    float speed=len(air);
    float rho=1.225f*expf(-a.p.z/9400);
    float pressure=.5f*rho*len2(air);
    float qa=pressure*m.area;
    float weight=m.mass*gravity;
    V up=conj(a.q)*Z;
    a.ias=sqrtf(pressure/.6125f);
    float alpha=a.aoa=atan2f(-air.z,std::max(.01f,air.y));
    a.beta=atan2f(air.x,std::max(.01f,air.y));
    float separated=smooth((fabsf(alpha)-.265f)/.16f);
    a.stalled=(!a.grounded&&speed>7&&(alpha>.289f||alpha<-.274f||air.y<0));
    V force{},torque{};
    auto apply=[&](V f,V r){force+=f;torque+=cross(r,f);};

    // Propulsive force and reaction, with governor lag and windmilling drag.
    a.power=0;
    float wash=0;
    for(int j=0;j<(twin?2:1);j++){
        float health=a.integrity(Component(Engine+j));
        float efficiency=sat(health/.6f)*(health<.25f?.82f+.18f*sinf(a.age*47+j):1.f);
        float idle=health>0?780.f:std::min(550.f,speed*5);
        float targetRPM=idle+a.throttle*1950*efficiency;
        a.rpm[j]+=(targetRPM-a.rpm[j])*step*2.7f;
        a.prop[j]=fmodf(a.prop[j]+a.rpm[j]*(PI/30)*step,2*PI);
        float rpm=sat((a.rpm[j]-780)/1950);
        float power=m.kW*std::min(efficiency,rpm)*powf(rho/1.225f,.55f);
        a.power+=power;
        float thrust=std::min(m.staticThrust*(1-.048f*smooth((speed-45)/25))*rpm,power*802/std::max(1.f,speed));
        thrust-=pressure*(1-rpm)*(health>0?.21f:.49f);
        wash+=std::max(0.f,thrust);
        apply(Y*thrust,a.localEngine(j));
        torque.y-=power*.21f;
    }

    // Half wings sample the flow at their own pressure centers, including roll rate.
    V d=unit(air,Y);
    float arm=m.span*.23f;
    float stallBuffet=separated*sinf(a.age*33);
    float kg=m.mass/3400;
    for(int j=0;j<2;j++){
        float side=j?1.f:-1.f;
        Component part=j?Right:Left;
        float health=a.integrity(part);
        if(health<=0)continue;
        V r{side*arm,0,-.12f};
        V flow=air+cross(a.omega,r);
        float raw=atan2f(-flow.z,std::max(.01f,flow.y));
        float dyn=.25f*rho*m.area*len2(flow);
        float cl=lift(raw,a.flap)*(1-.55f*(1-health));
        cl-=side*(m.roll*a.roll*health*(1-.73f*separated)+.05f*stallBuffet);
        float cd=.048f*cl*cl+.16f*separated+.025f*(1-health);
        apply((unit(cross(X,flow),Z)*cl-unit(flow)*cd)*dyn,r);
    }
    float parasite=m.cd0+.023f*a.gear+.071f*a.flap*a.flap+.04f*fabsf(a.yaw);
    force-=d*(qa*parasite);

    // Trim estimates the lift needed to balance gravity. The stick commands
    // extra incidence through the elevator. Rate feedback assists short key presses.
    float invQ=weight/std::max(qa,weight*.63f);
    float bankTerm=clamp(1.37f-.37f*up.z,.8f,1.68f)*len(cross(unit(rel,Y),Z));
    bankTerm-=wash/weight*sinf(alpha);
    if(up.z<0)bankTerm=mix(bankTerm,-1.f,smooth(-up.z));
    float demand=clamp(invQ*bankTerm,-1.f,1.36f+.61f*a.flap);
    float stickLift=std::min(6.3f*invQ,1.36f);
    float incidence=(demand-base-flapLift*a.flap+a.pitch*stickLift)/slope;
    incidence=clamp(incidence,-.245f,.312f-.063f*a.gear);
    if(a.grounded){
        float rolling=smooth((speed-10)/20);
        incidence=mix(.212f,.015f,rolling)+a.pitch*.30f;
        incidence=clamp(incidence,-.03f,.266f);
    }
    float tail=a.integrity(Tail);
    float speedFactor=clamp(speed/86,.34f,1.65f);
    float control=tail*(1-.6f*separated);
    float pitchTarget=(qa*lift(incidence,a.flap)/m.mass-gravity*up.z)/std::max(25.f,speed);
    if(a.grounded)pitchTarget=0;
    float pitchForce=clamp((incidence-alpha)*9.3f*control
        +(pitchTarget*control-a.omega.x)*(1.57f/speedFactor)-.32f*separated,-1.65f,1.65f);
    float coord=gravity*up.x/std::max(speed,30.f);
    float yawForce=clamp((a.beta*2.25f+.54f*a.yaw)*control
        +(a.omega.z-coord)*(1.6f/speedFactor),-1.f,1.f);
    const float tailQ=(qa+wash*1.35f)*.172f*tail;
    apply(V{-yawForce,-.013f*(fabsf(yawForce)+fabsf(pitchForce)),-pitchForce}*tailQ,-Y*m.lever);
    force.x-=qa*.48f*a.beta;
    torque.y+=qa*arm*up.x*sat(up.z)*.045f*(1-fabsf(a.roll))+.2f*a.power*sat(speed/45);
    torque.y-=qa*arm*(.014f*a.omega.y/speedFactor+.045f*a.beta);
    a.load=force.z/weight;
    torque-=a.omega*((.011f*qa+110.f)*kg);
    // Three independent spring/damper contacts. Spring loads also bound tire friction.
    bool was=a.grounded;
    a.grounded=false;
    int mains=0;
    float h=height(a.p);
    float down=-a.v.z;
    if(a.gear>.995f&&a.p.z<h+4&&!a.crashed){
        for(int j=0;j<3;j++){
            V r=wheels[j];
            V at=a.p+a.q*r;
            float ground=terrain(at.x,at.y);
            float travel=ground>0?ground-at.z:0;
            a.compression[j]=clamp(travel,0,.29f);
            if(travel<=0)continue;
            if(j<2)mains++;
            V velocity=a.v+a.q*cross(a.omega,r);
            float load=clamp((j==2?186000:130000)*travel-(j==2?14300:21300)*velocity.z,0,124000)*kg;
            V front=unit(cross(Z,a.q*X),Y);
            if(j==2)front=axis(Z,.56f*a.yaw)*front;
            V across=cross(front,Z);
            float slide=dot(velocity,across),rolling=dot(velocity,front);
            float grip=j==2?.48f:.72f;
            float brake=c.brake?.285f:.022f;
            V friction=across*clamp(-slide*8600*kg,-grip*load,grip*load)+front*clamp(-rolling*6800*kg,-load*brake,load*brake);
            apply(conj(a.q)*(Z*load+friction),r);
        }
        a.grounded=mains>0;
        if(a.grounded)a.wheel=fmodf(a.wheel+dot(a.v,a.q*Y)*step/.34f,2*PI);
    }else for(float& comp:a.compression)comp=0;
    if(!was&&a.grounded){
        if(down>2)for(int j=0;j<2;j++)emit(Dust,a.p+a.q*wheels[j],wind,.54f,1.6f);
        if(i==0&&airborne){
            if(!touched)precision=fabsf(a.p.x)<=5&&fabsf(a.p.y)<800&&down<=2;
            touched=true;
        }
        if(down>6.2f||fabsf(up.x)>.48f){impact(i,false);return;}
    }
    if(i==0&&touched&&!a.grounded)precision=false;
    if(i==0&&phase==Return){
        bool inside=mains==2&&fabsf(a.p.x)<20.1f&&fabsf(a.p.y)<799;
        stopped=inside&&a.gear>=.999f&&len(a.v)<25.f/3.6f?stopped+step:0;
    }
    // Semi-implicit rigid body step. Principal axes coincide with the aircraft frame.
    V I=m.inertia,w=a.omega;
    V angularMomentum{I.x*w.x,I.y*w.y,I.z*w.z};
    torque-=cross(w,angularMomentum);
    a.omega+=V{torque.x/I.x,torque.y/I.y,torque.z/I.z}*step;
    if(len2(a.omega)>49)a.omega=unit(a.omega)*7;
    turn(a.q,a.omega);
    a.v+=(a.q*force/m.mass-Z*gravity)*step;
    a.p+=a.v*step;
    float t=1;
    float bottom=a.p.z-height(a.p);
    float tip=arm*2.05f*fabsf(up.x);
    bool contact=bottom<std::max(.68f,tip+.1f)||obstacle(a.prev,a.p,.9f,t);
    if(!a.dead&&!contact&&a.p.z<250){
        // Wing probes sweep the actual motion of the body frame, including roll.
        for(float fraction:{-.47f,.47f,-.27f,.27f}){
            V r=X*(m.span*fraction)-Z*.12f;
            V from=a.prev+a.prevQ*r,to=a.p+a.q*r;
            float f=1;
            if(obstacle(from,to,.22f,f)){
                contact=true;t=std::min(t,f);
            }
            if(bottom<14){
                V mid=(from+to)*.5f;
                if(mid.z<height(mid)+.1f||to.z<height(to)+.1f)contact=true;
            }
        }
    }
    if(contact){
        if(t<1)a.p=mix(a.prev,a.p,t);
        impact(i,terrain(a.p.x,a.p.y)<=0);
    }
}

namespace {
struct Contact {float t=1; int id=-1; Component part=Body;V n{};};
bool aircraftHit(const Plane& a,V from,V to,float radius,Contact& result) {
    // Relative sweep from old to new body frame. Both translation and rotation
    // of the target contribute to the swept segment.
    V start=from-a.prev,finish=to-a.p;
    float extent=(a.type==Manta?10.f:6.f)+radius+.5f*len(start-finish);
    if(len2(start+finish)>4*extent*extent)return false;
    bool found=false;
    V ray=conj(a.prevQ)*start;
    V delta=conj(a.q)*finish-ray;
    auto volume=[&](Component part,V center,V size,bool box=false){
        if(a.detached&(1u<<part))return;
        V o=ray-center;
        size+=V{radius,radius,radius};
        float t=0;V n{};
        if(box){
            float exit=result.t;
            auto slab=[&](float x,float dx,float r,V direction){
                if(fabsf(dx)<.00001f)return fabsf(x)<r;
                float sign=copysignf(1,dx);
                float entry=(-sign*r-x)/dx;
                if(entry>t){t=entry;n=-sign*direction;}
                exit=std::min(exit,(sign*r-x)/dx);
                return t<exit;
            };
            if(!slab(o.x,delta.x,size.x,X)||!slab(o.y,delta.y,size.y,Y)||!slab(o.z,delta.z,size.z,Z))return;
        }else{
            auto local=[&](V v){return V{v.x/size.x,v.y/size.y,v.z/size.z};};
            V p=local(o),d=local(delta);
            float A=len2(d),B=dot(p,d),C=len2(p)-1,D=B*B-A*C;
            if(D<0||A<1e-10f)return;
            t=C<0?0.f:(-B-sqrtf(D))/A;
            if(t<0||t>=result.t)return;
            n=unit(local(p+t*d),Z);
        }
        result.t=t;result.n=a.q*n;result.part=part;found=true;
    };
    bool twin=a.type==Manta;
    float span=models[a.type].span*.5f;
    if(twin){
        volume(Body,{0,1.34f,.06f},{.93f,4.48f,1.04f});
        volume(Body,{0,-2.62f,.1f},{.65f,3.8f,.67f});
        volume(Engine,a.localEngine(),{.76f,2.52f,.8f});
        volume(Engine2,a.localEngine(1),{.76f,2.52f,.8f});
    }else{
        volume(Body,{0,-.23f,.04f},{.66f,2.79f,.80f});
        volume(Body,{0,-.31f,.7f},{.43f,1.13f,.54f});
        volume(Body,{0,-2.6f,.12f},{.43f,2.38f,.46f});
        volume(Engine,{0,2.28f,0},{.64f,1.08f,.67f});
        volume(Tail,{0,-4.66f,.85f},{.13f,.69f,1.02f},true);
    }
    for(float side:{-1.f,1.f}){
        if(twin)volume(Tail,{side*2.85f,-6.27f,.87f},{.18f,1.25f,1.37f},true);
        volume(Tail,{side*(twin?1.66f:1.08f),twin?-6.34f:-4.41f,twin?.38f:.26f},
            {twin?1.68f:1.11f,twin?1.03f:.69f,twin?.14f:.1f},true);
        auto part=side<0?Left:Right;
        for(int k=1;k<9;k++){
            float s=(k+.5f)/9;
            float chord=twin?4.26f-2.54f*s:a.type==Viper?2.78f-1.55f*s:2.98f-1.68f*s;
            float front=twin?1.95f-.97f*s:a.type==Viper?1.47f-.94f*s:1.40f-.72f*s;
            float z=-.34f+(twin?.48f:.40f)*s;
            volume(part,{side*span*s,front-chord*.365f,z+.015f*chord},
                {span/18,chord*.365f,.071f*chord},true);
            volume(part,{side*span*s,front-chord*.865f,z+.01f*chord},
                {span/18,chord*.135f,.035f*chord},true);
        }
    }
    return found;
}
V aimPoint(const Plane& a,const Plane& b){
    V relative=b.v-a.v,d=b.p-a.p;
    float t=len(d)/820;
    for(int k=0;k<4;k++)t=len(d+relative*t)/820;
    return b.p+relative*t+Z*(.5f*gravity*t*t);
}
float blast(float range){return 45*smooth(1-range/14);}
V center(const Plane& a,Component part){
    if(part>=Engine)return a.localEngine(part-Engine);
    if(part==Left||part==Right)return V{(part==Left?-1.f:1.f)*models[a.type].span*.27f,0,-.13f};
    if(part==Tail)return V{0,a.type==Manta?-6.3f:-4.48f,.34f};
    return {};
}
bool terrainHit(V start,V end,float& t) {
    if(std::min(start.z,end.z)>900)return false;
    if(end.z>height(end))return false;
    float lo=0,hi=1;
    for(int k=0;k<9;k++){float mid=(lo+hi)*.5f;V p=mix(start,end,mid);if(p.z>height(p))lo=mid;else hi=mid;}
    if(hi>t)return false;
    t=hi;return true;
}
}
V Game::lead() const{return target>0?aimPoint(planes[0],planes[target]):planes[0].p+planes[0].q*Y*300;}
void Game::weapons(int i,Control c) {
    auto& a=planes[i];
    a.muzzle=std::max(0.f,a.muzzle-step);
    if(a.cooldown>0)--a.cooldown;
    if(a.rocketCooldown>0)--a.rocketCooldown;
    if(c.guns&&a.ammo&&a.cooldown==0&&shots.size()<=1020){
        a.cooldown=10;a.muzzle=.04f;
        int n=(i==0?4:2);
        for(int j=0;j<n;j++){
            V mount=gunMount(j);
            V start=a.p+a.q*mount;
            V dir=unit(Y*300-mount)+V{random()-.5f,0,random()-.5f}*.0045f;
            V v=a.v+a.q*unit(dir)*820;
            bool tracer=(a.ammo--%5)==0;
            shots.push_back({start,v,i,false,tracer});
            if(tracer)emit(Casing,start-a.q*(Y*1.1f+Z*.16f),a.v-a.q*Z*6,.075f,.96f);
        }
    }
    if(c.rocket&&a.rockets&&a.rocketCooldown==0&&shots.size()<1024){
        V start=a.p+a.q*rocketMount(8-a.rockets);
        V dir=a.q*Y;
        shots.push_back({start,a.v+dir*25,i,true,true,0,dir});
        --a.rockets;a.rocketCooldown=42;
    }
}
void Game::projectiles(){
    for(size_t k=shots.size();k-- >0;){
        Shot& s=shots[k];
        if(s.rocket){
            if(s.age<1.199f){
                s.v+=s.motor*(330*step);
                for(int puff=0;puff<5;puff++){
                    V nozzle=s.p-s.motor*.84f+s.v*(step*(puff/5.f));
                    emit(Trail,nozzle,wind,.7f,1.42f);
                }
            }
            else s.v-=s.v*(.026f*step);
        }
        s.age+=step;s.v.z-=gravity*step;
        V end=s.p+s.v*step;
        Contact h;
        bool ground=terrainHit(s.p,end,h.t);
        float solid=1;
        if(std::min(s.p.z,end.z)<550&&obstacle(s.p,end,0,solid)&&solid<=h.t){ground=true;h.t=solid;}
        for(int j=0;j<5;j++){
            auto& targetPlane=planes[j];
            if(!targetPlane.active||targetPlane.crashed||(j==s.owner&&s.age<.25f))continue;
            if(aircraftHit(targetPlane,s.p,end,s.rocket?.09f:.012f,h))h.id=j;
        }
        V point=mix(s.p,end,h.t);
        if(s.owner>0&&len2(point-planes[0].p)<45*45){
            incoming=.6f;incomingFrom=planes[0].p-unit(s.v-planes[0].v,Y)*650;
        }
        if(h.id>=0||ground){
            if(h.id>=0){
                bool enemy=!planes[h.id].dead&&s.owner==0&&h.id>0;
                if(enemy){hit=.18f;if(s.rocket)++rocketHits;else ++hits;}
                hurt(h.id,h.part,s.rocket?110.f:8.f,point,h.n);
            }else if(point.z<.1f){emit(Spray,point,Z*6,.82f,.86f);emit(Foam,point,Z*.08f,1.26f,1.1f);}
            else emit(Dust,point,Z*2,.55f,.65f);
            if(s.rocket){
                explode(point,s.v*.05f,.58f);
                for(int j=0;j<5;j++){
                    Plane& b=planes[j];
                    if(!b.active||b.crashed||len2(point-b.p)>24*24)continue;
                    for(int l=0;l<Parts;l++){
                        auto part=Component(l);
                        if(b.hp[l]<=0)continue;
                        V where=b.p+b.q*center(b,part);
                        float amount=blast(len(where-point));
                        if(amount>.01f&&sight(point+Z*.07f,where))hurt(j,part,amount,where,unit(point-where,Z));
                    }
                }
            }
        }else if(s.age<(s.rocket?8.f:3.f)){s.p=end;continue;}
        s=shots.back();shots.pop_back();
    }
}

void Game::emit(Effect kind,V p,V v,float size,float life,float heat){
    if(particles.size()>=4096)return;
    particles.push_back({kind,p,v,size,life,0,random()*2*PI,heat});
}
void Game::explode(V p,V v,float scale){
    emit(Flash,p,v,scale*8,.155f,1);
    auto sphere=[this](){return unit(V{random()-.5f,random()-.5f,random()-.5f},Z);};
    for(int j=0;j<26;j++){
        V normal=sphere();
        V start=p+normal*scale*(2*random());
        emit(Flame,start,v*.42f+normal*(6+random()*11)*scale,(2+random()*4)*scale,.45f+random()*.72f,1);
        emit(Smoke,start,v*.3f+normal*scale*10+Z*6,(4+random()*6)*scale,3+random()*6,.66f);
        emit(Shard,start,v+normal*scale*(16+random()*38),scale*(.15f+random()*.5f),2+random()*3);
        emit(Spark,start,v+normal*scale*(16+random()*50),.15f*scale,.8f+random(),1);
    }
}
void Game::detach(int i,Component part){
    Plane& a=planes[i];
    if((a.detached&(1u<<part))||debris.size()>=40)return;
    Debris& d=debris.emplace_back();
    d.plane=a;d.part=part;d.pivot=center(a,part);
    d.plane.v+=a.q*(cross(a.omega,d.pivot)+unit(d.pivot,Z)*7+Z*(random()*9-2));
    d.plane.omega+=V{random()-.5f,random()-.5f,random()-.5f}*9;
    d.plane.hp[part]=1;
    a.detached|=1u<<part;
    a.hp[part]=0;
    a.omega+=V{random()-.5f,(part==Right?1.f:-1.f)*.72f,random()-.5f};
    V p=a.p+a.q*d.pivot;
    for(int j=0;j<16;j++)emit(Shard,p,a.v+V{random()-.5f,random()-.5f,random()-.5f}*25,.2f+random()*.21f,2+random());
}
void Game::breakup(int i){
    Plane& a=planes[i];
    if(a.detached&(1u<<Engine))return;
    a.dead=true;a.hp[Body]=0;
    for(int k=Left;k<Parts;k++)if(k!=Engine2||a.type==Manta)detach(i,Component(k));
    explode(a.p,a.v,a.type==Manta?1.55f:1.f);
}
void Game::hurt(int i,Component part,float amount,V p,V normal){
    Plane& a=planes[i];
    if(a.hp[part]<=0)return;
    if(i==0)damage+=std::min(amount,a.hp[part]);
    a.hp[part]=std::max(0.f,a.hp[part]-amount);a.hitTime=1.1f;
    a.marks[std::min(a.markCount,63)]={conj(a.q)*(p-a.p),conj(a.q)*normal,part};
    a.markCount=std::min(a.markCount+1,64);
    emit(Flash,p,a.v,.94f,.132f,1);
    emit(Smoke,p,a.v*.9f,.47f,.49f);
    for(int j=0;j<9;j++){
        V v=a.v+normal*12+V{random()-.5f,random()-.5f,random()-.5f}*24;
        emit(j<7?Spark:Shard,p,v,.093f+random()*.12f,.33f+.45f*random(),1);
    }
    if(a.hp[part]>0)return;
    if(part==Body)breakup(i);
    else if(part<Engine){
        a.dead=true;detach(i,part);
        explode(p,a.v,.44f);
    }
}
void Game::impact(int i,bool sea){
    Plane& a=planes[i];if(a.crashed)return;
    float floor=height(a.p);
    bool forced=!sea&&!a.dead&&a.gear<.1f&&a.p.z-floor<.9f&&len(a.v)<52&&a.v.z>-4&&(a.q*Z).z>.975f;
    a.dead=true;a.skidding=forced;a.muzzle=0;
    if(forced){a.omega={};a.v.z=0;a.grounded=true;}
    if(!forced&&len(a.v)>35)breakup(i);
    // Sample the intact aircraft before suppressing the crashed body. Detached
    // sections retain their own renderable pose through the secondary impact.
    a.crashed=!forced;
    V p{a.p.x,a.p.y,floor+.15f};
    if(sea){
        for(int j=0;j<69;j++){
            V v{random()-.5f,random()-.5f,random()};
            emit(Spray,p+v*5,v*32+Z*9,2+random()*3,2+random()*2);
        }
        for(int j=0;j<4;j++)emit(Foam,p+Z*(.01f*j),wind*.3f,9+10.f*j,4+j*1.1f);
    }else{
        for(int j=0;j<29;j++)emit(Dust,p,a.v*.17f+V{random()-.5f,random()-.5f,random()}*15,2+random()*3,2+random()*2);
        emit(Scorch,p,{},forced?3.f:11.f,35);
        if(!forced)for(int j=0;j<19;j++)emit(Smoke,p,wind+Z*(4+random()*9),9+random()*8,8+random()*10);
    }
    if(!i)finish(forced?"FORCED LANDING":sea?"WATER IMPACT":"GROUND IMPACT");
}
void Game::effects(){
    for(size_t k=debris.size();k-- >0;){
        auto& d=debris[k];auto& a=d.plane;
        d.age+=step;
        V pivot=a.p+a.q*d.pivot;
        bool heavy=d.part>=Engine;
        V flow=a.v-wind;
        float drag=heavy?.00085f:.005f+.006f*fabsf(dot(a.q*Z,unit(flow)));
        a.v-=(Z*gravity+flow*len(flow)*drag)*step;
        if(!heavy)a.omega+=V{cosf(d.age*4),sinf(d.age*5),.03f}*step*2;
        a.prev=a.p;a.prevQ=a.q;
        turn(a.q,a.omega);pivot+=a.v*step;a.p=pivot-a.q*d.pivot;
        if(heavy&&d.age<6&&ticks%3==0)emit(Smoke,pivot,wind,.99f,2,.75f);
        if(pivot.z<=height(pivot)){
            if(pivot.z>0&&a.v.z<-3)emit(pivot.z<.4f?Spray:Dust,pivot,Z*12,2.7f,1.6f);
            if(terrain(pivot.x,pivot.y)<=0&&pivot.z>-8){a.v={0,0,-3};continue;}
        }else if(d.age<50)continue;
        d=debris.back();debris.pop_back();
    }
    for(size_t k=particles.size();k-- >0;){
        Particle& e=particles[k];
        e.age+=step;
        if(e.age>=e.life){e=particles.back();particles.pop_back();continue;}
        switch(e.kind){
        case Flame: case Smoke: case Trail: case Dust:
            e.v+=(wind+Z*(e.kind==Smoke?4.f:1.f)-e.v)*(step*(e.kind==Flame?1.4f:2.f));
            e.angle+=step*.45f;break;
        case Spray: case Spark: case Casing: case Shard:
            e.v.z-=gravity*step;e.v*=1-step*(e.kind==Spray?.62f:.29f);e.angle+=step*6;
            if(e.p.z<0)e.age=e.life;
            break;
        default:break;
        }
        e.p+=e.v*step;
    }
    for(auto& a:planes){
        if(!a.active||a.crashed||a.skidding)continue;
        for(int j=0;j<(a.type==Manta?2:1);j++){
            auto part=Component(Engine+j);
            float f=a.integrity(part);
            if(f>=.6f||a.detached&(1u<<part))continue;
            if(f<.25f||((ticks%3==0)&&random()<.58f)){
                V p=a.p+a.q*a.localEngine(j);
                emit(Smoke,p,wind+Z*2,(f<.25f?1.4f:.85f)+.53f*random(),2+random()*2,1-f);
                if(f<.25f&&random()<.46f)emit(Flame,p,a.v*.77f,.7f,.29f,1);
            }
        }
        if(a.dead&&ticks%2==0){
            emit(Smoke,a.p,wind+Z*2,2.9f,3.5f,1);
            if(a.hp[Body]<=0)emit(Flame,a.p,a.v*.52f,1.7f,.22f,1);
        }
    }
}

const char* aiName(AI state) {
    constexpr const char* names[]={"PATROL","APPROACH","ATTACK","BREAK","EVADE","EXTEND","REGROUP","AVOID","DISABLED"};
    return names[state];
}
bool Game::sight(V a,V b) const{
    const float distance=len(b-a);
    const int count=1+int(distance/43);
    const V delta=(b-a)/float(count);
    float optical=0;
    for(int k=1;k<=count;k++){
        V p=a+delta*float(k);
        if(p.z<=700&&p.z<height(p))return false;
        if(p.z>=700&&p.z<1900){
            optical+=cloudDensity(p,time)*(distance/count);
            if(optical>93)return false;
        }
    }
    float t=1;
    return !obstacle(a,b,0,t);
}

void Game::updateAI(int i){
    Plane& a=planes[i];
    Plane& player=planes[0];Plane& strike=planes[3];
    if(a.dead){a.ai=Disabled;return;}
    bool twin=a.type==Manta;
    V front=a.q*Y,right=a.q*X,up=a.q*Z;
    V delta=player.p-a.p;
    float distance=len(delta);
    bool line=a.visible&&!player.dead;
    a.aiTime+=step;a.burst-=step;a.reaction-=step;
    bool danger=a.hitTime>0;
    if(a.reaction<=0){
        a.reaction=.136f+.022f*i+.05f*random();
        if(line){
            a.memory=player.p+player.v*(a.reaction*.48f);
            a.blind=0;
        }else a.blind+=a.reaction;
        auto enter=[&](AI ai){
            if(ai==a.ai)return;
            a.ai=ai;a.aiTime=0;
        };
        bool opening=i<3&&!a.passed;
        float offset=i==2?5.f:0;
        float nearest=10000;
        for(float t:{0.f,1.f,2.1f,3.8f,5.1f}){
            V next=a.p+a.v*t;
            nearest=std::min(nearest,next.z-height(next));
        }
        V home{0,3500,850};
        bool boundary=len(a.p-home)>10300||a.p.z>3310;
        if(nearest<112||(a.ai==Avoid&&nearest<220)){
            enter(Avoid);a.goal=a.p+unit(V{front.x,front.y,0},Y)*685+Z*485;
        }else if(boundary){
            enter(Regroup);a.goal=home;
        }else if((danger&&a.ai!=Evade)||(a.ai==Evade&&a.aiTime<2.8f)){
            enter(Evade);a.passed=true;
            a.goal=a.p+right*(i%2?560.f:-560.f)+front*490+Z*158;
        }else if(twin){
            if(!a.orbit&&len(a.p-V{-1500,2600,850})<810)a.orbit=true;
            if(a.orbit){
                enter(Patrol);
                V centerPoint{-430,3400,850};
                V radial=unit(V{a.p.x-centerPoint.x,a.p.y-centerPoint.y,0},-X);
                a.goal=centerPoint+axis(Z,-.86f)*radial*1260;
            }else{
                enter(Approach);a.goal={-1500,2600,850};
            }
        }else if(i==4&&!strike.dead&&distance>1750&&strike.hitTime<=0&&!a.passed){
            enter(Patrol);a.goal=strike.p+unit(strike.v)*525-strike.q*X*285+Z*170;
        }else if(a.ai==Break&&a.aiTime<2.65f){
            // Preserve the escape point, leaving the firing line.
        }else if((a.ai==Break||a.ai==Extend)&&(a.ai!=Extend||a.aiTime<3.4f)){
            if(a.ai==Break){enter(Extend);a.goal=a.p+front*840+Z*130;}
        }else if(distance<170||(a.ai==Attack&&(a.aiTime>7||dot(delta,front)<0))){
            enter(Break);a.passed=true;
            a.goal=a.p+front*660+right*(i%2?380.f:-380.f)+Z*248;
        }else if(opening&&(distance>3000||a.age<5+offset)){
            enter(Patrol);
            a.goal=V{i==2?355.f:-300.f,1960,i==2?760.f:580.f};
        }else if(!line&&a.blind>.85f){
            enter(Regroup);a.passed=true;
            a.goal=a.memory+Z*160;
            if(len(a.goal-a.p)<420||a.blind>11)
                a.goal={900*sinf(a.age*.11f+i),3500+1350*cosf(a.age*.11f+i),655};
        }else if(distance>850||!line||(i==2&&a.age<21&&!a.passed)){
            enter(Approach);
            if(i==4)a.passed=true;
            a.goal=a.memory;
            if(line){
                a.goal+=player.v*std::min(distance/221,5.f);
                if(opening&&i==1)a.goal.x+=78;
                if(i==2&&!a.passed)a.goal+=V{495,95,195};
                if(a.passed&&distance>1500)a.goal-=unit(player.v)*430;
            }
        }else{
            enter(Attack);a.passed=true;
            a.goal=aimPoint(a,player)+V{random()-.5f,random()-.5f,random()-.5f}*6;
            if(a.burst<-.81f&&a.aiTime>.27f&&dot(front,unit(a.goal-a.p))>.9987f)a.burst=.43f+random()*.39f;
        }
        if(a.ai!=Attack)a.goal.z=clamp(a.goal.z,150,3000);
    }
    // This inner loop can only request ordinary control deflections.
    V toward=unit(a.goal-a.p,Y);
    float angle=atan2f(front.y*toward.x-front.x*toward.y,front.y*toward.y+front.x*toward.x);
    float bank=atan2f(-right.z,up.z);
    float wantBank=clamp(angle*1.72f,twin?-.71f:-1.17f,twin?.71f:1.17f);
    if(a.ai==Avoid)wantBank=0;
    if(a.ias<60)wantBank*=.5f;
    float vertical=clamp(toward.z,twin?-.2f:-.39f,twin?.12f:.31f);
    if(a.ai==Avoid)vertical=.41f;
    if(a.ias<50)vertical=std::min(vertical,-.09f);
    Control& c=a.pilot;
    c.roll=clamp((wantBank-bank)*1.46f-.22f*a.omega.y,-1,1);
    float rate=vertical-a.v.z/std::max(32.f,len(a.v));
    float pull=(1.f/std::max(.32f,cosf(bank))-1)*.142f;
    c.pitch=clamp(rate*1.5f+pull-.065f*a.omega.x,-.75f,.91f);
    c.yaw=clamp(angle*.47f,-.27f,.27f);
    float desired=twin?81.f:a.ai==Patrol?(i==4?79.f:89.f):a.ai==Attack?95.f:111.f;
    float hold=twin?.58f:.38f;
    a.throttleTarget=clamp(hold+(desired-a.ias)*.035f+vertical,.15f,1);
    c.throttle=clamp((a.throttleTarget-a.throttle)*7.f,-1,1);
    c.guns=false;
    if(a.ai==Attack&&a.burst>0&&line&&airborne&&distance<670&&distance>165&&dot(front,toward)>.99934f){
        c.guns=true;
        for(int j=1;j<=4;j++)if(j!=i&&planes[j].active&&!planes[j].dead){
            V friendDelta=planes[j].p-a.p;
            float range=dot(front,friendDelta);
            if(range>0&&range<distance+30&&len(friendDelta-range*front)<20)c.guns=false;
        }
    }
}

V Game::waypoint() const {
    if(warning||outside>0)return {0,3500,650};
    if(phase==Return)return {0,-3300,178};
    if(phase==Intercept)return {-1500,2600,850};
    return {0,3200,550};
}
void Game::nextTarget(){
    int startIndex=target<1?0:target;
    target=-1;
    for(int k=0;k<4;k++){
        int i=1+(k+startIndex)%4;
        if(planes[i].active&&!planes[i].dead){target=i;break;}
    }
}
void Game::finish(const char* cause){
    if(phase==Defeat||phase==Victory)return;
    reason=cause;after=0;phase=Defeat;
}
void Game::mission(){
    auto& a=planes[0];
    if(phase==Defeat||phase==Victory||phase==Ready)return;
    if(a.dead){finish("STRUCTURAL FAILURE");return;}
    float radial=len(V{a.p.x,a.p.y-3500,0});
    warning=radial>=11000||a.p.z>3700;
    outside=radial>12000||a.p.z>4000?outside+step:0;
    if(outside>=20-.001f){finish("PATROL AREA ABANDONED");return;}
    if(!airborne&&!a.grounded&&a.p.z-height(a.p)>3)airborne=true;
    if(airborne)flight+=step;
    int total=0,points=0;
    for(int i=1;i<5;i++){
        auto& b=planes[i];
        if(b.active&&b.dead){++total;points+=b.type==Manta?2000:1000;}
    }
    if(total>kills){
        announce("HOSTILE DESTROYED",2);
        kills=total;score=points;
    }
    if(airborne&&a.p.y>=1000&&phase==Departure){
        phase=Channel;
        spawn(1,Viper,{-320,4700,720},PI,320/3.6f);
        spawn(2,Viper,{260,4950,860},PI,320/3.6f);
        announce("TWO FIGHTERS INBOUND");
        target=len(planes[1].p-a.p)<len(planes[2].p-a.p)?1:2;
    }
    if(kills==2&&phase==Channel){
        phase=Intercept;
        V p{1900,9600,1150},diff{280,250,130};
        V route=unit(V{3400,7000,0});
        for(int k=0;k<48&&(len(a.p-p)<2000||len(a.p-p-diff)<2000);k++)p+=route*100;
        if(len(p+diff-V{0,3500,0})>11900)p-=route*5200;
        float heading=atan2f(-route.x,-route.y);
        spawn(3,Manta,p,heading,285/3.6f);
        spawn(4,Viper,p+diff,heading,285/3.6f);
        target=3;
        announce("INTERCEPT THE STRIKE AIRCRAFT",4);
    }
    if(kills==4&&phase==Intercept){
        phase=Return;
        announce("AREA CLEAR - RETURN TO BASE",5);
    }
    if(target>=0&&planes[target].dead)nextTarget();
    if(phase==Return&&stopped>=3-.0001f){
        phase=Victory;landingScore=precision?1500:1000;
        score+=landingScore;best=std::max(score,best);
    }
    if(!a.ammo&&!a.rockets&&kills<4){
        bool live=false;
        for(auto& s:shots)if(s.owner==0)live=true;
        if(!live)finish("AMMUNITION EXPENDED");
    }
}
void Game::tick(Control c){
    if(phase==Ready||phase==Victory||(phase==Defeat&&after>=4))return;
    if(phase==Defeat){after+=step;c={};}
    ++ticks;
    if(phase!=Defeat)time=ticks*step;
    hit=std::max(0.f,hit-step);incoming=std::max(0.f,incoming-step);
    messageTime=std::max(0.f,messageTime-step);
    if(c.cycle)nextTarget();
    for(int i=0;i<5;i++){
        Plane& a=planes[i];
        if(!a.active||a.crashed)continue;
        if(i>0){
            if(!a.dead&&((ticks+i*7)%12==0||a.age<=0)){
                a.visible=sight(a.p,planes[0].p);
                if(a.visible){a.lastSeen=a.p;a.lost=0;}
            }
            if(!a.visible)a.lost+=step;
            updateAI(i);
        }
        Control control=i==0?c:a.pilot;
        if(!a.dead)weapons(i,control);
        fly(i,control);
    }
    for(int i=0;i<5;i++)for(int j=i+1;j<5;j++){
        Plane& a=planes[i];Plane& b=planes[j];
        if(!a.active||!b.active||a.crashed||b.crashed||(a.dead&&b.dead)||len2(a.p-b.p)>24*24)continue;
        bool overlap=false;
        for(int k=0;k<2;k++){
            Plane& src=k?a:b;Plane& dst=k?b:a;
            for(float frac:{0.f,.45f,-.45f,.23f,-.23f}){
                if(frac!=0&&(src.detached&(1u<<(frac>0?Right:Left))))continue;
                V point=X*(models[src.type].span*frac);
                Contact h;
                if(aircraftHit(dst,src.prev+src.prevQ*point,src.p+src.q*point,frac==0?.68f:.2f,h))overlap=true;
            }
        }
        if(overlap){breakup(i);breakup(j);if(i==0)finish("MID-AIR COLLISION");}
    }
    projectiles();
    effects();
    mission();
}

void Game::saveScore(const wchar_t* path) const{
    FILE* file=nullptr;
    if(!_wfopen_s(&file,path,L"wb")&&file){fprintf(file,"BREAKWATER %d\n",best);fclose(file);}
}
void Game::loadScore(const wchar_t* path){
    FILE* file=nullptr;int value=0;
    if(!_wfopen_s(&file,path,L"rb")&&file){
        if(fscanf_s(file,"BREAKWATER %d",&value)==1&&value>0&&value<=6500)best=value;
        fclose(file);
    }
}
