#include "scene.h"
#include "world.h"
#include "aircraft.h"
#include <numeric>

namespace{
float ground(V p){return std::max(0.f,terrain(p.x,p.y));}
void append(Mesh& dst,Mesh& mesh,V pos,Q q){
 auto put=[&](std::vector<Vertex>& out,const std::vector<Vertex>& in){
 size_t base=out.size();out.resize(base+in.size());
 for(size_t i=0;i<in.size();i++){
 const auto& v=in[i];out[base+i]={pos+q*v.p,q*v.n,v.m};
 }};
 put(dst.v,mesh.v);put(dst.trans,mesh.trans);
}
void sprite(Mesh& m,V p,V x,V y,V color,float a,float fx,float phase=0){
 Mat material;material.color=color;material.alpha=clamp(a,0.f,.998f);material.effect=fx;
 auto corner=[&](float i,float j){m.vert(p+x*i+y*j,{i,j,phase},material);};
 corner(-1,-1);corner(1,-1);corner(1,1);
 corner(-1,-1);corner(1,1);corner(-1,1);
}
void streak(Mesh& m,V p,V d,float width,V eye,V col,float alpha){
 sprite(m,p,d,unit(cross(eye-p,d),X)*width,col,alpha,12);
}
}
void View::update(const Game& game,const Interface& ui,float aspect,float dt,float alpha,float time){
 auto& a=game.planes[0];V p=mix(a.prev,a.p,alpha);
 Q q=mix(a.prevQ,a.q,alpha);
 bool cockpit=ui.cowling&&!ui.rear&&!a.dead,cut=reset||previousRear!=ui.rear||cockpit!=previousCockpit;
 auto& c=camera;
 c.focus=p;c.time=time;c.intensity=0;c.wheel=p+q*V{0,.56f,-1.76f};
 float speed=sat(a.ias/160);
 float tx=std::max(.79f+speed*.058f,.57f*aspect*(cockpit?1.12f:.79f));
 if(cockpit)tx=std::max(.65f,.555f*aspect);
 c.tx=tx;c.ty=tx/aspect;
 if(cut){attitude=damped=q;velocity=a.v;bank=0;distance=15;}
 float decay=1-expf(-dt*39);
 damped=mix(damped,q,decay);attitude=mix(attitude,damped,decay);
 velocity=mix(velocity,a.v,decay);
 Q follow=attitude;
 V forward=follow*Y;
 float rawBank=atan2f(-(follow*X).z,(follow*Z).z);
 if(cut)bank=rawBank;
 float delta=remainderf(rawBank-bank,2*PI);
 float horizontal=sqrtf(forward.x*forward.x+forward.y*forward.y);
 float correction=clamp(delta,-4.2f*dt,4.2f*dt)*sat((horizontal-.14f)*4);
 bank+=correction;
 // A bounded periodic roll offset keeps loops and inverted rolls continuous.
 float compensation=.55f*sinf(bank);
 follow=follow*axis(Y,-compensation);
 if(a.dead){follow=axis(Z,-atan2f(a.v.x,a.v.y))*axis(X,-.18f);}
 float shake=(a.stalled?.016f:0)+(a.muzzle>0?.0032f:0)+sat(a.hitTime)*.016f+(a.grounded?speed*.005f:0);
 for(const auto& e:game.particles)if(e.kind==Flash)
 shake+=std::min(.012f,.056f*e.size/(1+len(p-e.p)))*(1-e.age/e.life);
 Q vibration=axis(X,shake*sinf(time*91))*axis(Z,.67f*shake*sinf(time*123));
 if(cockpit){
 c.eye=p+q*V{0,.95f,.92f};
 Q look=q*axis(X,-.031f)*vibration;
 c.dir=look*Y;c.right=look*X;c.up=look*Z;
 }else{
 float pitch=asinf(clamp((follow*Y).z,-1,1));
 float onGround=sat((10-(p.z-ground(p)))/8.f);
 Q orbit=follow*axis(X,-pitch*onGround*.82f);
 if(ui.rear)orbit=orbit*axis(Z,PI);
 float want=ui.rear?11.8f:(a.dead?24.f:14.8f);
 if(aspect<1)want*=1.f+.09f*(1.f-aspect);
 float raise=mix(4.32f,3.8f,onGround);
 V off=orbit*V{0,-want,ui.rear?3.f:raise};
 V end=p+off;
 float t=1;
 if(obstacle(p,end,.35f,t))want*=clamp(t-.05f,.24f,1);
 distance=std::min(want,mix(distance,want,1-expf(-dt*4)));
 c.eye=p+off*(distance/std::max(1.f,-dot(off,orbit*Y)));
 c.eye.z=std::max(c.eye.z,ground(c.eye)+.5f);
 float down=atan2f(raise,14.8f)-atanf(std::min(.17f,c.ty*.222f));
 if(ui.rear)down=.15f;
 Q orientation=orbit*axis(X,-down)*vibration;
 c.right=orientation*X;
 c.dir=unit(orientation*Y+(velocity-(orbit*Y)*dot(velocity,orbit*Y))*.00038f,Y);
 c.up=unit(cross(c.right,c.dir),Z);c.right=cross(c.dir,c.up);
 }
 exposure=mix(exposure,.859f-.105f*c.dir.z-.17f*std::max(0.f,-c.dir.x)*sat(c.dir.z*2+1),1-expf(-dt*1.6f));
 c.exposure=exposure;c.light.x=1-expf(-dt*2.7f);reset=false;previousRear=ui.rear;previousCockpit=cockpit;
}
void View::geometry(Mesh& mesh,const Game& g,const Interface& ui,float alpha){
 static Mesh local;
 mesh.clear();
 auto& c=camera;
 windsock(mesh,c.time);
 auto flare=[&](V p,float r,V col,float a){
 sprite(mesh,p,c.right*r,c.up*r,col,a,11);};
 auto light=[&](V p,float power){
 if(power/(1+len2(c.eye-p))>c.intensity/(1+len2(c.eye-c.flash))){c.flash=p;c.intensity=power;}
 };
 auto plane=[&](const Plane& a,int part,bool player){
 if(!a.active||(part<0&&a.crashed))return;
 V p=part<0?mix(a.prev,a.p,alpha):a.p;Q q=part<0?mix(a.prevQ,a.q,alpha):a.q;
 float d=len(p-c.eye);
 if(!player&&(dot(c.dir,p-c.eye)<-15||d>8000))return;
 local.clear();
 aircraft(local,a,d<120?0:d<550?1:2,part,player&&ui.cowling&&!ui.rear&&!a.dead);
 append(mesh,local,p,q);
 if(a.muzzle>0&&part<0){
 for(int i=0;i<(player?4:2);i++){
 V tip=p+q*gunMount(i);
 float k=.33f+.14f*sinf(c.time*320+i*17);
 flare(tip,k,{2.9f,1.44f,.24f},.84f);
 streak(mesh,tip+q*Y*k,q*Y*k,.13f,c.eye,{11,4,.34f},.93f);
 light(tip,3);
 }}
 if(d<95&&a.gear>.9f&&p.z-ground(p)<4){
 for(float side:{-1.f,1.f}){
 V tire=p+q*V{side*1.85f,.56f,-1.92f};float z=ground(tire);float k=sat(1.f-(tire.z-z)*.65f);
 if(k>0){tire.z=z+.017f;sprite(mesh,tire,X*.38f,Y*.55f,{},k*.74f,12);}
 }}
 };
for(auto& d:g.debris)plane(d.plane,d.part,false);
 for(int i=4;i>=1;i--)plane(g.planes[i],-1,false);
 for(auto& s:g.shots){
 float d=len(s.p-c.eye);
 if(s.rocket){
 V f=unit(s.v,Y);mesh.tube(s.p-f*.79f,s.p+f*.79f,.079f,Mat(0x54604d),6);
 if(s.age<1.2f){flare(s.p-f*.84f,.47f,{4,2,.56f},.95f);streak(mesh,s.p-f*1.65f,f*1.22f,.19f,c.eye,{10,2.4f,.12f},.91f);}
 }else if(s.tracer){
 V tail=unit(s.v)*std::min(9.4f,len(s.v)*s.age*.5f);
 float radius=clamp(d*.0023f,.058f,1.3f);
 streak(mesh,s.p-tail,tail,radius,c.eye,s.owner?V{12,1,.29f}:V{18,7,.89f},.96f);
 flare(s.p,radius*1.79f,{5,2,.27f},.7f);
 }}
 static std::vector<int> order;order.resize(g.particles.size());std::iota(order.begin(),order.end(),0);
 std::sort(order.begin(),order.end(),[&](int a,int b){return dot(g.particles[a].p-g.particles[b].p,c.dir)>0;});
 for(int i:order){
 auto& e=g.particles[i];float f=sat(e.age/e.life),r=e.size,opacity=1-f*f;
 V p=e.p;
 if(dot(c.dir,p-c.eye)<-r)continue;
 float roll=e.angle+e.age*.21f;
 V x=c.right*cosf(roll)+c.up*sinf(roll),y=c.up*cosf(roll)-c.right*sinf(roll);
 switch(e.kind){
 case Flash: flare(p,r*(.5f+f),{6,3,.94f},opacity);light(p,27*r*r*opacity);break;
 case Flame: flare(p,r*(.74f+f*.46f),mix(V{2.8f,.77f,.052f},V{.92f,.075f,.007f},f),opacity*.84f);break;
 case Spark: streak(mesh,p,e.v*.007f,std::max(r*.34f,.001f*len(c.eye-p)),c.eye,{8,3,.27f},opacity);break;
 case Shard: case Casing:{
 float a=e.age*14+roll;
 V w=x*r*cosf(a)+c.dir*r*sinf(a);
 mesh.tri(p-w,p+w,p+y*r*.67f,Mat(e.kind==Casing?0xeac472:0x57534c,.53f,.43f));break;}
 case Foam: r*=sqrtf(f);p.z=.1f;sprite(mesh,p,X*r,Y*r,{1,1.17f,1.27f},.86f*opacity,13);break;
 case Scorch: p.z+=.08f;sprite(mesh,p,X*r,Y*r,{},opacity*.95f,12);break;
 default:{
 V col=e.kind==Dust?V{.46f,.345f,.22f}:e.kind==Spray?V{1,1.21f,1.38f}:e.kind==Trail?V{.82f,.824f,.77f}:mix(V{.243f,.26f,.27f},V{.061f,.063f,.068f},e.heat);
 r*=(.6f+f*1.63f)*(.93f+.13f*sinf(e.angle*3.1f));
 if(e.kind==Smoke)p+=(x*sinf(e.angle*5)+y*cosf(e.angle*7))*(r*(.18f+f*.43f));
 if(e.kind==Spray){x=c.right;y=c.up*1.8f;}
 sprite(mesh,p,x*r,y*r,col,(e.kind==Trail?.18f:.71f)*(1-f),10,e.angle);
 break;}
 }
 }
 plane(g.planes[0],-1,true);
}
