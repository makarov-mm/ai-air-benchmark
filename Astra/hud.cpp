#include "scene.h"
#include "world.h"
#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace {
constexpr unsigned ivory=0xfff5dc,white=0xf5f9fa,light=0xb3cad5,gold=0xffc15b,green=0x75edbc,red=0xff6558,black=0x07121c,blue=0x85e2ff;
constexpr unsigned glyphs[][7]={
 {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{15,16,16,16,16,16,15},{30,17,17,17,17,17,30},
 {31,16,16,30,16,16,31},{31,16,16,30,16,16,16},{15,16,16,23,17,17,15},{17,17,17,31,17,17,17},
 {31,4,4,4,4,4,31},{7,2,2,2,2,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
 {17,27,21,21,17,17,17},{17,25,25,21,19,19,17},{14,17,17,17,17,17,14},{30,17,17,30,16,16,16},
 {14,17,17,17,21,18,13},{30,17,17,30,20,18,17},{15,16,16,14,1,1,30},{31,4,4,4,4,4,4},
 {17,17,17,17,17,17,14},{17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
 {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
 {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{30,1,1,14,16,16,31},{30,1,1,14,1,1,30},{2,6,10,18,31,2,2},
 {31,16,16,30,1,1,30},{14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},{14,17,17,15,1,1,14},
 {0,0,0,31,0,0,0},{1,1,2,4,8,16,16},{0,4,4,0,4,4,0},{0,0,0,0,0,6,6},{0,4,4,31,4,4,0},
 {25,25,2,4,8,19,19},{0,8,4,2,4,8,0},{4,4,4,4,0,0,4},{0,0,0,0,0,0,0}};
constexpr char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-/:.+%>! ";
struct Display {
 Mesh& m;float w,h,s;
 V ndc(float x,float y){return {x*2/w-1,y*2/h-1,0};}
 void quad(V a,V b,V c,V d,unsigned rgb,float opacity=1){
 Mat mat;mat.color={float(rgb>>16)/255.f,float((rgb>>8)&255)/255.f,float(rgb&255)/255.f};mat.alpha=opacity;
 for(V p:{a,b,c,a,c,d})m.v.push_back({ndc(p.x,p.y),{},mat});
 }
 void box(float x,float y,float a,float b,unsigned rgb,float opacity=1){
 quad({x,y},{x+a,y},{x+a,y+b},{x,y+b},rgb,opacity);}
 void line(float x,float y,float a,float b,unsigned rgb,float size=1.6f,float opacity=1){
 V p{x,y},q{a,b},d=unit(cross(q-p,Z))*size*.5f;
 quad(p-d,q-d,q+d,p+d,rgb,opacity);}
 void ring(float x,float y,float r,unsigned col,float width=1.5f,float opacity=1,int segments=48){
 for(int i=0;i<segments;i++){
 float a=i*2*PI/segments,b=(i+1)*2*PI/segments;
 line(x+r*sinf(a),y+r*cosf(a),x+r*sinf(b),y+r*cosf(b),col,width,opacity);}}
 void diamond(float x,float y,float r,unsigned col){
 for(int i:{-1,1})for(int j:{-1,1})line(x+r*i,y,x,y+r*j,col,2);}
 // Horizontal spans give even strokes for both small and enlarged glyphs.
 void label(float x,float y,float size,unsigned rgb,int align,const char* fmt,...){
 char t[180];va_list list;va_start(list,fmt);vsnprintf(t,sizeof(t),fmt,list);va_end(list);
 float dx=size*.138f,dy=size/7.f;
 float base=x-(align*.5f)*(strlen(t)*6.f-1)*dx;
 for(size_t i=0;t[i];i++){
 const char* at=strchr(alphabet,t[i]);if(!at||*at==' ')continue;
 const unsigned* glyph=glyphs[at-alphabet];
 for(int j=0;j<7;j++){
 unsigned mask=glyph[j];
 for(int k=0;k<5;k++)if(mask&(16>>k)){
 int end=k+1;while(end<5&&(mask&(16>>end)))end++;
 float x0=base+(float(i)*6+k)*dx,x1=base+(float(i)*6+end)*dx;
 float y0=y+j*dy,y1=y+(j+1)*dy;
 box(roundf(x0*s)/s,roundf(y0*s)/s,(roundf(x1*s)-roundf(x0*s))/s,(roundf(y1*s)-roundf(y0*s))/s,rgb);k=end-1;
 }
 }}
 }
 void panel(float x,float y,float a,float b,unsigned accent=gold,float opacity=.78f){
 box(x,y,a,b,black,opacity);box(x,y,a,1,white,.28f);
 box(x,y,28,2.4f,accent);box(x,y,2,b,accent,.65f);}
 void badge(float x,float y){
 for(float k:{-1.f,1.f})for(int i=0;i<3;i++){
 float e=21+i*6.f;
 quad({x+k*17,y-9+i*6.f},{x+k*(66-i*11),y-9+i*6.f},{x+k*(60-i*11),y-5+i*6.f},{x+k*e*.68f,y-5+i*6.f},gold);}
 ring(x,y,11,gold,1.3f);
 for(int i=0;i<4;i++){V a{cosf(i*PI*.5f),sinf(i*PI*.5f)},b=cross(Z,a),p{x,y};
 quad(p+a*15,p+b*3,p-a*2,p-b*3,ivory);}
 }
};
}
void drawHud(Mesh& mesh,const Game& g,const Camera& cam,const Interface& ui,const Stats& stats,int width,int height){
 mesh.clear();
 float s=std::min(width/1152.f,height/720.f);if(width<height)s=width/799.f;
 float w=width/s,h=height/s,m=w*.5f;
 bool vertical=width<height;
 Display d{mesh,w,h,s};
 auto& a=g.planes[0];V ahead=a.q*Y;
 float hdg=fmodf(deg(atan2f(ahead.x,ahead.y))+360.f,360.f);
 int sec=int(g.time),speed=int(a.ias*3.6f+.5f),alt=int(roundf(a.p.z));
 float agl=a.p.z-std::max(0.f,terrain(a.p.x,a.p.y));
 const char* flap=a.flaps==Up?"UP":a.flaps==Landing?"LANDING":"TAKEOFF";
 const char* gear=a.gearDown?(a.gear>.999f?"DOWN":"LOWERING"):(a.gear<.001f?"UP":"RAISING");
 bool ready=g.phase==Ready,done=g.phase==Victory||(g.phase==Defeat&&g.after>1.65f);
 bool normal=!ui.clean&&!done;
 auto screen=[&](V v){V p=cam.project(v);return V{(p.x+1)*m,(p.y+1)*h*.5f,p.z};};
 if(normal){
 if(!ready){
 const char* mission=g.phase==Departure?(g.airborne?"REACH THE CHANNEL":"TAKE OFF / RUNWAY 36"):g.phase==Channel?"CLEAR THE CHANNEL":g.phase==Intercept?"INTERCEPT FORMATION":g.phase==Return?"RETURN AND LAND":"AIRCRAFT LOST";
 d.panel(20,18,265,80);
 d.label(34,30,14,ivory,0,"HARBOR PATROL");
 d.label(34,54,12,gold,0,"%s",mission);
 d.label(34,77,10,light,0,"DESTROYED  %d / 4",g.kills);
 d.panel(w-192,18,172,60,light);
 d.label(w-178,30,12,light,0,"TIME");
 d.label(w-34,30,12,white,2,"%02d:%02d",sec/60,sec%60);
 d.label(w-178,52,13,gold,0,"SCORE");
 d.label(w-34,52,13,white,2,"%05d",g.score);
 float top=vertical?117.f:18.f;
 d.box(m-154,top,308,37,black,.55f);
 for(int i=-5;i<=5;i++){
 int hd=int(hdg/10)*10+i*10;float x=m+(hd-hdg)*3.02f;
 if(fabsf(x-m)<139&&fabsf(x-m)>39){
 d.box(x,top+2,1.5f,i%2?7.f:10.f,light);
 if(hd%30==0)d.label(x,top+17,10,ivory,1,"%03d",(hd+360)%360);
 }}
 d.box(m-24,top,48,37,black,.87f);d.box(m-4,top,8,3,gold);
 d.label(m,top+12,14,gold,1,"%03d",int(hdg+.5f)%360);
 }
 float y=h-158;
 d.panel(20,y,258,138,blue);
 d.label(34,y+13,11,light,0,"IAS  KM/H");
 d.label(163,y+13,11,light,0,"ALT  M");
 d.label(34,y+35,25,white,0,"%03d",speed);
 d.label(163,y+35,25,white,0,"%d",alt);
 d.box(34,y+69,229,1,light,.4f);
 d.label(34,y+79,11,light,0,"V/S %+03.0F M/S",a.v.z);
 if(agl<500)d.label(163,y+79,11,light,0,"AGL %d",int(agl));
 else d.label(163,y+79,11,light,0,"HDG %03d",int(hdg));
 d.label(34,y+101,12,gold,0,"THR %3.0F%%",a.throttle*100);
 d.label(163,y+101,11,ivory,0,"RPM %4.0F",a.rpm[0]);
 for(int i=0;i<25;i++)d.box(34+i*9.2f,y+121,7,5,i<a.throttle*25?gold:0x51616a);
 float x=w-278;
 d.panel(x,y,258,138);
 d.label(x+14,y+13,11,light,0,"GUNS");
 d.label(x+14,y+35,23,white,0,"%04d",a.ammo);
 d.label(x+14,y+80,11,light,0,"GEAR");
 d.label(x+87,y+80,11,a.gearDown?green:ivory,0,"%s",gear);
 d.label(x+14,y+106,11,light,0,"FLAPS");
 d.label(x+87,y+106,11,ivory,0,"%s",flap);
 d.label(x+133,y+13,11,light,0,"ROCKETS");
 for(int i=0;i<8;i++){
 unsigned c=i<a.rockets?gold:0x55606a;
 float u=x+135+i*13.f;d.box(u,y+41,6,16,c);d.box(u+1,y+38,4,3,c);d.box(u-1,y+55,8,4,c);}
 d.box(x+14,y+69,230,1,light,.4f);
 auto hp=[&](Component p){return a.integrity(p)>.7f?green:a.integrity(p)>.34f?gold:red;};
 x+=208;y+=101;
 d.box(x-3,y-11,6,24,hp(Body));d.box(x-3,y-21,6,8,hp(Engine));
 for(int i:{-1,1})d.quad({x+5*i,y-10},{x+26*i,y-5},{x+26*i,y+1},{x+5*i,y+2},hp(i==1?Right:Left));
 d.box(x-10,y+15,20,5,hp(Tail));
 if(!ready){
 float u=vertical?m:352.f,v=h-88;
 d.panel(u-63,v-69,126,137,green,.72f);
 d.ring(u,v-8,46,light,1,.65f);d.ring(u,v-8,23,light,1,.35f);
 d.line(u-46,v-8,u+46,v-8,light,1,.4f);d.line(u,v-54,u,v+38,light,1,.4f);
 d.label(u,v+48,10,white,1,"6 KM / %03d",int(hdg));
 d.line(u-4,v-5,u,v-13,white,2);d.line(u+4,v-5,u,v-13,white,2);
 auto radar=[&](V point,int type,float fade){
 V dir=axis(Z,rad(hdg))*(point-a.p);dir.z=0;
 dir*=46/std::max(6000.f,len(dir));float px=u+dir.x,py=v-dir.y-8;
 if(type==0)d.box(px-2,py-4,4,8,blue);
 else if(type==-1)d.ring(px,py,4,green);
 else if(fade<1)d.ring(px,py,6,red,1.6f,fade,12);
 else if(type==g.target)d.diamond(px,py,5,gold);
 else d.box(px-2,py-2,5,5,red);
 };
 radar({0,0,18},0,1);radar(g.waypoint(),-1,1);
 for(int i=1;i<5;i++){auto& b=g.planes[i];if(b.active&&!b.dead&&b.lost<12)radar(b.visible?b.p:b.lastSeen,i,b.visible?1:.9f-b.lost*.07f);}
 }}
 else if(!done){
 float y=vertical?h*.79f:h-99;
 d.panel(20,y,146,62,light,.7f);d.panel(w-166,y,146,62,light,.7f);
 d.label(32,y+10,14,white,0,"%d KM/H",speed);d.label(32,y+37,14,white,0,"%d M",alt);
 d.label(w-154,y+10,14,ivory,0,"GUN %04d",a.ammo);d.label(w-154,y+37,14,gold,0,"RKT %02d",a.rockets);
 }
 if(!ready&&!done&&!ui.pause){
 V aim=screen(a.p+ahead*300);
 float x=aim.x,y=aim.y;
 if(!ui.rear&&aim.z>0&&y>80&&y<h-25){
 for(int i=0;i<2;i++){
 float thick=i?1.6f:3.4f;unsigned color=i?ivory:black;
 d.ring(x,y,16,color,thick,i?.92f:.72f);
 for(int j:{-1,1}){
 d.line(x+j*12,y,x+j*24,y,color,thick);
 d.line(x,y+j*13,x,y+j*21,color,thick);}
 d.box(x-thick*.74f,y-thick*.74f,thick*1.48f,thick*1.48f,color);
 }
 if(g.hit>0)for(int j:{-1,1})for(int k:{-1,1})d.line(x+j*18,y+k*18,x+j*26,y+k*26,red,2.7f);
 }
 auto marker=[&](V point,int index,const char* text){
 bool nav=index<0,selected=g.target==index;
 float dist=len(point-a.p);V p=screen(point);
 unsigned color=nav?blue:selected?gold:red;
 float top=vertical?185.f:108.f;
 if(p.z<1||p.x<69||p.x>w-69||p.y<top||p.y>h-183){
 V direction=unit(V{p.x-m,p.y-h*.5f,0},X);
 if(p.z<0&&fabsf(direction.y)>.82f)direction=unit({direction.x,1});
 float lenTo=std::min((m-47)/std::max(.01f,fabsf(direction.x)),(h*.5f-182)/std::max(.01f,fabsf(direction.y)));
 V k=direction*lenTo+V{m,h*.5f,0};V side=cross(Z,direction);
 auto arrow=[&](float size,unsigned col){
 for(int j:{-1,1}){V u=k-direction*13+side*7.f*float(j);d.line(k.x,k.y,u.x,u.y,col,size);}
 };
 arrow(6,black);arrow(3,color);
 return;
 }
 float r=nav?10.f:clamp(4500/std::max(1.f,dist),12,48);
 if(nav||selected){
 float spacing=std::max(r,nav?r:18.f);
 for(int j:{-1,1})for(int k:{-1,1}){
 float f=selected?.32f:.52f;
 for(int u=0;u<2;u++){
 float ax=p.x+spacing*j,ay=p.y;
 float bx=p.x,by=p.y+spacing*k;
 unsigned shade=u?color:black;
 d.line(ax,ay,mix(ax,bx,f),mix(ay,by,f),shade,u?1.7f:3.3f,u?.98f:.68f);
 d.line(bx,by,mix(bx,ax,f),mix(by,ay,f),shade,u?1.7f:3.3f,u?.98f:.68f);
 }
 }
 }
 else{d.ring(p.x,p.y,r,black,3);d.ring(p.x,p.y,r,color,1.8f);}
 if((nav||selected)&&fabsf(p.y-y)+fabsf(p.x-x)>42){
 float b=p.y-r-24;
 d.box(p.x-64,b,128,19,black,.79f);
 d.label(p.x,b+4,10,color,1,"%s %.0F M",text,dist);
 }};
 if(normal&&!a.dead){
 bool returnHome=g.phase==Return;
 if(g.warning||((!returnHome||len(a.p)>1050)&&(g.airborne||returnHome)&&(g.phase==Departure||returnHome||g.target<0||!g.planes[g.target].visible))){
 V goal=g.waypoint();
 if(returnHome&&!g.warning&&a.p.y>=-3380&&fabsf(a.p.x)<360&&(hdg>=342||hdg<=18))goal={0,-700,19};
 marker(goal,-1,g.warning?"PATROL":returnHome?"RWY 36":"CHANNEL");}
 for(int i=1;i<5;i++){
 auto& b=g.planes[i];if(!b.active||b.dead||!b.visible)continue;
 marker(b.p,i,b.type==Manta?"MANTA":"VIPER");
 if(i==g.target&&len(a.p-b.p)<1000){
 auto l=screen(g.lead());if(l.z>0&&l.y>100&&l.y<h-40){
 d.ring(l.x,l.y,6,black,2.9f,.61f);d.ring(l.x,l.y,6,green,1.35f);}}
 }
 if(g.incoming>0){
 V q=cam.project(g.incomingFrom);
 V dir=unit(V{q.x,q.z<0?std::max(.4f,q.y):q.y,0},-Y),k=V{m,h*.5f,0}+dir*125;
 V side=cross(Z,dir);
 for(int j:{-1,1}){V b=k+side*(20.f*j)-dir*6;d.line(k.x,k.y,b.x,b.y,red,4,sat(g.incoming*3));}
 }
 }
 const char* alert="";unsigned col=red;
 char area[70]{};
 if(g.phase==Defeat)alert=g.reason;
 else if(g.outside>0){snprintf(area,sizeof(area),"RETURN TO PATROL AREA  %02d",int(ceilf(20-g.outside)));alert=area;}
 else if(a.stalled)alert="STALL   /   LOWER NOSE";
 else if(agl<(-a.v.z)*3.2f&&a.v.z<-3.5f&&g.airborne)alert="PULL UP";
 else if(g.warning)alert="PATROL LIMIT";
 else if(a.integrity(Engine)<.6f)alert="ENGINE DAMAGED";
 else if(a.ammo<150)alert="LOW AMMO";
 else if(g.messageTime>0&&!ui.clean){alert=g.message;col=gold;}
 if(*alert){
 float top=vertical?170.f:67.f;
 if(fabsf(y-top-15)<43&&aim.z>0)top=std::min(h-210.f,y+58.f);
 float span=float(strlen(alert))*10.9f+28;
 d.box(m-span*.5f,top,span,31,black,.86f);d.label(m,top+9,13,col,1,"%s",alert);}
 if(normal&&g.phase!=Defeat){
 const char* hint="";
 if(!g.airborne)hint=a.throttle<.94f?"W  /  INCREASE THROTTLE":speed<147?"ROTATE AT 160 KM/H":"DOWN  /  PULL UP  1 SEC";
 else if(g.phase==Return)hint=agl<420&&a.gear<1?"G  /  GEAR DOWN":a.flaps!=Landing?"F  /  LANDING FLAPS":"RUNWAY 36 / 18   -   B  BRAKES";
 else if(a.gearDown&&!a.grounded&&agl>4)hint="G  /  RETRACT GEAR";
 else if(a.flaps==Takeoff&&speed>185)hint="F  /  SET FLAPS UP";
 else if(g.phase==Departure)hint="FLY NORTH TO CHANNEL";
 if(*hint){
 float top=vertical?h*.753f:103.f;
 float center=vertical?m:152.5f,span=vertical?348.f:265.f;
 d.box(center-span*.5f,top,span,31,black,.81f);
 d.label(center,top+10,strlen(hint)>26?10.f:12.f,gold,1,"%s",hint);
 }
 if(g.phase==Return){
 float distance=hypotf(a.p.x,a.p.y);
 d.box(20,vertical?99.f:136.f,265,24,black,.81f);
 d.label(32,vertical?105.f:142.f,11,ivory,0,"RWY 360 / 180    %.1F KM",distance*.001f);
 }
 }
 }
 if(ready&&!ui.pause&&!ui.help){
 float y=vertical?h*.14f:31;
 d.panel(m-214,y,428,167,gold,.829f);
 d.box(m-214,y,428,2,gold,.86f);d.badge(m,y+23);
 d.label(m,y+44,35,white,1,"BREAKWATER");
 d.label(m,y+91,14,gold,1,"HARBOR PATROL    /    READY");
 d.label(m,y+114,11,ivory,1,"CLEAR THE CHANNEL AND RETURN TO BASE");
 d.box(m-130,y+135,260,24,gold);d.label(m,y+141,12,black,1,"PRESS ENTER TO START");
 d.box(m-114,h-53,228,33,black,.77f);d.label(m,h-43,12,ivory,1,"H  /  FLIGHT CONTROLS");
 }
 if(done&&!ui.pause){
 float x=m-220,y=h*.5f-185;
 int shots=1600-a.ammo;
 d.panel(x,y,440,355,gold,.93f);d.badge(m,y+29);
 d.label(m,y+50,23,g.phase==Victory?green:red,1,"%s",g.phase==Victory?"MISSION COMPLETE":"MISSION FAILED");
 d.label(m,y+91,13,gold,1,"%s",g.phase==Victory?(g.precision?"PRECISION LANDING":"SAFE LANDING"):g.reason);
 d.label(x+36,y+125,14,ivory,0,"TIME  %02d:%02d    DESTROYED %d/4",sec/60,sec%60,g.kills);
 d.label(x+36,y+154,14,ivory,0,"ACCURACY %.1F%%   DAMAGE %.0F",shots?g.hits*100.f/shots:0.f,g.damage);
 d.label(x+36,y+183,14,ivory,0,"ROCKETS %d FIRED   %d HITS",8-a.rockets,g.rocketHits);
 d.label(x+36,y+212,14,ivory,0,"LANDING BONUS  %04d",g.landingScore);
 d.label(m,y+258,18,gold,1,"SCORE %04d   BEST %04d",g.score,g.best);
 d.label(m,y+313,14,green,1,"PRESS ENTER TO RETRY");
 }
 if(ui.pause){
 d.box(0,0,w,h,black,.35f);
 float y=h*.5f-135;
 d.panel(m-186,y,372,270,gold,.9f);
 d.badge(m,y+33);d.label(m,y+59,21,white,1,"PAUSED");
 const char* options[]={"RESUME","RESTART MISSION","EXIT"};
 for(int i=0;i<3;i++){
 if(i==ui.selected)d.box(m-154,y+101+i*46.f,308,36,gold);
 d.label(m,y+112+i*46.f,14,i==ui.selected?black:ivory,1,"%s",options[i]);}
 }
 if(ui.help&&!ui.pause){
 constexpr const char* lines[]={"W / S      THROTTLE","UP / DOWN  NOSE DOWN / UP","A / D      BANK LEFT / RIGHT","Q / E      RUDDER","G          LANDING GEAR","F          TAKEOFF > UP > LANDING","B          WHEEL BRAKES","SPACE      FIRE GUNS","R          FIRE ROCKET","TAB        CHANGE TARGET","C / V      VIEW / HOLD REAR","F2 / F3    CLEAN / DIAGNOSTICS","ESC        PAUSE   H  CLOSE"};
 float y=h*.5f-210;
 d.panel(m-227,y,454,420,gold,.91f);d.label(m,y+23,16,gold,1,"FLIGHT CONTROLS");
 for(int i=0;i<13;i++)d.label(m-201,y+64+i*26.f,13,ivory,0,"%s",lines[i]);}
 if(ui.diagnostics){
 float x=28,y=vertical?213.f:178.f;
 d.panel(x-8,y-9,325,260,green,.88f);
 auto line=[&](const char* fmt,...){
 char t[128];va_list list;va_start(list,fmt);vsnprintf(t,sizeof(t),fmt,list);va_end(list);
 d.label(x,y,11,green,0,"%s",t);y+=18;};
 line("FPS %.1F   CPU PREP %.2F MS",stats.fps,stats.cpu);
 if(stats.gpu<0)line("GPU UNAVAILABLE");else line("GPU %.2F MS",stats.gpu);
 line("STEPS %d   DROPPED %d",stats.steps,stats.dropped);
 line("ENU %.0F %.0F %.0F",a.p.x,a.p.y,a.p.z);
 line("IAS %d  GS %.0F  VS %.1F",speed,len(a.v)*3.6,a.v.z);
 line("AOA %.1F  SLIP %.1F  %.2F G",deg(a.aoa),deg(a.beta),a.load);
 line("POWER %.0F KW    GEAR %s",a.power,gear);
 line("FLAPS %s   TRAVEL %.0F%%",flap,a.flap*100);
 if(g.target>0){auto& b=g.planes[g.target];if(!b.visible)line("TARGET OBSCURED");else line("TARGET %.0F M  %s",len(a.p-b.p),aiName(b.ai));}else line("NO TARGET");
 line("ROUNDS %zu   PARTICLES %zu",g.shots.size(),g.particles.size());
 line("DEBRIS %zu   DRAWS %d",g.debris.size(),stats.draws);
 line("SUBMITTED TRIANGLES %d",stats.triangles);
 line("TICK %u  ERRORS %d",g.ticks,stats.errors);
 }
}
