#version 460
#include "base.glsl"
layout(location=0) in vec2 uv;
layout(location=0) out vec4 result;
layout(binding=6) uniform sampler2D depthTex;
// The light path integrates the broad shape. Only the eye path needs
// the higher-frequency octaves for edge detail.
float towardSun(vec3 p,float w){
 float h=(p.z-700.)/1200.;
 float shape=textureLod(tex,(p+vec3(0,3*c.time,0))/3700.,0).a-.5;
 float cloud=w-.244-h*.89+shape*1.68;
 return sat(min(cloud,(h+.16*shape)*4.)*2.7)*smoothstep(.035,.22,w);
}
float field(vec3 p,float w){
 float h=(p.z-700.)/1200.;
 if(w<.035||h<-.06||h>w+.26)return 0.;
 vec3 k=(p+vec3(0,3*c.time,0))/3700.;
 float shape=textureLod(tex,k,0).a-.5;
 float edge=textureLod(tex,k*3.58,0).a-.5;
 float erosion=textureLod(tex,k*9.85,0).a-.5;
 float cloud=w-.244-h*.89+shape*1.68+edge*.54+erosion*.195;
 return sat(min(cloud,(h+.16*shape)*4.)*2.7)*smoothstep(.035,.22,w);
}
void main(){
 vec3 d=aim(uv);float dist=length(d)*nearZ/max(.000001,texture(depthTex,uv).r);d=normalize(d);
 vec2 band=(vec2(627.,2270.)-c.eye.z)/(abs(d.z)<.00001?.00001:d.z);
 float s=max(0.,min(band.x,band.y)),end=min(min(max(band.x,band.y),dist),22400.);
 vec3 col=vec3(0);float transmit=1.;
 if(end>s){
 float stride=mix(44.,19.,c.radius*.5);
 float forward=pow(sat(dot(d,sun)),6.);
 float jitter=fract(52.982*fract(dot(gl_FragCoord.xy,vec2(.06711056,.00583715))));
 s+=stride*jitter;
 for(int i=0;i<234&&s<end&&transmit>.016;i++){
 vec3 p=c.eye+d*s;
 float away=weather(p.xy);
 float move=stride+min(96.,s*.0062);
 if(away<.035){s+=1.2*move+133.+jitter*43.;continue;}
 if((p.z-700.)/1200.>away+.27){s+=move*2.7;continue;}
 float amount=field(p,away);
 if(amount>.001){
 float mid=weather(p.xy+sun.xy*152.);
 float thick=towardSun(p+sun*54.,mix(away,mid,.355))*.96+
 towardSun(p+sun*152.,mid)*1.61+
 towardSun(p+sun*358.,weather(p.xy+sun.xy*358.))*2.38;
 float sunlit=exp(-thick);
 float base=smoothstep(660.,1490.,p.z);
 vec3 ambient=mix(vec3(.133,.191,.287),vec3(.638,.784,.97),base);
 vec3 lit=ambient+vec3(1.,.876,.717)*(sunlit*(1.82+forward*2.5)+.39*base);
 float opacity=1.-exp(-.0067*amount*min(move,end-s));
 col+=transmit*opacity*mix(haze,lit,exp(-s*.000042));
 transmit*=1.-opacity;
 }else move*=1.24;
 s+=move;
 }
 }
 result=vec4(col,transmit);
}
