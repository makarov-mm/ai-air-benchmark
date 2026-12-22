#include "base.glsl"
layout(location=0) in vec3 pos;
layout(location=1) in vec3 normal;
layout(location=2) in vec3 albedo;
layout(location=3) in vec4 m;
layout(location=0) out vec4 result;
#ifndef PROBE
layout(binding=2) uniform sampler2DShadow closeShadow;
layout(binding=3) uniform sampler2DShadow farShadow;
layout(binding=4) uniform samplerCube env;
float shadowTap(sampler2DShadow image,vec3 p){
 vec2 uv=p.xy*.5+.5;
 float s=1./c.quality;
 return .25*(texture(image,vec3(uv+vec2(.55,.17)*s,p.z))+texture(image,vec3(uv+vec2(-.55,-.17)*s,p.z))+
 texture(image,vec3(uv+vec2(-.17,.55)*s,p.z))+texture(image,vec3(uv+vec2(.17,-.55)*s,p.z)));
}
float shade(vec3 n){
 float bias=(.7+1.6*(1.-abs(dot(n,sun))))/c.quality;
 vec3 p=lightSpace(pos+(n*1.1+sun*.55)*bias*28.,28.,c.quality);
 float edge=max(abs(p.x),abs(p.y));
 if(edge<.90&&p.z>.01&&p.z<.99)return shadowTap(closeShadow,p);
 vec3 q=lightSpace(pos+(n*.91+sun*.43)*bias*470.,470.,c.quality);
 float farS=mix(shadowTap(farShadow,q),1.,smoothstep(.85,1.,max(abs(q.x),abs(q.y))));
 if(edge<1.&&p.z>.01&&p.z<.99)return mix(shadowTap(closeShadow,p),farS,smoothstep(.90,1.,edge));
 return farS;
}
#endif
float grit(vec3 p,float s){return texture(tex,p*s/128.).r-.5;}
vec3 sea(vec3 d,float distanceToEye,float light){
 vec2 p=pos.xy;
 vec2 water=coast(p);
 float bed=textureLod(maps,water,0.).r;
 if(max(abs(water.x-.5),abs(water.y-.5))>.498)bed=-300.;
 float deep=smoothstep(-2.,60.,-bed);
 float chop=grit(vec3(p,c.time*.8),.0072);
 float swell=grit(vec3(p*vec2(.55,1.),c.time*.54),.038);
 vec2 slope=vec2(chop*.096,swell*.189);
 vec2 w=p;
 for(int i=0;i<5;i++){
 float size=.046*pow(2.85,float(i));
 vec2 a=w*size+vec2(.08,.38)*c.time*sqrt(size*5.);
 vec3 b=texture(tex,vec3(a,1.+float(i)*12.)/128.).rgb-.5;
 slope+=b.xy*vec2(.073,.151)*(1.-smoothstep(.02,2.6,distanceToEye*size*.00075));
 w=mat2(.91,.42,-.42,.91)*w;
 }
 vec3 n=normalize(vec3(slope,1.));
 vec3 r=reflect(-d,n);
 float fr=.019+.694*pow(1.-sat(dot(n,d)),4.);
 vec3 ocean=mix(vec3(.029,.342,.276),vec3(.006,.085,.133),deep)*(.919+slope.y*1.35+chop*.24+swell*.39)*light;
 float spec=pow(sat(dot(normalize(sun+d),n)),mix(2700.,450.,sat(distanceToEye/7500.)));
 vec3 reflected=mix(haze,vec3(.078,.26,.54),sqrt(sat(r.z)));
 vec3 col=mix(ocean,reflected,fr*.68)+sunColor*spec*mix(7.,1.4,sat(distanceToEye/7500.))*light;
 float foam=(1.-smoothstep(0.,2.8,-bed+1.3*sin(bed*2.+c.time*1.8)+2.*slope.y))*(.8+grit(vec3(p*.56,c.time*.27),1.));
 return mix(col,vec3(.83,.94,.98)*light,sat(foam+smoothstep(.173,.252,slope.y)*.65));
}
void main(){
 int fx=int(m.w+.5);
 vec3 v=c.eye-pos;float dist=length(v);v/=dist;
 vec3 col=albedo,n=normalize(normal);
 float a=m.z;
 float light=cloudShadow(pos);
 if(fx==9)col=sea(v,dist,light);
 else if(fx>=10){
 // For billboards the normal attribute carries signed corner coordinates.
 float f=length(normal.xy);
 if(fx==13){
 float turbulence=grit(pos*.73+vec3(c.time*.24),1.);
 a*=sat(.68+2.*turbulence)*(1.-smoothstep(.03,.18,abs(f-.78+turbulence*.116)));
 }
 else if(fx!=14){
 float grain=textureLod(tex,vec3(normal.xy*.082+normal.z,normal.z*.5+c.time*.049),0.).a-.5;
 float warp=fx==10?grain*.91:fx==11?grain*.57:0.;
 a*=1.-smoothstep(.09,.99,f+warp);
 if(fx==10){col*=light*(1.12+warp*2.35+normal.y*.34);a*=sat(.84-grain);col+=vec3(.082,.074,.066)*max(.0,grain+.46); }
 if(fx==11)col*=vec3(1.,.72+grain*.69,.51+grain*.48)*(1.+6.*sq(1.-sat(f+warp)));
 }
 }
 else if(fx!=3){
 if(dot(n,v)<0)n=-n;
 float rough=m.x,metal=m.y;
 vec3 base=albedo;
 #ifndef PROBE
 if(fx>=4){
 float large=grit(pos,.078),small=grit(pos,1.8),fine=grit(pos,27.);
 float pattern=.22*large+.24*small+.17*fine;
 if(fx==4){pattern+=grit(pos,.016)*.24+grit(pos,7.)*.34;
 base=mix(base,base*vec3(1.34,1.,.72),sat(large+.32));}
 if(fx==6)pattern=.17*large+.13*grit(pos,.68)+.17*small+.45*fine+.26*grit(pos,69.);
 if(fx==5)pattern+=.36*grit(pos,.37);
 base*=1.+pattern;
 n=normalize(n+(texture(tex,pos*.018).rgb-.5)*(fx==6?.046:.21));
 }
 if((fx==1||metal>.3)&&dist<180.){
 rough=clamp(rough+grit(pos,6.)*.11+grit(pos,64.)*.06,.135,.95);
 base*=1.+.04*grit(pos,33.);
 }
 #endif
 vec3 h=normalize(v+sun);float noV=max(.015,dot(n,v)),noL=sat(dot(n,sun)),noH=sat(dot(n,h));
 vec3 f0=mix(vec3(.044),base,metal);
 vec3 F=f0+(1.-f0)*pow(1.-sat(dot(v,h)),5.);
 float alpha2=sq(sq(max(rough,.11)));
 float D=alpha2/(3.141593*sq(noH*noH*(alpha2-1.)+1.));
 float k=sq(rough+1.)*.125;
 float G=.25/((noV*(1.-k)+k)*(noL*(1.-k)+k));
 vec3 diffuse=base*(1.-metal);
 vec3 amb=mix(vec3(.11,.105,.099),vec3(.394,.514,.725),n.z*.49+.5);
 if(fx==7)amb+=vec3(.094,.13,.062);
 vec3 refl=amb;
 #ifndef PROBE
 light*=shade(n);
 if(metal>.08||fx==2){
 vec3 r=reflect(-v,n);
 refl=textureLod(env,r,rough*5.25).rgb;
 }
 #endif
 vec3 envF=f0+(max(vec3(1.-rough),f0)-f0)*pow(sat(1.-noV),5.);
 col=(diffuse*(1.-F)/3.14159+D*G*F)*sunColor*light*noL+
 diffuse*amb*(.78+.22*light)+envF*refl*(1.-.4*rough);
 if(fx==2){col+=refl*.28;a=sat(a+.4*pow(1.-noV,3.));}
 if(c.intensity>0.)col+=vec3(1.,.32,.055)*(base+.165)*c.intensity/(1.+dot(pos-c.flash,pos-c.flash));
 if(fx==6||fx==4){
 vec3 offset=pos-c.wheel;
 col*=1.-.58*exp(-dot(offset,offset)*.24);
 }
 }
 float density=dist*(.000044+.000022*exp(-max(pos.z,0.)*.0015));
 float fog=1.-exp(-density);
 vec3 air=mix(haze,vec3(1.12,.889,.64),pow(sat(dot(-v,sun)),6.));
 #ifdef BLENDED
 // Attenuate each translucent surface along its own path through the cloud layer.
 if(dist>24.&&max(pos.z,c.eye.z)>630.&&min(pos.z,c.eye.z)<2200.){
 float obscurity=0.;
 int steps=int(clamp(dist/86.,3.,15.));
 for(int i=0;i<steps;i++){
 vec3 p=mix(c.eye,pos,(i+.5)/steps);
 float h=(p.z-700.)/1200.;
 float shape=textureLod(tex,(p+vec3(0,3*c.time,0))/3700.,0).a-.5;
 float density=min(h*4.,weather(p.xy)-.24-h*.89+shape*1.6);
 obscurity+=sat(density*2.7);
 }
 a*=exp(-obscurity*.0067*dist/steps);
 }
 #endif
 col=mix(col,air,fog);
 // Match the far edge of the wide ocean grid to the analytic horizon.
 if(fx==9)col=mix(col,sky(-v),smoothstep(13200.,25300.,dist));
 result=vec4(col,a);
}
